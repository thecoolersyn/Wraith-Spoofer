# NOTICE — third-party code and attribution

Platform/Windows is distributed under **GPL-3.0** (see [LICENSE](LICENSE)) because
its kernel payload is derived from an open-source GPL-3.0 project.

## FiYHer/EASY-HWID-SPOOFER

https://github.com/FiYHer/EASY-HWID-SPOOFER — GPL-3.0, Copyright (c) FiYHer and
contributors.

The Wraith kernel payload (`Driver/wraith_*.c`) is adapted from that project's
kernel spoofer (`hwid_spoofer_kernel/disk.hpp`, `nic.hpp`, `smbios.hpp`,
`util.hpp`, `main.cpp`).

What was taken (the "real spoofer" techniques):

| Wraith file | From EASY-HWID-SPOOFER | Technique |
|---|---|---|
| `Driver/wraith_storage.c` | `disk.hpp` (hybrid of its hook path and the `IOCTL_STORAGE_QUERY_PROPERTY` descriptor patch) | hook `\Driver\disk`'s `IRP_MJ_DEVICE_CONTROL` dispatch, patch `STORAGE_DEVICE_DESCRIPTOR`, ATA pass-through IDENTIFY data and `SMART_RCV_DRIVE_DATA` through an I/O completion routine |
| `Driver/wraith_storage.c` (deep mode) | `disk.hpp` (`change_disk_serials`, `RaidUnitRegisterInterfaces` pattern) | storport `RAID_UNIT_EXTENSION` serial patch at `+0x70` + `RaidUnitRegisterInterfaces` refresh |
| `Driver/wraith_smbios.c` | `smbios.hpp` | locate `WmipSMBiosTablePhysicalAddress` / `WmipSMBiosTableLength` in `ntoskrnl` by pattern, map the table with `MmMapIoSpace`, rewrite the string set of SMBIOS types 0–17 in place |
| `Driver/wraith_nic.c` | `nic.hpp` | walk the `ndis.sys` global filter block list, resolve each miniport `\Device\{GUID}`, hook its device-control dispatch for `IOCTL_NDIS_QUERY_GLOBAL_STATS` MAC OIDs, hook `\Driver\nsiproxy` to flush the ARP table |
| `Driver/wraith_hook.c` | `util.hpp` | `SystemModuleInformation` module lookup, image pattern scan, `ObReferenceObjectByName` dispatch hooking, `MmCopyMemory`-based safe reads, chained completion routine helper |

What was changed (hardening — see `README.md` and `Tests/audit_driver.py`):

- the spoof engine is split: buffer patching moved to `shared/wraith_logic.c`
  (portable C, unit tested + fuzzed on the host before it runs in ring 0);
- the payload is no longer a WDM service with IOCTLs: `Driver/wraith_payload.c`
  is a manual-map entry (`DriverEntry(NULL, NULL)`) with an APPLY / RESTORE
  action, configured through the `WRTHCFG1` struct found in a writable section,
  and it stays resident in pool memory between the two calls;
- the SMBIOS physical address/length are range-checked and the mapped table
  must pass `wraith_smbios_validate()` (type 0 first, clean walk, system + board
  structures) before any byte is written; the original table is snapshotted
  into an in-image buffer before patching so RESTORE puts it back;
- SMBIOS strings are rewritten with the original byte length (no string-table
  layout change) instead of copying fixed buffers into the original's `strlen`;
- disk descriptor patching checks `Size`, offsets and NUL termination;
- ATA strings are written word-swapped and space-padded at fixed offsets;
- the hook engine keeps driver object references, only restores pointers it
  still owns, keeps `Original` for late threads, and RESTORE waits for
  in-flight hook calls and pending completions before the stage becomes
  `RESTORED` (the loader frees the pool only after that);
- completion routines chain the original completion routine with its control
  flags and mark pending IRPs;
- the NDIS walk is capped, every pointer is read with `MmCopyMemory` and the
  storport deep-mode path is opt-in;
- the kernel code is plain C11 without C++ runtime/static initialisers and
  without CRT imports (the manual mapper only resolves `ntoskrnl` exports).

## Real 3.4.4 reconstruction — BYOVD and user-mode phases

Source: `opiumwarefree/reconstructed/real-spoofer` (a reconstruction of Real
3.4.4's `Spoofer.exe`; `src/phase_kernel.cpp`, `phase_registry.cpp`,
`phase_monitor.cpp`, `phase_mac.cpp`, `phase_wmi.cpp`, `phase_cleaner.cpp`).
The same project's `drivers/` folder supplied the two binaries bundled under
`Resources/drivers/`:

- `iQVW64.SYS` — Intel's signed vulnerable driver (BYOVD loader), sha256
  `4429f32db1cc70567919d7d47b844a91cf1329a6cd116f582305f3b7b60cd60b`.
- `HyperionSpoofer-Driver.sys` — Real's own kernel driver, used only as a
  one-shot fallback when `WraithPayload.sys` is missing, sha256
  `a2b17e6300564d5c5a0a561a3be07d71ee33b6c9d1fba91b48a67da28c9d7862`.

What was ported:

| Wraith file | From the reconstruction | Technique |
|---|---|---|
| `Core/byovd.cpp`, `Core/byovd.h` | `phase_kernel.cpp` | drop `iQVW64.SYS` under a random service name, load with `NtLoadDriver`, open `\\.\Nal`, IOCTL `0x80862007`, hide the LDR `BaseDllName`, remove the `PiDDBCacheTable` entry best-effort, manual-map a PE64 driver into non-paged pool (`EtwB`), relocations, security cookie, kernel export resolution, call kernel functions through an `NtAddAtom` syscall stub, unload and overwrite/delete the temp driver |
| `Core/real_phases.cpp` | `phase_registry.cpp`, `phase_monitor.cpp`, `phase_wmi.cpp` | remove the `SystemReg` value under `HKU\<SID>\SYSTEM\CurrentControlSet\Control`, randomize monitor EDID values, reset `NTUSER.DAT` ownership/DACL, overwrite `Win32_ComputerSystemProduct.UUID` and `Win32_PhysicalMemory.SerialNumber`, restart `winmgmt` |
| `Core/system_spoof.cpp` (`writeNicAddress`, network refresh) | `phase_mac.cpp` | write the spoofed MAC as `NetworkAddress` (uppercase hex, no colons) to every NIC class subkey, restart adapters, flush ARP, `ipconfig /renew` |
| `Core/roblox.cpp` (trace cleaner) | `phase_cleaner.cpp` | Real's SmartCleaner path/registry list, moved to `Backups\traces-<time>\` instead of deleted, with recursive `HKCU` registry exports |

Changes made on top of the reconstruction:

- every kernel read/write goes through one checked IOCTL wrapper; failures
  abort with a specific message instead of continuing half-way;
- the resident payload's pool is freed on every error path;
- the `NtAddAtom` stub is always restored, even when the call fails, and code
  pages are patched through a physical remap (code pages are read-only);
- the payload config struct is only patched when the magic sits in a writable
  section and the version field matches;
- unresolved imports report which symbol failed;
- the temporary service key, its registry key and the dropped iQVW64 copy are
  always cleaned up (the file is overwritten with random bytes first);
- the reconstructed payload was replaced by Wraith's own `WraithPayload.sys`;
  Real's driver is kept only as a fallback;
- user-mode changes are backed up (`OriginalSnapshot` in `state.json`) so
  Revert can put them back, and the restore path checks the boot id before
  touching a resident payload.

## References consulted (ideas only, no code copied)

- [SamuelTulach/mutante](https://github.com/SamuelTulach/mutante) — SMBIOS
  same-length string rewrite approach and storport serial walk.
- [btbd/hwid](https://github.com/btbd/hwid) — the same SMBIOS physical address
  pattern and `SwapControl` style hook bookkeeping.
- [Alex3434/wmi-static-spoofer](https://github.com/Alex3434/wmi-static-spoofer)
  — "static" (hook-less) disk serial thinking.

## Assets

- `Resources/wraith.ico` — generated from the macOS app's
  `Platform/MacOS/Resources/WraithIcon.png` (same project).
- `Resources/wraith-mark.png` — copied from `Platform/MacOS/Resources/WraithMark.png`.
- `Resources/drivers/*` — see the Real 3.4.4 reconstruction section above.
