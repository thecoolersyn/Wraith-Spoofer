/*
 * Wraith Spoofer for Windows — storage interception.
 *
 * Hooks \Driver\disk's IRP_MJ_DEVICE_CONTROL dispatch (approach from
 * EASY-HWID-SPOOFER: hook the disk class driver instead of patching
 * storport's internal structures) and rewrites the answers on the way back:
 *
 *   IOCTL_STORAGE_QUERY_PROPERTY(StorageDeviceProperty) -> serial / product / revision
 *   IOCTL_ATA_PASS_THROUGH                             -> ATA IDENTIFY device data
 *   SMART_RCV_DRIVE_DATA                               -> ATA IDENTIFY device data
 *
 * Every rewrite goes through wraith_storage_patch_*() from shared/wraith_logic.c
 * which is fuzz tested on the host: a short buffer, a huge Size field or a
 * hostile offset can only result in "not patched", never in an overwrite.
 *
 * The optional "deep" mode additionally rewrites the serial stored in
 * storport's RAID_UNIT_EXTENSION and asks storport to refresh the device's
 * registry properties. That touches undocumented, build-specific offsets, so
 * it is opt-in (WRAITH_T_DISK_PHYSICAL), never used by default, and only
 * writes after the old string validated as printable ASCII with a sane length.
 */
#include "wraith_driver.h"

#define WR_KIND_DESC  1
#define WR_KIND_ATA   2
#define WR_KIND_SMART 3

typedef struct _WR_DISK_CTX {
    UCHAR kind;
    ULONG bufferLength;
    PVOID systemBuffer;
    PIO_COMPLETION_ROUTINE oldRoutine;
    PVOID oldContext;
    UCHAR oldControl;
} WR_DISK_CTX;

static void WrDiskPatchBuffer(PIRP irp, WR_DISK_CTX *ctx)
{
    wraith_disk_cfg cfg;
    wraith_disk_result result;
    KIRQL irql;
    PVOID buffer = ctx->systemBuffer;

    if (!buffer && irp->MdlAddress) {
        buffer = MmGetSystemAddressForMdlSafe(irp->MdlAddress, NormalPagePriority);
    }
    if (!buffer || ctx->bufferLength == 0) {
        return;
    }
    if (KeGetCurrentIrql() > APC_LEVEL) {
        return; /* the patch helpers touch pageable-free memory only, but keep it simple */
    }

    KeAcquireSpinLock(&g_Wraith.Lock, &irql);
    cfg = g_Wraith.Config.disk;
    KeReleaseSpinLock(&g_Wraith.Lock, irql);

    if (ctx->kind == WR_KIND_DESC) {
        if (wraith_storage_patch_descriptor((uint8_t *)buffer, ctx->bufferLength, &cfg, &result)) {
            InterlockedIncrement(&g_Wraith.HitStorageDesc);
        }
    } else if (ctx->kind == WR_KIND_ATA) {
        PATA_PASS_THROUGH_EX pass = (PATA_PASS_THROUGH_EX)buffer;
        if (ctx->bufferLength >= sizeof(ATA_PASS_THROUGH_EX) && pass->DataTransferLength >= 512) {
            ULONG_PTR offset = (ULONG_PTR)pass->DataBufferOffset;
            if (offset >= sizeof(ATA_PASS_THROUGH_EX) && offset + 512 <= (ULONG_PTR)ctx->bufferLength) {
                if (wraith_storage_patch_identify((uint8_t *)buffer + offset, 512, &cfg, &result)) {
                    InterlockedIncrement(&g_Wraith.HitAtaIdentify);
                }
            }
        }
    } else if (ctx->kind == WR_KIND_SMART) {
        if (ctx->bufferLength >= FIELD_OFFSET(SENDCMDOUTPARAMS, bBuffer) + 512) {
            WR_TRY {
                PUCHAR identify = (PUCHAR)((PSENDCMDOUTPARAMS)buffer)->bBuffer;
                if (wraith_storage_patch_identify(identify, 512, &cfg, &result)) {
                    InterlockedIncrement(&g_Wraith.HitSmartData);
                }
            }
            WR_EXCEPT {
                /* METHOD_NEITHER buffer that is no longer addressable: skip */
            }
        }
    }
}

static NTSTATUS NTAPI WrDiskCompletion(PDEVICE_OBJECT device, PIRP irp, PVOID context)
{
    WR_DISK_CTX *ctx = (WR_DISK_CTX *)context;
    PIO_COMPLETION_ROUTINE oldRoutine = NULL;
    PVOID oldContext = NULL;
    UCHAR oldControl = 0;

    InterlockedIncrement(&g_Wraith.in_flight);
    if (ctx) {
        oldRoutine = ctx->oldRoutine;
        oldContext = ctx->oldContext;
        oldControl = ctx->oldControl;
        if (NT_SUCCESS(irp->IoStatus.Status) && g_Wraith.active && !g_Wraith.unloading) {
            WrDiskPatchBuffer(irp, ctx);
        }
        InterlockedDecrement(&g_Wraith.pending_completions);
        ExFreePoolWithTag(ctx, WR_TAG);
    }
    if (irp->PendingReturned) {
        IoMarkIrpPending(irp);
    }
    {
        NTSTATUS result = WraithInvokeOld(oldRoutine, oldContext, device, irp, oldControl);
        InterlockedDecrement(&g_Wraith.in_flight);
        return result;
    }
}

static void WrDiskInstallCompletion(PIO_STACK_LOCATION io, PIRP irp, UCHAR kind)
{
    WR_DISK_CTX *ctx;
    ULONG inLen = io->Parameters.DeviceIoControl.InputBufferLength;
    ULONG outLen = io->Parameters.DeviceIoControl.OutputBufferLength;

    ctx = (WR_DISK_CTX *)ExAllocatePoolWithTag(NonPagedPool, sizeof(WR_DISK_CTX), WR_TAG);
    if (!ctx) {
        return;
    }
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->kind = kind;
    ctx->bufferLength = inLen > outLen ? inLen : outLen;
    ctx->systemBuffer = irp->AssociatedIrp.SystemBuffer;
    ctx->oldRoutine = io->CompletionRoutine;
    ctx->oldContext = io->Context;
    ctx->oldControl = io->Control;
    io->Control = SL_INVOKE_ON_SUCCESS | SL_INVOKE_ON_ERROR | SL_INVOKE_ON_CANCEL;
    io->Context = ctx;
    io->CompletionRoutine = WrDiskCompletion;
    InterlockedIncrement(&g_Wraith.pending_completions);
}

NTSTATUS WraithDiskDispatch(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION io = IoGetCurrentIrpStackLocation(irp);
    PDRIVER_DISPATCH original = g_Wraith.DiskHook.Original;
    NTSTATUS status;

    if (!original) {
        irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return STATUS_INVALID_DEVICE_REQUEST;
    }

    InterlockedIncrement(&g_Wraith.in_flight);
    if (g_Wraith.active && !g_Wraith.unloading) {
        ULONG code = io->Parameters.DeviceIoControl.IoControlCode;
        UCHAR kind = 0;

        if (code == IOCTL_STORAGE_QUERY_PROPERTY) {
            PSTORAGE_PROPERTY_QUERY query = (PSTORAGE_PROPERTY_QUERY)irp->AssociatedIrp.SystemBuffer;
            if (query &&
                io->Parameters.DeviceIoControl.InputBufferLength >= sizeof(STORAGE_PROPERTY_QUERY) &&
                query->PropertyId == StorageDeviceProperty &&
                query->QueryType == PropertyStandardQuery) {
                kind = WR_KIND_DESC;
            }
        } else if (code == IOCTL_ATA_PASS_THROUGH) {
            kind = WR_KIND_ATA;
        } else if (code == SMART_RCV_DRIVE_DATA) {
            kind = WR_KIND_SMART;
        }
        if (kind) {
            WrDiskInstallCompletion(io, irp, kind);
        }
    }
    status = original(device, irp);
    InterlockedDecrement(&g_Wraith.in_flight);
    return status;
}

NTSTATUS WraithStorageInstall(VOID)
{
    NTSTATUS status;
    if (g_Wraith.DiskHook.Installed) {
        return STATUS_SUCCESS;
    }
    status = WraithHookDispatch(&g_Wraith.DiskHook, L"\\Driver\\disk", IRP_MJ_DEVICE_CONTROL, WraithDiskDispatch);
    if (NT_SUCCESS(status)) {
        g_Wraith.HooksInstalled |= WRAITH_HOOK_DISK;
    } else {
        WraithSetLastError("\\Driver\\disk hook failed");
    }
    return status;
}

VOID WraithStorageUninstall(VOID)
{
    WraithUnhookDispatch(&g_Wraith.DiskHook);
    g_Wraith.HooksInstalled &= ~WRAITH_HOOK_DISK;
}

/* ------------------------------------------------------------------ */
/* Deep mode: storport RAID_UNIT_EXTENSION serial                      */
/* ------------------------------------------------------------------ */

/* Pattern used by EASY-HWID-SPOOFER / mutante for RaidUnitRegisterInterfaces
   in storport.sys: 48 89 5C 24 ?? 55 56 57 48 83 EC 50 */
static const UCHAR kWraithPatternRaidRegister[] = { 0x48, 0x89, 0x5C, 0x24, 0x00, 0x55, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x50 };
static const char *kWraithMaskRaidRegister = "xxxx?xxxxxxx";

/* storport!_RAID_UNIT_EXTENSION.Identity.SerialNumber (Win10/11 x64) */
#define WR_RAID_SERIAL_OFFSET 0x70

typedef INT64 (*WR_RAID_REGISTER)(PVOID extension);
typedef BOOLEAN (*WR_RAID_DISK_CALLBACK)(PDEVICE_OBJECT diskDevice, PVOID context);

typedef struct _WR_RAID_APPLY_CTX {
    const wraith_disk_cfg *cfg;
    WR_RAID_REGISTER reg;
    ULONG index;
    ULONG patched;
} WR_RAID_APPLY_CTX;

static WR_RAID_REGISTER WrRaidResolve(void)
{
    ULONG size = 0;
    PVOID base = WraithGetModuleBase("storport.sys", &size);
    if (!base) {
        return NULL;
    }
    return (WR_RAID_REGISTER)WraithFindPatternImage(base, kWraithPatternRaidRegister, kWraithMaskRaidRegister);
}

static BOOLEAN WrRaidReadString(PDEVICE_OBJECT diskDevice, STRING *out, char *bytes, ULONG bytesCap)
{
    PSTRING field;
    if (!diskDevice || !diskDevice->DeviceExtension || !out) {
        return FALSE;
    }
    field = (PSTRING)((UCHAR *)diskDevice->DeviceExtension + WR_RAID_SERIAL_OFFSET);
    if (!WraithReadVirtual(field, out, sizeof(STRING))) {
        return FALSE;
    }
    if (out->Length < 4 || out->Length > 64 || out->Length > bytesCap || !out->Buffer) {
        return FALSE;
    }
    if ((ULONG_PTR)out->Buffer < (ULONG_PTR)0xFFFF800000000000ull) {
        return FALSE;
    }
    if (!WraithReadVirtual(out->Buffer, bytes, out->Length)) {
        return FALSE;
    }
    {
        ULONG i;
        for (i = 0; i < out->Length; i++) {
            UCHAR c = (UCHAR)bytes[i];
            if (c < 0x20 || c > 0x7E) {
                return FALSE;
            }
        }
    }
    return TRUE;
}

static NTSTATUS WrRaidEnumerate(WR_RAID_DISK_CALLBACK callback, PVOID context, ULONG *disksMatched)
{
    int port;
    ULONG matched = 0;

    for (port = 0; port < 4; port++) {
        WCHAR nameBuffer[32];
        UNICODE_STRING name;
        PFILE_OBJECT fileObject = NULL;
        PDEVICE_OBJECT portDevice = NULL;
        PDEVICE_OBJECT current;
        ULONG guard = 0;

        {
            static const WCHAR kPrefix[] = L"\\Device\\RaidPort";
            ULONG pi = 0;
            ULONG ni = 0;
            while (kPrefix[pi] && ni < 30) {
                nameBuffer[ni++] = kPrefix[pi++];
            }
            nameBuffer[ni++] = (WCHAR)(L'0' + (port % 10));
            nameBuffer[ni] = 0;
        }
        RtlInitUnicodeString(&name, nameBuffer);
        if (!NT_SUCCESS(IoGetDeviceObjectPointer(&name, FILE_READ_DATA, &fileObject, &portDevice)) || !portDevice) {
            continue;
        }
        current = portDevice->DriverObject ? portDevice->DriverObject->DeviceObject : NULL;
        while (current && guard++ < 256) {
            if (current->DeviceType == FILE_DEVICE_DISK && current->DeviceExtension) {
                if (callback(current, context)) {
                    matched++;
                }
            }
            current = current->NextDevice;
        }
        ObDereferenceObject(fileObject);
    }
    if (disksMatched) {
        *disksMatched = matched;
    }
    return matched ? STATUS_SUCCESS : STATUS_NOT_FOUND;
}

static BOOLEAN WrRaidApplyCallback(PDEVICE_OBJECT diskDevice, PVOID context)
{
    WR_RAID_APPLY_CTX *apply = (WR_RAID_APPLY_CTX *)context;
    STRING serial;
    char oldBytes[80];
    char newBytes[80];
    ULONG i, copyLen, valueLen;

    if (!WrRaidReadString(diskDevice, &serial, oldBytes, sizeof(oldBytes))) {
        return FALSE;
    }
    if (apply->index < 8) {
        RtlZeroMemory(g_Wraith.DiskPhysicalOriginal[apply->index], 64);
        RtlCopyMemory(g_Wraith.DiskPhysicalOriginal[apply->index], oldBytes, serial.Length);
        g_Wraith.DiskPhysicalOriginalLength[apply->index] = serial.Length;
    }
    valueLen = (ULONG)wraith_strnlen(apply->cfg->serial, sizeof(apply->cfg->serial));
    copyLen = valueLen < serial.Length ? valueLen : serial.Length;
    for (i = 0; i < serial.Length; i++) {
        UCHAR c = (i < copyLen) ? (UCHAR)apply->cfg->serial[i] : (UCHAR)' ';
        if (c < 0x20 || c > 0x7E) {
            c = (UCHAR)' ';
        }
        newBytes[i] = (char)c;
    }
    if (MmIsAddressValid(serial.Buffer) && MmIsAddressValid(serial.Buffer + serial.Length - 1)) {
        RtlCopyMemory(serial.Buffer, newBytes, serial.Length);
    } else {
        return FALSE;
    }
    if (apply->reg) {
        WR_TRY {
            apply->reg(diskDevice->DeviceExtension);
        }
        WR_EXCEPT {
            /* storport refused the refresh; the serial bytes are already written */
        }
    }
    apply->index++;
    apply->patched++;
    return TRUE;
}

static BOOLEAN WrRaidRestoreCallback(PDEVICE_OBJECT diskDevice, PVOID context)
{
    ULONG *index = (ULONG *)context;
    STRING serial;
    ULONG slot = *index;
    (*index)++;
    if (slot >= 8 || g_Wraith.DiskPhysicalOriginalLength[slot] == 0) {
        return FALSE;
    }
    if (!WraithReadVirtual((PVOID)((UCHAR *)diskDevice->DeviceExtension + WR_RAID_SERIAL_OFFSET), &serial, sizeof(STRING))) {
        return FALSE;
    }
    if (serial.Length != g_Wraith.DiskPhysicalOriginalLength[slot] || !serial.Buffer) {
        return FALSE;
    }
    if (MmIsAddressValid(serial.Buffer) && MmIsAddressValid(serial.Buffer + serial.Length - 1)) {
        RtlCopyMemory(serial.Buffer, g_Wraith.DiskPhysicalOriginal[slot], serial.Length);
        return TRUE;
    }
    return FALSE;
}

NTSTATUS WraithDiskPhysicalApply(const wraith_disk_cfg *cfg, ULONG *disksPatched)
{
    WR_RAID_APPLY_CTX apply;
    NTSTATUS status;
    if (disksPatched) {
        *disksPatched = 0;
    }
    if (!cfg || !cfg->serial[0]) {
        return STATUS_INVALID_PARAMETER;
    }
    RtlZeroMemory(&apply, sizeof(apply));
    apply.cfg = cfg;
    apply.reg = WrRaidResolve();
    if (!apply.reg) {
        WraithSetLastError("storport pattern not found");
        return STATUS_NOT_FOUND;
    }
    status = WrRaidEnumerate(WrRaidApplyCallback, &apply, &apply.patched);
    if (NT_SUCCESS(status) && apply.patched > 0) {
        g_Wraith.DiskPhysicalApplied = TRUE;
        g_Wraith.DiskPhysicalCount = apply.patched;
        if (disksPatched) {
            *disksPatched = apply.patched;
        }
        return STATUS_SUCCESS;
    }
    WraithSetLastError("no disk extension serial rewritten");
    return STATUS_NOT_FOUND;
}

VOID WraithDiskPhysicalRestore(VOID)
{
    ULONG index = 0;
    if (!g_Wraith.DiskPhysicalApplied) {
        return;
    }
    (void)WrRaidEnumerate(WrRaidRestoreCallback, &index, NULL);
    g_Wraith.DiskPhysicalApplied = FALSE;
    g_Wraith.DiskPhysicalCount = 0;
}
