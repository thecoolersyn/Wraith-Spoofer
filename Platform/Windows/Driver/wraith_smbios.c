/*
 * Wraith Spoofer for Windows — SMBIOS (physical table) patch, kernel payload.
 *
 * Approach from EASY-HWID-SPOOFER / mutante, running inside the manual-mapped
 * payload: the ntoskrnl base comes from the loader (config), the two SMBIOS
 * globals are located by pattern scan, and the physical table is mapped with
 * MmMapIoSpace.
 *
 * Safety:
 *  - the physical address and length are sanity checked before MmMapIoSpace;
 *  - the table must pass wraith_smbios_validate() (starts with type 0, walks
 *    cleanly, has system + board structures) before a single byte is written;
 *  - the untouched table is copied into the payload's in-image snapshot so
 *    RESTORE puts the original bytes back;
 *  - if a pattern is missing the target is reported unsupported, never guessed.
 */
#include "wraith_driver.h"

/* 48 8B 0D ?? ?? ?? ?? 48 85 C9 74 ?? 8B 15  -> lea rcx, [WmipSMBiosTablePhysicalAddress] */
static const UCHAR kWraithPatternSmbiosPhys[] = { 0x48, 0x8B, 0x0D, 0x00, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC9, 0x74, 0x00, 0x8B, 0x15 };
static const char *kWraithMaskSmbiosPhys = "xxx????xxxx?xx";
/* 8B 1D ?? ?? ?? ?? ... -> mov ebx, [WmipSMBiosTableLength] */
static const UCHAR kWraithPatternSmbiosLen[] = { 0x8B, 0x1D, 0x00, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xD0, 0x44, 0x8B, 0xC3, 0x48, 0x8B, 0xCD, 0xE8, 0x00, 0x00, 0x00, 0x00, 0x8B, 0xD3, 0x48, 0x8B };
static const char *kWraithMaskSmbiosLen = "xx????xxxxxxxxxx????xxxx";

static NTSTATUS WrSmbiosResolve(PHYSICAL_ADDRESS *physOut, ULONG *lengthOut)
{
    PVOID base = g_Wraith.KernelBase;
    UCHAR *hit;
    LONG disp;
    ULONG_PTR target;
    ULONGLONG phys = 0;
    ULONG length = 0;

    if (!base) {
        WraithSetLastError("ntoskrnl base missing");
        return STATUS_NOT_FOUND;
    }

    hit = (UCHAR *)WraithFindPatternImage(base, kWraithPatternSmbiosPhys, kWraithMaskSmbiosPhys);
    if (!hit) {
        WraithSetLastError("WmipSMBiosTablePhysicalAddress pattern not found");
        return STATUS_NOT_FOUND;
    }
    disp = *(LONG *)(hit + 3);
    target = (ULONG_PTR)(hit + 7 + disp);
    if (!WraithReadVirtual((PVOID)target, &phys, sizeof(phys))) {
        WraithSetLastError("SMBIOS physical address unreadable");
        return STATUS_NOT_FOUND;
    }
    if (phys == 0 || phys > 0xFFFFFFFFULL) {
        WraithFormat(g_Wraith.LastError, sizeof(g_Wraith.LastError), "SMBIOS physical address implausible (%q)", phys);
        return STATUS_NOT_FOUND;
    }

    hit = (UCHAR *)WraithFindPatternImage(base, kWraithPatternSmbiosLen, kWraithMaskSmbiosLen);
    if (!hit) {
        WraithSetLastError("WmipSMBiosTableLength pattern not found");
        return STATUS_NOT_FOUND;
    }
    disp = *(LONG *)(hit + 2);
    target = (ULONG_PTR)(hit + 6 + disp);
    if (!WraithReadVirtual((PVOID)target, &length, sizeof(length))) {
        WraithSetLastError("SMBIOS length unreadable");
        return STATUS_NOT_FOUND;
    }
    if (length < 0x30 || length > WRAITH_SMBIOS_MAX_LEN) {
        WraithFormat(g_Wraith.LastError, sizeof(g_Wraith.LastError), "SMBIOS length implausible (%u)", length);
        return STATUS_NOT_FOUND;
    }

    physOut->QuadPart = (LONGLONG)phys;
    *lengthOut = length;
    return STATUS_SUCCESS;
}

NTSTATUS WraithSmbiosApply(const wraith_smbios_cfg *cfg, wraith_smbios_result *result)
{
    PHYSICAL_ADDRESS phys;
    ULONG length = 0;
    PVOID mapped;
    NTSTATUS status;
    wraith_smbios_result local;

    if (result) {
        RtlZeroMemory(result, sizeof(*result));
    }
    if (!cfg) {
        return STATUS_INVALID_PARAMETER;
    }
    status = WrSmbiosResolve(&phys, &length);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    mapped = MmMapIoSpace(phys, length, MmNonCached);
    if (!mapped) {
        WraithSetLastError("MmMapIoSpace failed");
        return STATUS_UNSUCCESSFUL;
    }

    if (g_Wraith.SmbiosHaveOriginal && g_Wraith.SmbiosLength == length) {
        /* Re-apply: start again from the pristine bytes. */
        RtlCopyMemory(mapped, g_WraithSmbiosSnapshot, length);
    } else {
        RtlCopyMemory(g_WraithSmbiosSnapshot, mapped, length);
        g_Wraith.SmbiosLength = length;
        g_Wraith.SmbiosHaveOriginal = TRUE;
        g_Wraith.SmbiosSnapshotFull = TRUE;
    }

    RtlZeroMemory(&local, sizeof(local));
    (void)wraith_smbios_apply((uint8_t *)mapped, length, cfg, &local);
    KeMemoryBarrier();
    MmUnmapIoSpace(mapped, length);

    g_Wraith.SmbiosPhysical = phys;
    g_Wraith.SmbiosStructures = local.structures;
    g_Wraith.SmbiosApplied = (local.patched_flags != 0);
    if (result) {
        *result = local;
    }
    if (local.validated == 0) {
        WraithFormat(g_Wraith.LastError, sizeof(g_Wraith.LastError), "table rejected: %s", local.reason);
        return STATUS_UNSUCCESSFUL;
    }
    return local.patched_flags ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
}

BOOLEAN WraithSmbiosRestore(VOID)
{
    PVOID mapped;
    if (!g_Wraith.SmbiosSnapshotFull || g_Wraith.SmbiosLength == 0) {
        g_Wraith.SmbiosApplied = FALSE;
        return TRUE;
    }
    mapped = MmMapIoSpace(g_Wraith.SmbiosPhysical, g_Wraith.SmbiosLength, MmNonCached);
    if (!mapped) {
        WraithSetLastError("MmMapIoSpace failed during restore");
        return FALSE;
    }
    RtlCopyMemory(mapped, g_WraithSmbiosSnapshot, g_Wraith.SmbiosLength);
    KeMemoryBarrier();
    MmUnmapIoSpace(mapped, g_Wraith.SmbiosLength);
    g_Wraith.SmbiosApplied = FALSE;
    return TRUE;
}

VOID WraithSmbiosCleanup(VOID)
{
    (void)WraithSmbiosRestore();
    g_Wraith.SmbiosHaveOriginal = FALSE;
    g_Wraith.SmbiosSnapshotFull = FALSE;
    g_Wraith.SmbiosLength = 0;
    g_Wraith.SmbiosStructures = 0;
}
