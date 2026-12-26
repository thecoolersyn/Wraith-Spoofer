#!/usr/bin/env python3
"""Static safety audit of the Wraith Spoofer kernel sources.

The kernel payload runs in ring 0 and is mapped by a vulnerable driver, where a
mistake is a bugcheck; the BYOVD loader runs as admin and touches kernel memory
through iQVW64. Before any of it runs on a real machine, this audit looks for
the patterns that usually break spoofers:

  * hooks that are installed without a matching restore / unload wait
  * completion routines that are queued without a matching decrement
  * pattern scans whose NULL result is used without a check
  * MmMapIoSpace without MmUnmapIoSpace, untagged pool, unbounded string calls
  * writes into another driver's memory without validating it first
  * a payload that is freed while hooks or completions may still reference it
  * a BYOVD session that leaves its service key, temp driver or patch behind
  * user-mode phases that change the machine without keeping a backup

Usage: python3 Tests/audit_driver.py   (exit code 0 = all checks pass)
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DRIVER = os.path.join(ROOT, "Driver")
SHARED = os.path.join(ROOT, "shared")
CORE = os.path.join(ROOT, "Core")

FILES = ["wraith_hook.c", "wraith_smbios.c", "wraith_storage.c", "wraith_nic.c", "wraith_payload.c"]

failures = []
checks = 0


def read(name, base=DRIVER):
    with open(os.path.join(base, name), "r", encoding="utf-8", errors="replace") as f:
        return f.read()


def check(name, ok, detail=""):
    global checks
    checks += 1
    if ok:
        print("  PASS  %s" % name)
    else:
        print("  FAIL  %s%s" % (name, (" - " + detail) if detail else ""))
        failures.append(name)


def count(pattern, text):
    return len(re.findall(pattern, text))


def main():
    print("Wraith kernel source safety audit")
    sources = {name: read(name) for name in FILES}
    all_src = "\n".join(sources.values())
    payload_c = sources["wraith_payload.c"]
    hook_c = sources["wraith_hook.c"]
    smbios_c = sources["wraith_smbios.c"]
    storage_c = sources["wraith_storage.c"]
    nic_c = sources["wraith_nic.c"]
    logic_c = read("wraith_logic.c", SHARED)
    logic_h = read("wraith_logic.h", SHARED)
    abi_h = read("wraith_abi.h", SHARED)
    payload_h = read("wraith_payload.h", SHARED)
    byovd_c = read("byovd.cpp", CORE)
    flow_c = read("flow.cpp", CORE)
    phases_c = read("real_phases.cpp", CORE)

    print("\npayload lifecycle")
    check("DriverEntry validates the magic byte by byte (no literal in .rdata)",
          all(("cfg->magic[%d] != '%s'" % (i, c)) in payload_c for i, c in enumerate("WRTHCFG1"))
          and '"WRTHCFG1"' not in all_src)
    check("DriverEntry checks the payload version and rejects a mismatch",
          "cfg->version != WRAITH_PAYLOAD_VERSION" in payload_c and "STATUS_REVISION_MISMATCH" in payload_c)
    check("DriverEntry dispatches APPLY and RESTORE",
          "cfg->action == WRAITH_PAYLOAD_ACTION_APPLY" in payload_c
          and "return WraithPayloadApply(cfg);" in payload_c
          and "cfg->action == WRAITH_PAYLOAD_ACTION_RESTORE" in payload_c
          and "return WraithPayloadRestore(cfg);" in payload_c)
    check("payload applies the SMBIOS table first",
          "WraithSmbiosApply(&cfg->smbios, &smbios_result)" in payload_c)
    check("payload installs the disk hook, deep disk patch and NIC hook",
          "WraithStorageInstall()" in payload_c
          and "WraithDiskPhysicalApply(&cfg->disk, &disks)" in payload_c
          and "WraithNicInstall()" in payload_c)
    check("payload records applied, unsupported and failed target masks",
          "cfg->applied = g_Wraith.Applied;" in payload_c
          and "cfg->unsupported = g_Wraith.Unsupported;" in payload_c
          and "cfg->failed = g_Wraith.Failed;" in payload_c)
    check("APPLY marks the stage DONE only after every target ran",
          payload_c.index("cfg->applied = g_Wraith.Applied;") < payload_c.index("cfg->stage = WRAITH_PAYLOAD_STAGE_DONE;"))
    check("RESTORE stops new hook activity before uninstalling",
          "InterlockedExchange(&g_Wraith.unloading, 1);" in payload_c
          and payload_c.index("InterlockedExchange(&g_Wraith.unloading, 1);") < payload_c.index("WraithStorageUninstall();"))
    check("RESTORE puts the original SMBIOS table back",
          "(void)WraithSmbiosRestore();" in payload_c)
    check("RESTORE restores deep-mode disk serials and removes all hooks",
          "WraithDiskPhysicalRestore();" in payload_c
          and "WraithStorageUninstall();" in payload_c
          and "WraithNicUninstall();" in payload_c)
    check("RESTORE waits for in-flight hook calls and pending completions",
          "g_Wraith.in_flight" in payload_c and "g_Wraith.pending_completions" in payload_c
          and "KeDelayExecutionThread" in payload_c and "waited < 3000" in payload_c)
    check("RESTORE clears the active config under the spinlock",
          "RtlZeroMemory(&g_Wraith.Config, sizeof(g_Wraith.Config));" in payload_c
          and "KeAcquireSpinLock(&g_Wraith.Lock, &irql);" in payload_c)
    check("RESTORE marks the stage RESTORED after draining",
          payload_c.index("KeDelayExecutionThread") < payload_c.index("cfg->stage = WRAITH_PAYLOAD_STAGE_RESTORED;"))
    check("payload writes its diagnostics back into the shared config",
          "wraith_trim_copy(cfg->detail, sizeof(cfg->detail), g_Wraith.LastError);" in payload_c)

    print("\nloader / payload contract")
    check("shared payload magic matches the loader search constant",
          'WRAITH_PAYLOAD_MAGIC_TEXT "WRTHCFG1"' in payload_h
          and "{'W', 'R', 'T', 'H', 'C', 'F', 'G', '1'}" in byovd_c)
    check("loader only patches a config struct inside a writable section",
          "s.characteristics & 0x80000000 /* IMAGE_SCN_MEM_WRITE */" in byovd_c
          and "off + sizeof(wraith_payload_config) <= span" in byovd_c)
    check("loader checks the version field next to the magic",
          "rd32(p + 8) != WRAITH_PAYLOAD_VERSION" in byovd_c)
    check("loader refuses a config larger than the image struct",
          "config.size() > configSize" in byovd_c)
    check("loader checks the payload entry returned STATUS",
          "mapped.driverStatus < 0" in flow_c)
    check("flow requires the payload stage DONE before keeping it",
          "out.stage != WRAITH_PAYLOAD_STAGE_DONE" in flow_c)
    check("flow frees the payload pool when the stage check fails",
          count(r"loader\.freePool\(mapped\.pool, nullptr\);", flow_c) >= 2)
    check("flow only frees the pool after a reported RESTORE",
          "out.stage < WRAITH_PAYLOAD_STAGE_RESTORED" in flow_c
          and flow_c.index("out.stage < WRAITH_PAYLOAD_STAGE_RESTORED") <
          flow_c.index("loader.freePool(mapped.pool, &freeErr);"))
    check("flow keeps the kernel session for a retry when RESTORE fails",
          "Keep state->kernel" in flow_c and "if (!kernelRestoreResident(state, &detail, &kerr))" in flow_c)
    check("flow does not stack a new payload when the old one cannot be restored",
          "Restart Windows before spoofing again." in flow_c)
    check("kernel restore never calls a stale payload after a restart",
          "if (state::bootChanged(state->bootId))" in flow_c
          and flow_c.index("if (state::bootChanged(state->bootId))") <
          flow_c.index("byovd::VulnerableLoader loader;", flow_c.index("kernelRestoreResident")))

    print("\nhooks")
    check("hook install keeps a driver object reference", "ObReferenceObject(driver)" in hook_c)
    check("unhook checks the pointer is still ours before restoring",
          "if (hook->DriverObject->MajorFunction[hook->MajorFunction] == hook->Replacement)" in hook_c)
    check("unhook dereferences the kept driver object", "ObDereferenceObject(hook->DriverObject)" in hook_c)
    check("unhook keeps Original for late threads", "hook->Original is kept" in hook_c)
    check("disk hook returns early when Original is missing",
          "if (!original)" in storage_c)
    check("NIC hook returns early when Original is missing", "if (!original)" in nic_c)
    check("nsiproxy hook returns early when Original is missing", nic_c.count("if (!original)") >= 2)
    for name, src in sources.items():
        inc = count(r"InterlockedIncrement\(&g_Wraith\.in_flight\)", src)
        dec = count(r"InterlockedDecrement\(&g_Wraith\.in_flight\)", src)
        check("%s balances in_flight increments/decrements (%d/%d)" % (name, inc, dec), inc == dec)
    total_pending_inc = count(r"InterlockedIncrement\(&g_Wraith\.pending_completions\)", all_src)
    total_pending_dec = count(r"InterlockedDecrement\(&g_Wraith\.pending_completions\)", all_src)
    check("pending completion counter is balanced (%d/%d)" % (total_pending_inc, total_pending_dec),
          total_pending_inc == total_pending_dec and total_pending_inc == 2)
    check("both completion contexts are freed", count(r"ExFreePoolWithTag\(ctx, WR_TAG\)", all_src) >= 2)
    check("chained completion honours the original control flags",
          "WraithShouldInvokeOld" in hook_c and "SL_INVOKE_ON_ERROR" in storage_c and "SL_INVOKE_ON_CANCEL" in storage_c)
    check("completion marks pending IRPs", all_src.count("IoMarkIrpPending(irp)") >= 2)

    print("\npattern scanning and pointer validation")
    scans = [
        ("wraith_smbios.c", "WraithFindPatternImage(base, kWraithPatternSmbiosPhys"),
        ("wraith_smbios.c", "WraithFindPatternImage(base, kWraithPatternSmbiosLen"),
        ("wraith_nic.c", "WraithFindPatternImage(base, kWraithPatternFilterList"),
        ("wraith_nic.c", "WraithFindPatternImage(base, kWraithPatternIfBlock"),
        ("wraith_storage.c", "WraithFindPatternImage(base, kWraithPatternRaidRegister"),
    ]
    for fname, needle in scans:
        text = sources[fname]
        idx = text.find(needle)
        ok = idx >= 0
        if ok:
            window = text[idx: idx + 500]
            ok = ("if (!hit" in window) or ("if (!ifBlockHit" in window)
            if "kWraithPatternRaidRegister" in needle:
                ok = "if (!apply.reg)" in sources["wraith_storage.c"]
        check("%s checks the NULL result of %s" % (fname, needle.split(",")[1].strip()), ok)
    check("SMBIOS physical address range validated before MmMapIoSpace",
          "phys == 0 || phys > 0xFFFFFFFFULL" in smbios_c
          and "length < 0x30 || length > WRAITH_SMBIOS_MAX_LEN" in smbios_c)
    check("SMBIOS physical address read through checked kernel reads",
          "if (!WraithReadVirtual((PVOID)target, &phys, sizeof(phys)))" in smbios_c
          and "if (!WraithReadVirtual((PVOID)target, &length, sizeof(length)))" in smbios_c)
    check("ntoskrnl base comes from the loader and is checked",
          "PVOID base = g_Wraith.KernelBase;" in smbios_c
          and "g_Wraith.KernelBase = (PVOID)(ULONG_PTR)cfg->ntoskrnl_base;" in payload_c
          and "if (!base)" in smbios_c)
    check("SMBIOS table validated before any byte is written",
          "if (!wraith_smbios_validate(table, length, res->reason" in logic_c
          and logic_c.index("if (!wraith_smbios_validate(table, length, res->reason") <
          logic_c.index("wr_smb_patch_string(table, pos"))
    check("SMBIOS snapshot is taken before the table is patched",
          smbios_c.index("RtlCopyMemory(g_WraithSmbiosSnapshot, mapped, length);") <
          smbios_c.index("wraith_smbios_apply((uint8_t *)mapped"))
    check("SMBIOS re-apply starts from the pristine snapshot",
          "RtlCopyMemory(mapped, g_WraithSmbiosSnapshot, length);" in smbios_c)
    check("SMBIOS snapshot length is bounded by the validated max",
          "g_WraithSmbiosSnapshot[WRAITH_SMBIOS_MAX_LEN]" in payload_c
          and "length > WRAITH_SMBIOS_MAX_LEN" in smbios_c)
    check("NDIS pointers read through MmCopyMemory", nic_c.count("WraithReadVirtual(") >= 5)
    check("NDIS walk is capped", "WR_MAX_FILTERS" in nic_c)
    check("storport serial STRING validated", "WrRaidReadString" in storage_c and "out->Length < 4 || out->Length > 64" in storage_c)
    check("storport serial buffer is a kernel pointer", "out->Buffer < (ULONG_PTR)0xFFFF800000000000ull" in storage_c)
    check("storport write validates the target pages", "MmIsAddressValid(serial.Buffer)" in storage_c)
    check("storport walk is capped", "guard++ < 256" in storage_c)
    check("WraithReadVirtual rejects user addresses and large copies",
          "0xFFFF800000000000ull" in hook_c and "length > 0x10000" in hook_c)
    check("WraithReadVirtual uses MmCopyMemory", "MmCopyMemory(out, source, length" in hook_c)
    check("module walk is capped", "WR_MAX_MODULES" in hook_c)
    check("section count is capped", "NumberOfSections > 96" in hook_c)

    print("\nresources and memory")
    map_calls = [m.start() for m in re.finditer(r"MmMapIoSpace\(", smbios_c)]
    unmapped = all("MmUnmapIoSpace(" in smbios_c[pos: pos + 2600] for pos in map_calls)
    check("every MmMapIoSpace call in smbios has a matching MmUnmapIoSpace on its path", unmapped and len(map_calls) == 2)
    check("SMBIOS mappings are non-cached", smbios_c.count("MmNonCached") >= 2)
    check("untagged ExAllocatePool not used", "ExAllocatePool(" not in all_src)
    for name in ("wraith_hook.c", "wraith_storage.c", "wraith_nic.c"):
        src = sources[name]
        if "ExAllocatePoolWithTag(" in src:
            check("%s frees what it allocates" % name, "ExFreePoolWithTag(" in src)
    check("no unbounded strcpy/strcat/sprintf in driver", not re.search(r"\b(strcpy|strcat|sprintf)\s*\(", all_src))
    check("driver formatter always caps output and terminates",
          "if (*pos + 1 >= cap)" in payload_c and "dst[*pos] = 0;" in payload_c)

    print("\nBYOVD loader (Core/byovd.cpp)")
    check("device path and IOCTL match iQVW64",
          'kDevicePath[] = L"\\\\\\\\.\\\\Nal"' in byovd_c and "kIoctlIqvw64 = 0x80862007" in byovd_c)
    check("iQVW64 is dropped under a random service name in %TEMP%",
          "s.serviceName = randomDriverName();" in byovd_c
          and "wraith_random_bytes(r, sizeof(r))" in byovd_c
          and "tempDirectory() + s.serviceName" in byovd_c)
    check("temp driver file is overwritten with random bytes before deletion",
          "wraith_random_bytes(noise.data(), noise.size());" in byovd_c
          and byovd_c.index("WriteFile(h, noise.data()") < byovd_c.index("DeleteFileW(imagePath.c_str());"))
    check("temporary service registry key is removed",
          "RegDeleteTreeW(HKEY_LOCAL_MACHINE, (std::wstring(kServicesKey) + serviceName).c_str());" in byovd_c)
    check("service is unloaded on every open failure path and in close()",
          count(r"unloadKernelService\(s\.nt, s\.serviceName, s\.tempPath\);", byovd_c) >= 5)
    check("device handle is closed on open failure paths",
          count(r"CloseHandle\(s\.device\);", byovd_c) >= 3)
    check("kernel calls restore the NtAddAtom stub even when the call fails",
          "kernelRead(ntadd, original, sizeof(original))" in byovd_c
          and "if (patched) restoreOk = io.kernelWriteProtected(ntadd, original, sizeof(original));" in byovd_c
          and byovd_c.index("kernelRead(ntadd, original, sizeof(original))") <
          byovd_c.index("io.kernelWriteProtected(ntadd, stub, sizeof(stub))") <
          byovd_c.index("userNtAddAtom(a1, a2, a3)") <
          byovd_c.index("restoreOk = io.kernelWriteProtected(ntadd, original, sizeof(original))"))
    check("callKernel has no early return between the patch and its restore",
          "return " not in byovd_c[byovd_c.index("userNtAddAtom(a1, a2, a3)"):
                                     byovd_c.index("restoreOk = io.kernelWriteProtected(ntadd, original, sizeof(original))")])
    check("code pages are patched through a physical remap, not a raw write",
          "kernelWriteProtected(uint64_t kernelDst" in byovd_c
          and "uint64_t phys = physicalAddress(kernelDst);" in byovd_c
          and "unmapIoSpace(mapped, (uint32_t)chunk);" in byovd_c)
    check("pool is freed when mapping fails after allocation",
          "auto failWith = [&](const std::string &why) {" in byovd_c
          and "k.freePool(pool);" in byovd_c[byovd_c.index("auto failWith"): byovd_c.index("auto failWith") + 160])
    check("one-shot payloads free their pool right after the call",
          "if (!keepResident) k.freePool(pool);" in byovd_c)
    check("payload pool uses a tagged non-paged allocation",
          "kTagEtwB = 0x42777445" in byovd_c and "allocPool(tailSize, kTagEtwB)" in byovd_c)
    check("unresolved imports abort the map and name the symbol",
          "unresolved import " in byovd_c and '*missing = moduleName + "!" + func;' in byovd_c)
    check("payload image sections are bounds-checked before copying",
          "section outside the image" in byovd_c and "section outside SizeOfImage" in byovd_c)
    check("relocations are applied for the pool base",
          "applyRelocations(pe, local, delta)" in byovd_c)
    check("loader probe uses kernel reads only and unmaps after reading",
          "VulnerableLoader::probeSmbios" in byovd_c
          and byovd_c.index("io.mapIoSpace(phys, length, &mapStatus)") <
          byovd_c.index("io.unmapIoSpace(mapped, length);"))
    check("probe validates the SMBIOS table before reporting success",
          "wraith_smbios_validate(table.data(), table.size()" in byovd_c)
    check("temporary driver cleanup hides LDR name and cache entry best-effort",
          "hideDriverName(k, s.device);" in byovd_c and "cleanupDriverCacheEntry(k, iqvw64, s.tempPath);" in byovd_c)
    check("unload waits for NtUnloadDriver before deleting the key",
          byovd_c.index("nt.nt_unload_driver(&us)") < byovd_c.index("RegDeleteTreeW(HKEY_LOCAL_MACHINE, (std::wstring(kServicesKey)"))

    print("\nreal phases (Core/real_phases.cpp)")
    check("SystemReg is removed from the user's HKU hive",
          'sid + L"\\\\SYSTEM\\\\CurrentControlSet\\\\Control"' in phases_c
          and "RegOpenKeyExW(HKEY_USERS" in phases_c and "ntDeleteValue(key, &valueName);" in phases_c)
    check("EDID originals are recorded before the value is overwritten",
          "originals->emplace_back(utf8, existing);" in phases_c
          and phases_c.index("originals->emplace_back(utf8, existing);") <
          phases_c.index('reg::writeBinary(HKEY_LOCAL_MACHINE, path, L"EDID", fresh);'))
    check("randomized EDID keeps the original value length",
          "randomizeEdid(existing.size(), &fresh);" in phases_c
          and "existing.size() >= 16" in phases_c)
    check("restoreMonitorEdid reports write failures",
          'if (!reg::writeBinary(HKEY_LOCAL_MACHINE, widen(entry.first), L"EDID", entry.second)) ok = false;' in phases_c)
    check("NTUSER.DAT owner is set to the current user, DACL to user + SYSTEM only",
          "SetNamedSecurityInfoW(&hivePath[0], SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION" in phases_c
          and "SetNamedSecurityInfoW(&hivePath[0], SE_FILE_OBJECT, DACL_SECURITY_INFORMATION" in phases_c
          and "WinLocalSystemSid" in phases_c and "SetEntriesInAclW(2" in phases_c)
    check("WMI overwrite releases every COM object and uninitializes",
          phases_c.count("->Release();") >= 4 and "if (didInit) CoUninitialize();" in phases_c)
    check("winmgmt is stopped and started again after the registry/WMI changes",
          'L"net.exe stop winmgmt /y"' in phases_c and 'L"net.exe start winmgmt"' in phases_c)

    print("\nspoof logic invariants")
    check("SMBIOS strings are rewritten with the original length", "for (i = 0; i < old_len; i++)" in logic_c)
    check("SMBIOS validation requires type 0 first", "does not start with type 0" in logic_c)
    check("SMBIOS validation requires type 1 and type 2", "no system information (type 1)" in logic_c and "no baseboard information (type 2)" in logic_c)
    check("SMBIOS validation rejects implausible sizes", "table implausibly large" in logic_c)
    check("storage string write capped to the original slot", "n = vlen < old_len ? vlen : old_len" in logic_c)
    check("ATA strings are word-swapped and space padded", "wraith_ata_write_string" in logic_h and "' '" in logic_c)
    check("payload ABI stays free of pointer-sized fields",
          "unsigned long long" in payload_h and "void *" not in payload_h and "PVOID" not in payload_h)
    check("hook engine only swaps IRP_MJ_DEVICE_CONTROL",
          all_src.count("IRP_MJ_DEVICE_CONTROL") >= 3 and "IRP_MJ_SYSTEM_CONTROL" not in all_src)
    check("hook descriptors come from the shared ABI", "WRAITH_HOOK_" in abi_h)
    check("host tests cover the buffer patchers", os.path.exists(os.path.join(HERE, "host", "test_logic.c")))
    test_c = read("test_logic.c", os.path.join(HERE, "host"))
    check("host tests fuzz the SMBIOS patcher (>= 1000 iterations)", "iter < 4000" in test_c)
    check("host tests fuzz the storage patcher (>= 1000 iterations)", "iter < 6000" in test_c)
    check("host test runner uses ASan + UBSan", "fsanitize=address,undefined" in read("run_tests.sh", os.path.join(HERE, "host")))

    print("\n%d checks, %d failed" % (checks, len(failures)))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
