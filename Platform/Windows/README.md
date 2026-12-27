# Wraith Spoofer for Windows

The Windows side of Wraith Spoofer: a **real** HWID spoofer — a vulnerable-driver
(BYOVD) loader that maps a kernel payload into pool memory, plus a user-mode app
— with the same UI concept and flow as the macOS app
([Platform/MacOS](../MacOS)):

- **Spoof tab** — the spoofable values card, **Customize Value**, the
  **Start Spoof** button (opens the "Before you spoof" warning with the
  "I know that a hard restart will revert every changes" checkbox and a
  3-second **Spoof Now** hold button), the flow overlay with one log line per value,
  the **Spoof successful / Launch Roblox now?** panel, **Already Spoofed** +
  re-spoof confirmation, **Revert**, and **Clean Roblox traces**. Every launch
  force-closes any running Roblox process first, and **Launch Roblox** from the
  success panel or Already Spoofed card opens a **Launch Roblox as** picker
  with the saved accounts (or launch without an account).
  **Enable Advanced Settings** is off by default: the basic spoof changes the
  machine identity and serial numbers only, while turning it on unlocks
  CPU/GPU/RAM/SSD/battery company, model and size editing (hover the **(?)** for
  the warning tooltip). Battery fields are detected automatically and skipped
  on desktops without a battery.
- **Accounts tab** — import a `.ROBLOSECURITY` cookie (checked against
  `users.roblox.com`, avatar downloaded), then launch Roblox as that account.
- **Settings** — kernel target probe, boot check, revert, deep disk mode, data
  folder, and the environment rows (vulnerable driver, payload, HVCI, Secure
  Boot, kernel state).

Unlike the macOS build — which injects a dylib into Roblox so the swap lives
only inside that process — the Windows build changes the machine itself: a
signed Intel vulnerable driver (`iQVW64.SYS`) is loaded for the duration of the
spoof, maps `WraithPayload.sys` into non-paged pool, and the payload intercepts
what Windows answers to storage, SMBIOS and network queries while the app
rewrites the registry identity. **No test signing, no service install and no
reboot are needed.** A restart always brings the original machine back (the
kernel state lives in RAM), and **Revert** puts everything back without
restarting.

The kernel spoofing engine is adapted from the open-source kernel spoofer
[FiYHer/EASY-HWID-SPOOFER](https://github.com/FiYHer/EASY-HWID-SPOOFER)
(GPL-3.0) — the storage `\Driver\disk` hook, the SMBIOS physical-table patch,
the NDIS miniport MAC hook and the `nsiproxy` ARP flush. The BYOVD loading
technique and the user-mode phases (SystemReg cleanup, monitor EDID, NTUSER.DAT
ACL reset, WMI overwrite, winmgmt restart, Roblox SmartCleaner) are ported from
the reconstructed **Real 3.4.4** spoofer
(`opiumwarefree/reconstructed/real-spoofer`). See [NOTICE.md](NOTICE.md); this
folder is distributed under GPL-3.0 ([LICENSE](LICENSE)).

## Project layout

```
Platform/Windows/
├── build.ps1                     Windows build: WDK payload + Tauri UI + CLI + tests
├── build.sh                      macOS cross-check build (zig + cargo): tests, audit, payload objects, UI + CLI
├── LICENSE                       GPL-3.0 (from EASY-HWID-SPOOFER)
├── NOTICE.md                     attribution and what was changed
├── shared/
│   ├── wraith_abi.h              target mask + payload config structs (SMBIOS, disk, NIC)
│   ├── wraith_payload.h          manual-map payload contract (magic, version, actions, results)
│   ├── wraith_logic.h / .c       portable patch logic (SMBIOS, storage, ATA) — the code the payload runs
├── Driver/                       manual-mapped kernel payload (C11, no CRT)
│   ├── wraith_payload.c          DriverEntry: APPLY / RESTORE dispatch, results, formatter
│   ├── wraith_hook.c             module/pattern scan, dispatch hook engine, MmCopyMemory reads
│   ├── wraith_smbios.c           SMBIOS physical table: resolve, validate, patch, snapshot, restore
│   ├── wraith_storage.c          \Driver\disk hook + optional storport deep mode
│   ├── wraith_nic.c              NDIS miniport OID hook + nsiproxy ARP flush
│   └── wraith_driver.h           internals
├── Core/                         usermode engine shared by the app and the CLI (C++17)
│   ├── byovd.*                   iQVW64 BYOVD loader: temp service, \\.\Nal, PE manual mapper, cleanup
│   ├── identity.h / catalog.*    identity model, hardware presets, generation, validation
│   ├── state.* / json.*          state.json + accounts.json persistence (incl. resident payload session)
│   ├── machine_info.*            reads the real identifiers (registry, SMBIOS, NICs, disks)
│   ├── system_spoof.*            registry values, MAC NetworkAddress write + read-back, adapter restart
│   ├── real_phases.*             SystemReg, monitor EDID, NTUSER.DAT ACL, WMI overwrite, winmgmt/ipconfig
│   ├── registry_util.h           small typed registry helpers
│   ├── roblox.*                  Roblox processes, launch, SmartCleaner-style trace backup/restore
│   ├── accounts.*                Roblox cookie validation + avatar download (WinHTTP)
│   ├── capi.h / capi.cpp         C ABI for the Tauri UI: JSON snapshot, flows, accounts, probe
│   └── flow.*                    the spoof / revert flows, boot check, verification
├── Ui/                           WraithSpoofer.exe — Tauri 2 (Rust) + WebView2 UI
│   ├── Cargo.toml / Cargo.lock   tauri 2 + serde_json app crate (version 1.2.7)
│   ├── build.rs                  links libwraithcore.a, embeds icon/manifest/version via tauri-build
│   ├── tauri.conf.json           window 900x660, identifier, asset dir web/
│   ├── capabilities/default.json window permissions
│   ├── src/main.rs               #[tauri::command] wrappers over the Core C ABI
│   ├── web/                      index.html, styles.css, app.js — DirectWrite text, inline SVG icons
│   └── tools/                    zig linker/windres wrappers used by build.sh on macOS
├── App/                          legacy Win32 + GDI+ UI sources (kept for reference; manifest is used by Ui/build.rs)
│   ├── main.cpp / app.cpp / ui.cpp / canvas.cpp   previous GDI+ implementation
│   └── wraith.manifest           requireAdministrator manifest embedded by tauri-build
├── Ctl/main.cpp                  wraithctl.exe — status / probe / dump / apply / revert / verify / bootcheck
├── Tests/
│   ├── host/test_logic.c + run_tests.sh   portable logic unit tests + fuzzers (ASan/UBSan)
│   ├── audit_driver.py           static safety audit of payload + loader sources (110 checks)
│   ├── qemu-vm.sh                macOS QEMU sandbox helper (snapshot-safe VM testing)
│   └── scripts/
│       ├── guest-test.ps1        unattended in-VM self-test (probe, apply, verify, revert, cleanup)
│       ├── sandbox.ps1           Hyper-V VM + checkpoint + PowerShell Direct runner
│       ├── verify.ps1            read-only WMI/CIM/registry/SMBIOS comparison against the identity
│       └── safe-apply.ps1        guarded bare-metal test (restore point, boot watchdog, probe, verify)
└── Resources/
    ├── wraith.ico                app icon (generated from the macOS WraithIcon.png)
    ├── wraith-mark.png           brand mark
    └── drivers/
        ├── iQVW64.SYS            Intel vulnerable driver (BYOVD loader), sha256 4429f32d…
        └── HyperionSpoofer-Driver.sys   Real 3.4.4's own driver (fallback when the payload is missing)
```

## What is spoofed

| Value | Where Windows exposes it | How Wraith changes it |
|---|---|---|
| Machine GUID | `HKLM\SOFTWARE\Microsoft\Cryptography\MachineGuid` | registry (app), saved and restored |
| Serial Number | SMBIOS type 1 serial — `Win32_BIOS.SerialNumber`, `wmic csproduct get identifyingnumber`, `GetSystemFirmwareTable('RSMB')` | kernel payload: physical SMBIOS table patch (validated, snapshotted, restored on Revert) |
| System UUID (WMI) | `Win32_ComputerSystemProduct.UUID` | user-mode WMI overwrite = MachineGuid (Real phase) + SMBIOS type 1 UUID bytes |
| MAC Address | `GetAdaptersAddresses`, `ipconfig /all`, `Get-NetAdapter`, `Win32_NetworkAdapter` | registry `NetworkAddress` on every NIC class subkey with read-back + adapter restart + `ipconfig /renew`, plus the kernel NDIS miniport OID hook and ARP flush |
| Hostname | `GetComputerNameEx`, `Win32_OperatingSystem.CSName` | registry (`ComputerName`, `ActiveComputerName`, `Tcpip\Parameters`) + `SetComputerNameExW` |
| System Manufacturer / Model | `Win32_ComputerSystem`, `Win32_BaseBoard` | SMBIOS type 1/2 (+ type 3 chassis) |
| CPU Model | `Win32_Processor.Name`, registry `ProcessorNameString` | registry `HKLM\HARDWARE\DESCRIPTION\System\CentralProcessor\0` + SMBIOS type 4 `ProcessorVersion` |
| CPU Serial Number | `Win32_Processor.ProcessorId`, `wmic cpu get processorid` | SMBIOS type 4 `ProcessorId` (8 bytes) |
| GPU Model | `Win32_VideoController.Name`, Device Manager | display class registry `DriverDesc` |
| GPU Serial Number | (Windows exposes no GPU serial) | carried in the identity, shown in the UI and logs |
| RAM Serial Number / Company | `Win32_PhysicalMemory.SerialNumber` / `.Manufacturer` | SMBIOS type 17 + WMI `Win32_PhysicalMemory.SerialNumber` overwrite (Real phase) |
| SSD Serial Number / Company | `Win32_DiskDrive.SerialNumber` / `.Model`, `diskpart`, `Get-Disk` | kernel: `\Driver\disk` `IRP_MJ_DEVICE_CONTROL` hook rewriting `IOCTL_STORAGE_QUERY_PROPERTY(StorageDeviceProperty)`, `IOCTL_ATA_PASS_THROUGH` and `SMART_RCV_DRIVE_DATA` |
| Board Serial Number | `Win32_BaseBoard.SerialNumber` | SMBIOS type 2 serial |
| BIOS Version / Date | `Win32_BIOS.SMBIOSBIOSVersion`, `GetSystemFirmwareTable` | SMBIOS type 0 version / release date |
| Monitor identity | `HKLM\SYSTEM\CurrentControlSet\Enum\DISPLAY\*\*\Device Parameters\EDID` | EDID value replaced with random bytes of the same length; originals saved in `state.json` and restored on Revert |
| Hyperion registry marker | `HKEY_USERS\<SID>\SYSTEM\CurrentControlSet\Control\SystemReg` | deleted with `NtDeleteValueKey` while the hive is loaded (Real phase) |
| User hive ownership | `%USERPROFILE%\NTUSER.DAT` ACL | owner set to the current user, DACL reset to user + SYSTEM (Real phase; intentionally not reverted) |
| Deep disk mode (opt-in) | storport device property refresh | storport `RAID_UNIT_EXTENSION` serial rewrite + `RaidUnitRegisterInterfaces` — see "Deep mode" |
| Roblox local identity | `%LOCALAPPDATA%\Roblox`, `%TEMP%\roblox*`, Bloxstrap/Fishstrap versions, Start Menu links, `HKCU\Software\Roblox*` | moved to `Backups\traces-<time>\` with a JSON registry export when **Clean Roblox traces** is on; restored by **Revert** |

The spoof is **same-length**: SMBIOS strings are rewritten into the slot the
firmware allocated (the value is truncated or space-padded to the original
length, exactly like real BIOS serials), and disk descriptor strings are
truncated to the original NUL-terminated string. The values card shows what you
asked for; the log line and `verify.ps1` show what Windows actually reports.

## How it works

### BYOVD loader (`Core/byovd.cpp`)

No driver is installed as a service and nothing is signed by us:

1. `iQVW64.SYS` (Intel's signed vulnerable driver) is copied to `%TEMP%` under a
   random `WraithSp…` name and loaded with `NtLoadDriver` under a temporary
   service key.
2. `\\.\Nal` is opened and IOCTL `0x80862007` gives checked kernel memory
   read/write, physical-address translation and physical mapping.
3. The loaded copy is hidden from the loaded-module list (LDR `BaseDllName`
   zeroed), its `PiDDBCacheTable` entry is removed best-effort, and the
   temporary driver file is overwritten with random bytes and deleted together
   with the service key when the session ends.
4. `WraithPayload.sys` is parsed in user mode, relocated for its pool base, its
   security cookie is fixed up, every import is resolved against `ntoskrnl`
   (a missing symbol aborts with its name), and the image is copied into
   non-paged pool (`ExAllocatePoolWithTag` tag `'EtwB'`). The pool is freed on
   every error path.
5. Kernel functions are called by temporarily patching `ntoskrnl!NtAddAtom`
   with a `mov rax, fn; jmp rax` stub through a physical remap (code pages are
   read-only) and invoking the user-mode syscall stub; the original bytes are
   **always** restored, even when the call fails.
6. The payload's configuration struct is found by the magic `WRTHCFG1` **in a
   writable section only** and must carry the matching version (`2`).

The payload stays resident in pool memory while the spoof is live, so Revert
can call its entry again with `RESTORE` and then free the pool. If
`WraithPayload.sys` is missing, Wraith falls back to Real 3.4.4's own
`HyperionSpoofer-Driver.sys` (one-shot; a restart is then required to restore
the kernel side).

### Kernel payload (`WraithPayload.sys`)

| File | What it does |
|---|---|
| `wraith_payload.c` | `DriverEntry(NULL, NULL)` validates the magic byte by byte and the version, then dispatches `APPLY` (SMBIOS → disk hook → deep disk patch → NIC hook) or `RESTORE` (SMBIOS restore → deep disk restore → unhook storage/NIC → wait for `in_flight` and `pending_completions` to drain, up to 3 s). Every result (applied / unsupported / failed masks, SMBIOS stats, installed hooks, stage, error text) is written back into the shared config struct. |
| `wraith_hook.c` | Finds `ntoskrnl`/driver bases via `SystemModuleInformation`, scans executable sections for byte patterns, installs dispatch hooks on other drivers' `MajorFunction[IRP_MJ_DEVICE_CONTROL]`, and reads foreign kernel pointers with `MmCopyMemory` instead of dereferencing them. |
| `wraith_smbios.c` | Gets the `ntoskrnl` base from the loader config, locates `WmipSMBiosTablePhysicalAddress` / `WmipSMBiosTableLength` by pattern, sanity checks the physical address (< 4 GB) and length, maps the table with `MmMapIoSpace(MmNonCached)`, validates it with `wraith_smbios_validate()` (type 0 first, clean walk, system + board structures), snapshots the untouched bytes into the in-image `g_WraithSmbiosSnapshot` buffer, and only then rewrites strings/UUID via `wraith_smbios_apply()`. **RESTORE** writes the snapshot back. If the pattern is missing after a Windows update, the target reports "unsupported" and nothing is written. |
| `wraith_storage.c` | Hooks `\Driver\disk`'s device-control dispatch. On the way back from the real driver, a completion routine rewrites the `IOCTL_STORAGE_QUERY_PROPERTY(StorageDeviceProperty)` descriptor and ATA IDENTIFY data (word-swapped, space padded). Deep mode patching is opt-in. |
| `wraith_nic.c` | Walks the NDIS global filter block list (every pointer read with `MmCopyMemory`, walk capped at 64), resolves each miniport `\Device\{GUID}`, hooks its device-control dispatch so `OID_802_3_PERMANENT_ADDRESS` / `OID_802_3_CURRENT_ADDRESS` answers carry the spoofed MAC, and hooks `\Driver\nsiproxy` so the ARP cache is emptied while the spoof is live. |

**Hook safety.** Every hook keeps a reference on the driver object it hooked,
only restores the pointer if it still points at our replacement, and never
clears the saved `Original` pointer (a thread that resolved our routine just
before unhook can still forward the IRP). The payload keeps `in_flight` and
`pending_completions` counters; every completion context is pool-tagged, freed
exactly once, and counted from install until completion. `RESTORE` sets a
pass-through flag first and reports stage `RESTORED` only after the counters
drained; `flow::revert` frees the pool only after seeing that stage.

**Why a bad pattern cannot corrupt memory.** The pattern scans are the only
place where a Windows update can shift something. Everything downstream of them
validates before writing:

1. physical address and length are range-checked;
2. the mapped SMBIOS table must pass `wraith_smbios_validate()`;
3. every patch is bounds-checked inside `shared/wraith_logic.c` — the same C
   file that the host tests fuzz with ASan and UBSan;
4. deep mode validates the old serial as 4–64 printable ASCII bytes in a kernel
   pointer before writing, and its walk is capped.

If validation fails the target is reported as **unsupported** and skipped — the
payload never guesses.

**After a restart.** `flow::kernelRestoreResident()` checks the saved boot id
before touching a "resident" payload: after a restart the old pool address
belongs to someone else, so it never calls the stale entry — the kernel is
stock again and only user-mode values are restored by the boot check.

### User-mode phases (ported from Real 3.4.4)

| File | Phase |
|---|---|
| `Core/system_spoof.cpp` | Registry identity, MAC `NetworkAddress` written to every NIC class subkey with read-back and adapter restart, adapter flush / ARP flush |
| `Core/real_phases.cpp` | Remove Hyperion's `SystemReg` value, randomize monitor EDID registry values (same-length random bytes, originals saved), reset `NTUSER.DAT` owner + DACL, overwrite WMI UUID / RAM serial, restart `winmgmt`, `ipconfig /renew` |
| `Core/roblox.cpp` | Real's SmartCleaner list, but moved to `Backups\traces-<time>\` instead of deleted: local/temp Roblox folders, Bloxstrap/Fishstrap versions, Start Menu shortcuts, and recursive `HKCU` registry-tree JSON export (`Software\Roblox`, `Software\Roblox Corporation`) |

`flow::spoof()` is the same sequence as the macOS app:

```
Closing Roblox processes…
Clearing previous spoof…          (only when already spoofed)
Loading vulnerable driver…        (iQVW64.SYS load + \\.\Nal)
Spoofing Machine GUID…            (registry)
Spoofing Serial Number…           (BYOVD: map payload, APPLY — SMBIOS + disk + NIC hooks)
Spoofing MAC Address…             (NetworkAddress + adapter restart + ARP flush + ipconfig /renew)
Spoofing Hostname…
Spoofing System Model…
Spoofing CPU Model…
Spoofing CPU Serial Number…
Spoofing GPU Model…
Spoofing GPU Serial Number…
Spoofing RAM Serial Number…
Spoofing RAM Company…
Spoofing SSD Serial Number…
Spoofing SSD Company…
Spoofing Board Serial Number…
Spoofing BIOS Version…
Spoofing Monitor Identity…        (EDID randomization, original saved)
Removing Hyperion registry marker… (HKU\<SID>\...\SystemReg)
Resetting user hive ownership…    (NTUSER.DAT owner/DACL)
Rewriting WMI serials…            (winmgmt restart + WMI Put)
Cleaning Roblox traces…           (optional, moved to Backups\traces-<time>\)
Finalizing spoof profile…
```

Before applying, `flow::spoof()` captures the original values
(`OriginalSnapshot`: MachineGuid, hostname values, CPU name, GPU DriverDesc,
NIC `NetworkAddress` values, monitor EDID values, registry snapshot).
**Revert** restores them, restores Roblox data, asks the resident payload to
`RESTORE` (SMBIOS, deep disk, unhook, drain) and frees its pool, restarts
`winmgmt`, rerolls the draft identity while keeping the chosen companies and
models — like the macOS app. If the kernel payload cannot be restored, the
state keeps the session so Revert can be retried, and restarting is always a
safe fallback.

**Boot check.** A spoof is tied to the boot session (boot time, UTC seconds).
When the app (or `wraithctl bootcheck`) starts and detects a different boot id
while a spoof is marked active, the kernel is stock again and the user-mode
registry/EDID values are restored automatically, with the macOS-style message:
*"Your previous spoof ended after the restart. Your original values are back."*

State lives in `%ProgramData%\Wraith Spoofer\` (`state.json`, `accounts.json`,
`Backups\`, `Avatars\`, `wraith.log`). The resident payload session (entry,
pool, config addresses) is stored in `state.json` while the spoof is active.

## Build

### On Windows (the real build)

Requirements:

- Visual Studio 2022 (or Build Tools) with **Desktop development with C++**
- Windows SDK 10 and the **WDK 10** matching it (the script picks the newest
  installed WDK that ships `km\ntddk.h` and `Lib\<ver>\km\x64\ntoskrnl.lib`)
- Rust stable with Cargo (default `x86_64-pc-windows-msvc` toolchain) from
  <https://rustup.rs> — it builds the Tauri UI
- WebView2 Runtime (included with Windows 11; install the Evergreen WebView2
  Runtime on Windows 10 if it is missing) and network access on the first
  `cargo build` to fetch the Tauri crates
- `signtool.exe` is **not** needed: iQVW64.SYS is already signed

```powershell
cd Platform\Windows
.\build.ps1 -RunTests
```

Outputs in `build\bin\`:

| File | What it is |
|---|---|
| `WraithPayload.sys` | manual-map kernel payload (unsigned, no CRT, relocatable; mapped by the loader) |
| `WraithSpoofer.exe` | Tauri 2 (Rust) + WebView2 GUI app — icon, version 1.2.7 and the `requireAdministrator` manifest embedded by `tauri-build`; crisp DirectWrite text and inline SVG icons |
| `wraithctl.exe` | command-line front end / test driver |
| `drivers\iQVW64.SYS` | BYOVD loader driver (copied from `Resources\drivers`) |
| `drivers\HyperionSpoofer-Driver.sys` | Real 3.4.4 fallback driver (copied from `Resources\drivers`) |

`-SkipDriver`, `-SkipApp` (skips the CLI and the Tauri UI), `-RunTests` control
the steps. The payload is linked
with `/FIXED:NO /NODEFAULTLIB` so it always carries a relocation table and any
accidental CRT dependency fails the link instead of adding imports the manual
mapper cannot resolve.

### On macOS (cross-check build, no Windows needed)

Requires `zig` and Rust with the Windows GNU target:

```sh
rustup target add x86_64-pc-windows-gnu
./build.sh
```

1. runs the host logic tests (clang, ASan + UBSan),
2. runs the static source audit,
3. compiles every payload source to x64 COFF objects against DDK headers,
4. compiles Core/CLI, archives `build/windows/libwraithcore.a`, links
   `build/windows/wraithctl.exe` with zig's Windows toolchain, then builds the
   Tauri UI with `cargo` (`x86_64-pc-windows-gnu`) into
   `build/windows/WraithSpoofer.exe` and copies `WebView2Loader.dll` beside it
   (the GNU build links the WebView2 loader dynamically; the MSVC build links
   it statically), plus the signed drivers in `build/windows/drivers/`.

It proves the sources build cleanly and link, but it does **not** produce
`WraithPayload.sys` — build the payload image on Windows with `build.ps1`.
Keep `WraithSpoofer.exe` and `WebView2Loader.dll` together when running the
cross-built exe.

## Testing the driver without bricking the PC

The question a kernel spoofer has to answer is "what happens if a pattern
shifts after a Windows update, a hook is wrong, or the vulnerable driver is
refused?" Wraith answers it in six layers, from cheapest to most realistic:

### 1. Host unit tests — run on the Mac before anything touches Windows

```sh
./Tests/host/run_tests.sh
```

Compiles `shared/wraith_logic.c` (the exact file the payload runs) with
clang + AddressSanitizer + UndefinedBehaviorSanitizer and runs **16,156
checks**: generators, validators, SMBIOS fixture patching, same-length rewrite
invariants, UUID byte-order round trip, descriptor + ATA patching, and two
fuzzers — **4,000 SMBIOS iterations** (random truncations + byte corruptions)
and **6,000 storage descriptor iterations** (random lengths, hostile offsets,
`Size` fields bigger than the buffer). Any out-of-bounds write in the patch
logic would have been a bugcheck in ring 0; here it is a sanitizer report.

### 2. Static source audit

```sh
python3 Tests/audit_driver.py
```

**110 checks** on the payload and loader sources: magic/version contract,
APPLY/RESTORE dispatch, RESTORE stops hooks first and waits for in-flight calls
and pending completions before the stage becomes `RESTORED`, the flow frees the
pool only after that stage and never calls a stale entry after a restart,
hooks installed ⇔ restored, balanced counters, pattern scans check for NULL,
SMBIOS validation before any write and snapshot before patch, every
`MmMapIoSpace` paired with an unmap, untagged pool absent, the BYOVD loader
always restores the `NtAddAtom` stub, frees the pool on failure, overwrites and
deletes the temp driver, removes the service key, only patches config in a
writable section, and the Real phases back up EDID / set owner + DACL / release
COM. Both this and the unit tests run automatically in `./build.sh` and in
`build.ps1 -RunTests`.

### 3. Live probe — resolves everything, writes nothing

```powershell
.\build\bin\wraithctl.exe status
.\build\bin\wraithctl.exe probe
```

`status` shows administrator, HVCI, Secure Boot, whether `iQVW64.SYS`,
`WraithPayload.sys` and the fallback driver are present, and the spoof state.

`probe` loads iQVW64.SYS, reads `ntoskrnl` through `\\.\Nal`, resolves the
SMBIOS physical address and length by pattern, maps and validates the table,
then unloads the driver and cleans up. It reports each step with the reason
(e.g. `SMBIOS pattern not found`, `table rejected: ...`) and **does not write a
single byte** to the machine. Exit code 0 = table validated, 1 = not validated,
2 = the vulnerable driver could not be loaded (HVCI / blocklist — see below).

### 4. VM sandbox — throwaway Windows, checkpoint rollback

On a Windows PC with Hyper-V (Pro/Enterprise):

```powershell
# first time only: creates a Gen2 VM and boots the Windows installer
.\Tests\scripts\sandbox.ps1 -VMName WraithSandbox -Iso D:\isos\Win11.iso -VhdxPath D:\vms\WraithSandbox\disk.vhdx
# after Windows is installed in the VM (local admin with password):
.\Tests\scripts\sandbox.ps1 -VMName WraithSandbox -Credential (Get-Credential <admin>)
```

`sandbox.ps1` takes a checkpoint `wraith-clean`, pushes `wraithctl.exe`,
`WraithPayload.sys`, `drivers\` and the test scripts into the VM over
PowerShell Direct, runs `guest-test.ps1` as SYSTEM (environment → probe →
loader cleanup check → apply a random identity → read every surface back →
`verify.ps1` → revert → check no `WraithSp*` service key or temp file left →
compare every original value is back → event-log bugcheck check) and then
**restores the checkpoint**. No test signing and no reboot are needed. Even a
bugcheck only costs a rollback.

On macOS, `Tests/qemu-vm.sh` does the same with QEMU and `-snapshot` (every
session is discarded on shutdown; named snapshots via `qemu-img snapshot`).
Because the payload is x64, an Apple Silicon Mac runs the guest under software
emulation, which is slow — fine for a one-off check, tedious for iteration.

### 5. Bare metal with a watchdog — the moment of truth, made reversible

```powershell
.\Tests\scripts\safe-apply.ps1
```

1. requires administrator, shows the environment (warns if Memory Integrity is
   on), checks the payload and drivers are present,
2. creates a System Restore point and exports the BCD store to
   `%ProgramData%\Wraith Spoofer\Backups\bcd-export`,
3. registers a **startup watchdog** task (`WraithSpooferWatchdog`) that runs
   `wraithctl revert` as SYSTEM at the next boot — so if the machine ever
   bugchecked, the next boot restores the user-mode registry/EDID values on its
   own (after a restart the kernel is stock again, so the watchdog never
   touches the old pool address),
4. runs `wraithctl probe` (stops here if the driver cannot be loaded or the
   SMBIOS path fails — no writes were made),
5. applies a fresh random identity, reads the values back through WMI/CIM,
   runs `verify.ps1`,
6. only after every check passes does it unregister the watchdog.

The kernel side never writes to disk: the SMBIOS original bytes live in the
payload's pool image, the hooks live in RAM, and iQVW64's temporary file and
service key are removed before the app returns. A restart always returns the
machine to stock. `-RevertAtEnd` also tests the revert path in the same run.

### 6. Independent verification

`Tests/scripts/verify.ps1` is read-only and does not trust the loader: it
reads `Win32_BIOS`, `Win32_ComputerSystem`, `Win32_BaseBoard`,
`Win32_Processor`, `Win32_VideoController`, `Win32_DiskDrive`, `Get-NetAdapter`,
the MachineGuid registry value, and the **SMBIOS firmware table** (via
`GetSystemFirmwareTable('RSMB')`) directly, and compares them with the identity
in `state.json` (same prefix rule as the payload's same-length rewrite).
`wraithctl verify` performs the same comparison against what
`Core/machine_info.cpp` reads.

## Using it

1. `build.ps1 -RunTests` on Windows.
2. Run `WraithSpoofer.exe` as administrator (the manifest asks for elevation).
3. Tick the warning box, hold **Start Spoof** for 3 seconds, watch the flow.
4. **Launch Roblox** or **Finish**; **Revert** (or a restart) restores the real
   machine.
5. Settings → **Probe kernel targets** shows whether the vulnerable driver can
   be loaded and the SMBIOS path still resolves on this Windows build;
   **Deep disk mode**, **Run boot check**, **Revert now** are there too.

`wraithctl` reference:

```
status                      environment, files and spoof state
probe                       BYOVD probe: resolve and validate the kernel SMBIOS path (writes nothing)
dump                        show the machine's real identifiers
apply [--random] [--deep] [--clean]   apply the draft or a fresh random identity
revert                      restore the real values and unload the kernel payload
verify [--json]             compare the live machine with the active identity
bootcheck                   restore after a restart if a spoof was active
accounts <cookie>           validate a .ROBLOSECURITY cookie
```

## Deep disk mode (opt-in)

`wraithctl apply --deep` or Settings → *Deep disk mode* additionally rewrites
the serial stored in storport's `RAID_UNIT_EXTENSION` (offset `0x70` on
Windows 10/11 x64) and asks storport to refresh the device's registry
properties — the same technique as EASY-HWID-SPOOFER/mutante — so the device
instance itself carries the new serial. That touches undocumented,
build-specific offsets, which is why it is off by default: the payload must find
the storport pattern and at least one disk extension with a printable serial
before anything is written, the write is guarded by `MmIsAddressValid`, and the
original serials are kept in the payload for `RESTORE`. If the pattern is
missing the target is reported `unsupported` and deep mode is skipped, not
guessed. With the one-shot Hyperion fallback driver, deep mode's original
serials are only restored by a restart.

## Requirements and limitations

- **Windows 10/11 x64**. The payload is built for x64 only.
- **BYOVD needs `iQVW64.SYS` to load.** Intel's signed driver is on Microsoft's
  vulnerable-driver blocklist on newer builds, and **Memory Integrity (HVCI)**
  can refuse it too: if `wraithctl probe` returns exit 2 with *"iQVW64.SYS was
  refused"*, turn HVCI off (Windows Security → Device security → Core
  isolation) or disable the Microsoft vulnerable driver blocklist. No test
  signing and no watermark are involved.
- **Secure Boot** can stay on.
- Loading `iQVW64.SYS` briefly creates a temporary `WraithSp…` service, driver
  file and loaded-module entry; Wraith removes the service key, overwrites and
  deletes the file, and hides the LDR name / `PiDDBCache` entry best-effort.
  Anti-cheats that enumerate loaded kernel modules during the spoof will see
  `iQVW64.SYS` (Real 3.4.4 behaves the same way).
- SMBIOS values come back **truncated/space-padded to the original firmware
  slot length** (that is how a real BIOS serial looks) — `verify.ps1` compares
  with that rule and the log line shows when a target was skipped.
- Windows caches some device properties (PnP device instance, WMI storage
  provider). The hook path covers `IOCTL_STORAGE_QUERY_PROPERTY`, ATA
  pass-through and SMART reads; deep mode is the one that refreshes the PnP
  device. WMI UUID and RAM serial are overwritten directly and `winmgmt` is
  restarted; WMI classes that read only their boot-time cache may keep the old
  value until the provider re-queries.
- Monitor EDID registry values are randomized (same byte length, originals
  restored on Revert). `NTUSER.DAT` ownership/DACL reset is a cleanup phase and
  is intentionally not reverted.
- A **restart** ends the kernel spoof (the payload lives in pool memory mapped
  by iQVW64); the registry values persist until the app (or `wraithctl
  bootcheck`) notices the new boot session and restores them.
- If `WraithPayload.sys` is missing, the app falls back to Real's
  `HyperionSpoofer-Driver.sys`, which is one-shot: Revert cannot restore kernel
  values or deep disk serials until a restart.
- Display resolution, Windows version, locale, IP address, TPM attestation and
  Secure Boot state are not changed.
- GPU serial has no Windows surface; it is part of the identity, shown in the
  UI and logs.
- Account **Launch Roblox** opens the Roblox player (with the spoof active,
  system-wide); Windows Roblox keeps its own signed-in session, so the cookie
  is stored for validation/avatar and the launch itself is not a cookie
  injection like the macOS dylib does. The post-spoof account picker shows the
  saved accounts and records the selected account's last-launched time.
- Hardware identifiers are all the spoofer touches. Kernel drivers and HWID
  changes can violate the terms of service of games and platforms. Use it on
  hardware you own.
- `Platform/Windows` is GPL-3.0 because the kernel payload is derived from
  EASY-HWID-SPOOFER (GPL-3.0). The bundled `iQVW64.SYS` is Intel's signed
  driver and `HyperionSpoofer-Driver.sys` comes from the Real 3.4.4
  reconstruction; see [NOTICE.md](NOTICE.md). The macOS platform folder is
  unaffected.

## What was verified on this Mac (macOS 27.2.1, Apple M2)

- `Tests/host/run_tests.sh` — **16,184 checks, 0 failures** under ASan + UBSan
  (incl. 4,000 SMBIOS fuzz + 6,000 descriptor fuzz iterations).
- `Tests/audit_driver.py` — **110 checks, 0 failed**.
- `./build.sh` — all six payload sources compile to x64 COFF objects with
  `-Wall -Wextra`; all Core/Ctl sources compile; `wraithctl.exe` (console) and
  the Tauri UI `WraithSpoofer.exe` (GUI subsystem, PE32+ x86-64) link with the
  C++ core; the manifest (`requireAdministrator`), icon and version 1.2.7 are
  embedded; `WebView2Loader.dll` and the signed drivers are copied next to it.
- The Tauri frontend was exercised in a desktop browser harness with mocked
  IPC at the 900x660 window size (spoof/customize/accounts/settings dialogs,
  flow overlay, success panel, active state) with no console errors.
- Not runnable from macOS without a Windows machine: `build.ps1` (MSVC +
  WDK + Cargo; no PowerShell on this Mac, so the updated script was reviewed
  by inspection), building `WraithPayload.sys` with MSVC/WDK, loading
  `iQVW64.SYS` through `NtLoadDriver`, the BYOVD probe/apply/verify/revert on
  a real Windows build, and the Tauri UI inside WebView2 itself (its frontend
  was exercised in a desktop browser harness with mocked IPC). Run
  `build.ps1`, then `wraithctl status` / `probe`, then `safe-apply.ps1` or the
  VM sandbox on Windows.
