/*
 * Wraith Spoofer for Windows — kernel helpers: module lookup, pattern
 * scanning and the dispatch hook engine.
 *
 * Hook engine notes (this is where a kernel spoofer usually breaks things):
 *  - every hook remembers the driver object reference it took, and unhooking
 *    only restores the pointer if it still points at our replacement;
 *  - the original pointer is never cleared, so a thread that already resolved
 *    our dispatch routine right before unhook can still forward the IRP;
 *  - the I/O manager may complete IRPs asynchronously, so the driver keeps an
 *    in-flight counter plus a pending-completion counter and DriverUnload
 *    waits for both to drain before returning.
 */
#include "wraith_driver.h"

typedef struct _WRAITH_SYSTEM_MODULE {
    ULONG_PTR Reserved[2];
    PVOID Base;
    ULONG Size;
    ULONG Flags;
    USHORT Index;
    USHORT Unknown;
    USHORT LoadCount;
    USHORT ModuleNameOffset;
    CHAR ImageName[256];
} WRAITH_SYSTEM_MODULE;

typedef struct _WRAITH_SYSTEM_MODULE_INFORMATION {
    ULONG_PTR ModuleCount;
    WRAITH_SYSTEM_MODULE Modules[1];
} WRAITH_SYSTEM_MODULE_INFORMATION;

#define WR_MAX_MODULES 4096

static BOOLEAN wr_char_equal_ci(CHAR a, CHAR b)
{
    if (a >= 'A' && a <= 'Z') {
        a = (CHAR)(a - 'A' + 'a');
    }
    if (b >= 'A' && b <= 'Z') {
        b = (CHAR)(b - 'A' + 'a');
    }
    return a == b;
}

static BOOLEAN wr_contains_ci(const CHAR *haystack, ULONG haystackLen, const char *needle)
{
    ULONG nlen = (ULONG)wraith_strnlen(needle, 128);
    ULONG i, j;
    if (nlen == 0 || haystackLen < nlen) {
        return FALSE;
    }
    for (i = 0; i + nlen <= haystackLen; i++) {
        for (j = 0; j < nlen; j++) {
            if (!wr_char_equal_ci(haystack[i + j], needle[j])) {
                break;
            }
        }
        if (j == nlen) {
            return TRUE;
        }
    }
    return FALSE;
}

PVOID WraithGetModuleBase(const char *moduleName, PULONG sizeOut)
{
    ULONG need = 0;
    NTSTATUS status;
    WRAITH_SYSTEM_MODULE_INFORMATION *info;
    ULONG_PTR count, i;
    PVOID base = NULL;

    if (sizeOut) {
        *sizeOut = 0;
    }
    if (!moduleName) {
        return NULL;
    }

    status = ZwQuerySystemInformation(11 /* SystemModuleInformation */, &need, 0, &need);
    if (need == 0 || need > 16u * 1024u * 1024u) {
        return NULL;
    }
    info = (WRAITH_SYSTEM_MODULE_INFORMATION *)ExAllocatePoolWithTag(NonPagedPool, need, WR_TAG);
    if (!info) {
        return NULL;
    }
    RtlZeroMemory(info, need);
    status = ZwQuerySystemInformation(11, info, need, NULL);
    if (!NT_SUCCESS(status)) {
        ExFreePoolWithTag(info, WR_TAG);
        return NULL;
    }

    count = info->ModuleCount;
    if (count > WR_MAX_MODULES) {
        count = WR_MAX_MODULES;
    }
    for (i = 0; i < count; i++) {
        WRAITH_SYSTEM_MODULE *mod = &info->Modules[i];
        ULONG nameLen = (ULONG)wraith_strnlen(mod->ImageName, sizeof(mod->ImageName));
        if (wr_contains_ci(mod->ImageName, nameLen, moduleName)) {
            base = mod->Base;
            if (sizeOut) {
                *sizeOut = mod->Size;
            }
            break;
        }
    }
    ExFreePoolWithTag(info, WR_TAG);
    return base;
}

static BOOLEAN wr_pattern_check(const UCHAR *data, const UCHAR *pattern, const char *mask)
{
    ULONG i;
    for (i = 0; mask[i]; i++) {
        if (mask[i] == '?') {
            continue;
        }
        if (data[i] != pattern[i]) {
            return FALSE;
        }
    }
    return TRUE;
}

PVOID WraithFindPattern(PVOID base, ULONG size, const UCHAR *pattern, const char *mask)
{
    ULONG maskLen = (ULONG)wraith_strnlen(mask, 256);
    ULONG i;
    if (!base || !pattern || !mask || maskLen == 0 || size <= maskLen) {
        return NULL;
    }
    for (i = 0; i + maskLen <= size; i++) {
        if (wr_pattern_check((const UCHAR *)base + i, pattern, mask)) {
            return (PVOID)((const UCHAR *)base + i);
        }
    }
    return NULL;
}

PVOID WraithFindPatternImage(PVOID imageBase, const UCHAR *pattern, const char *mask)
{
    IMAGE_DOS_HEADER *dos;
    IMAGE_NT_HEADERS64 *nt;
    IMAGE_SECTION_HEADER *sections;
    USHORT i;

    if (!imageBase || !pattern || !mask) {
        return NULL;
    }
    dos = (IMAGE_DOS_HEADER *)imageBase;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return NULL;
    }
    if (dos->e_lfanew <= 0 || dos->e_lfanew > 0x1000) {
        return NULL;
    }
    nt = (IMAGE_NT_HEADERS64 *)((UCHAR *)imageBase + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return NULL;
    }
    sections = IMAGE_FIRST_SECTION(nt);
    if (nt->FileHeader.NumberOfSections > 96) {
        return NULL;
    }
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        IMAGE_SECTION_HEADER *sec = &sections[i];
        BOOLEAN executable = (sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
        PVOID hit;
        if (!executable || sec->Misc.VirtualSize == 0) {
            continue;
        }
        hit = WraithFindPattern((UCHAR *)imageBase + sec->VirtualAddress, sec->Misc.VirtualSize, pattern, mask);
        if (hit) {
            return hit;
        }
    }
    return NULL;
}

/*
 * Safe read of kernel memory: MmCopyMemory reports failure instead of
 * bugchecking when the source is not mapped. x64 kernel addresses have the
 * top bits set; user addresses are rejected on purpose.
 */
BOOLEAN WraithReadVirtual(PVOID address, PVOID out, ULONG length)
{
    WRAITH_MM_COPY_ADDRESS source;
    SIZE_T got = 0;
    NTSTATUS status;

    if (!address || !out || length == 0 || length > 0x10000) {
        return FALSE;
    }
    if ((ULONG_PTR)address < (ULONG_PTR)0xFFFF800000000000ull) {
        return FALSE;
    }
    source.VirtualAddress = address;
    status = MmCopyMemory(out, source, length, MM_COPY_MEMORY_VIRTUAL, &got);
    return NT_SUCCESS(status) && got == length;
}

NTSTATUS WraithHookDispatch(WRAITH_HOOK *hook, PCWSTR driverName, UCHAR major, PDRIVER_DISPATCH replacement)
{
    UNICODE_STRING name;
    PDRIVER_OBJECT driver = NULL;
    NTSTATUS status;

    if (!hook || !driverName || !replacement || major >= IRP_MJ_MAXIMUM_FUNCTION) {
        return STATUS_INVALID_PARAMETER;
    }
    if (hook->Installed) {
        return STATUS_SUCCESS;
    }
    RtlInitUnicodeString(&name, driverName);
    status = ObReferenceObjectByName(&name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, 0,
                                     *IoDriverObjectType, KernelMode, NULL, (PVOID *)&driver);
    if (!NT_SUCCESS(status) || !driver) {
        return NT_SUCCESS(status) ? STATUS_NOT_FOUND : status;
    }
    status = WraithHookDispatchObject(hook, driver, major, replacement);
    ObDereferenceObject(driver);
    return status;
}

NTSTATUS WraithHookDispatchObject(WRAITH_HOOK *hook, PDRIVER_OBJECT driver, UCHAR major, PDRIVER_DISPATCH replacement)
{
    if (!hook || !driver || !replacement || major >= IRP_MJ_MAXIMUM_FUNCTION) {
        return STATUS_INVALID_PARAMETER;
    }
    if (hook->Installed) {
        return STATUS_SUCCESS;
    }
    if (driver->MajorFunction[major] == replacement) {
        return STATUS_SUCCESS;
    }
    ObReferenceObject(driver); /* reference kept until unhook */
    hook->DriverObject = driver;
    hook->Original = driver->MajorFunction[major];
    hook->Replacement = replacement;
    hook->MajorFunction = major;
    InterlockedExchangePointer((PVOID volatile *)&driver->MajorFunction[major], (PVOID)replacement);
    hook->Installed = TRUE;
    return STATUS_SUCCESS;
}

VOID WraithUnhookDispatch(WRAITH_HOOK *hook)
{
    if (!hook || !hook->Installed) {
        return;
    }
    if (hook->DriverObject) {
        if (hook->DriverObject->MajorFunction[hook->MajorFunction] == hook->Replacement) {
            InterlockedExchangePointer((PVOID volatile *)&hook->DriverObject->MajorFunction[hook->MajorFunction],
                                       (PVOID)hook->Original);
        }
        ObDereferenceObject(hook->DriverObject);
        hook->DriverObject = NULL;
    }
    /* hook->Original is kept: a late thread may still forward through it. */
    hook->Installed = FALSE;
}


BOOLEAN WraithShouldInvokeOld(UCHAR oldControl, NTSTATUS status)
{
    if (NT_SUCCESS(status)) {
        return (oldControl & SL_INVOKE_ON_SUCCESS) != 0;
    }
    if (status == STATUS_CANCELLED) {
        return (oldControl & SL_INVOKE_ON_CANCEL) != 0;
    }
    return (oldControl & SL_INVOKE_ON_ERROR) != 0;
}

NTSTATUS WraithInvokeOld(PIO_COMPLETION_ROUTINE routine, PVOID context, PDEVICE_OBJECT device, PIRP irp,
                         UCHAR oldControl)
{
    if (!routine) {
        return STATUS_SUCCESS;
    }
    if (!WraithShouldInvokeOld(oldControl, irp->IoStatus.Status)) {
        return STATUS_SUCCESS;
    }
    return routine(device, irp, context);
}
