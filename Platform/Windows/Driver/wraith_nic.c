/*
 * Wraith Spoofer for Windows — network adapter MAC spoofing (kernel side).
 *
 * Approach from EASY-HWID-SPOOFER: walk ndis.sys' global filter block list,
 * find the filter instance name of each miniport ("\Device\{GUID}"), resolve
 * the miniport driver object and hook its IRP_MJ_DEVICE_CONTROL dispatch so
 * IOCTL_NDIS_QUERY_GLOBAL_STATS for the permanent/current MAC address answers
 * with the spoofed address. The nsiproxy driver is hooked as well so the ARP
 * cache (which still holds the real MACs) is emptied when the spoof is live.
 *
 * Every pointer taken out of ndis structures is read with MmCopyMemory
 * (WraithReadVirtual) so a stale or shifted pointer fails the read instead of
 * bugchecking; the walk is capped and only 6-byte MAC fields are written.
 */
#include "wraith_driver.h"

/* 40 8A F0 48 8B 05 ?? ?? ?? ??  -> references ndis!ndisGlobalFilterList */
static const UCHAR kWraithPatternFilterList[] = { 0x40, 0x8A, 0xF0, 0x48, 0x8B, 0x05 };
static const char *kWraithMaskFilterList = "xxxxxx";
/* 48 85 ?? 0F 84 ?? ?? ?? ?? ?? 8B ?? ?? ?? ?? ?? 33  -> offset of IfBlock in filter block */
static const UCHAR kWraithPatternIfBlock[] = { 0x48, 0x85, 0x00, 0x0F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00, 0x8B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x33 };
static const char *kWraithMaskIfBlock = "xx?xx?????x???xxx";

#define WR_FILTER_NEXT_OFFSET        0x8
#define WR_FILTER_INSTANCE_NAME_OFF  0x28
#define WR_KSTRING_BUFFER_OFF        0x10
#define WR_MAX_FILTERS               64

#define WR_IOCTL_NSI_PROXY_ARP 0x0012001B
#define WR_IOCTL_ARP_TABLE     0x0001200F

typedef struct _WR_NIC_CTX {
    BOOLEAN current;
    ULONG bufferLength;
    PIO_COMPLETION_ROUTINE oldRoutine;
    PVOID oldContext;
    UCHAR oldControl;
} WR_NIC_CTX;

typedef struct _WR_NIC_FIND {
    PVOID filterList;
    ULONG ifBlockOffset;
    ULONG found;
    PDEVICE_OBJECT firstDevice;
} WR_NIC_FIND;

static NTSTATUS WrNicResolveFilters(WR_NIC_FIND *out, char *detail, ULONG detailCap)
{
    ULONG size = 0;
    PVOID base;
    UCHAR *hit;
    LONG disp;
    PVOID listHead = NULL;
    PVOID ifBlockHit;

    RtlZeroMemory(out, sizeof(*out));
    base = WraithGetModuleBase("ndis.sys", &size);
    if (!base) {
        WraithFormat(detail, detailCap, "ndis.sys base not found");
        return STATUS_NOT_FOUND;
    }
    hit = (UCHAR *)WraithFindPatternImage(base, kWraithPatternFilterList, kWraithMaskFilterList);
    if (!hit) {
        WraithFormat(detail, detailCap, "ndis filter list pattern not found");
        return STATUS_NOT_FOUND;
    }
    disp = *(LONG *)(hit + 6);
    if (!WraithReadVirtual((PVOID)(hit + 10 + disp), &listHead, sizeof(listHead)) || !listHead) {
        WraithFormat(detail, detailCap, "ndis filter list head unreadable");
        return STATUS_NOT_FOUND;
    }
    ifBlockHit = WraithFindPatternImage(base, kWraithPatternIfBlock, kWraithMaskIfBlock);
    if (!ifBlockHit) {
        WraithFormat(detail, detailCap, "ndis IfBlock offset pattern not found");
        return STATUS_NOT_FOUND;
    }
    out->ifBlockOffset = *(ULONG *)((UCHAR *)ifBlockHit + 12);
    if (out->ifBlockOffset < 0x100 || out->ifBlockOffset > 0x4000) {
        WraithFormat(detail, detailCap, "ndis IfBlock offset implausible (%u)", out->ifBlockOffset);
        return STATUS_NOT_FOUND;
    }
    out->filterList = listHead;
    return STATUS_SUCCESS;
}

/*
 * Walk the filter list, collect one "\Device\{GUID}" name per NIC.
 * When `install` is TRUE the miniport driver objects are hooked as they are found.
 */
static NTSTATUS WrNicWalk(WR_NIC_FIND *find, BOOLEAN install, ULONG *nicCount, char *detail, ULONG detailCap)
{
    PVOID filter = find->filterList;
    ULONG index;
    ULONG found = 0;

    for (index = 0; index < WR_MAX_FILTERS && filter; index++) {
        PVOID nextFilter = NULL;
        PVOID instanceName = NULL;
        PVOID nameBuffer = NULL;
        WCHAR name[160];
        ULONG i;
        BOOLEAN terminated = FALSE;

        if (!WraithReadVirtual((PVOID)((UCHAR *)filter + WR_FILTER_NEXT_OFFSET), &nextFilter, sizeof(nextFilter))) {
            break;
        }
        if (!WraithReadVirtual((PVOID)((UCHAR *)filter + WR_FILTER_INSTANCE_NAME_OFF), &instanceName, sizeof(instanceName)) ||
            !instanceName) {
            filter = nextFilter;
            continue;
        }
        if (!WraithReadVirtual((PVOID)((UCHAR *)instanceName + WR_KSTRING_BUFFER_OFF), &nameBuffer, sizeof(nameBuffer)) ||
            !nameBuffer) {
            filter = nextFilter;
            continue;
        }
        RtlZeroMemory(name, sizeof(name));
        if (WraithReadVirtual(nameBuffer, name, sizeof(name) - 2)) {
            name[158] = 0;
            terminated = TRUE;
        }
        if (terminated) {
            /* Build "\Device\{GUID}" from the "{...}" part of the instance name. */
            for (i = 0; i < 150; i++) {
                if (name[i] == L'{') {
                    WCHAR device[176];
                    UNICODE_STRING deviceName;
                    PFILE_OBJECT fileObject = NULL;
                    PDEVICE_OBJECT deviceObject = NULL;
                    {
                        static const WCHAR kDevicePrefix[] = L"\\Device\\";
                        ULONG di = 0;
                        ULONG pi = 0;
                        ULONG ni;
                        while (kDevicePrefix[pi] && di < 170) {
                            device[di++] = kDevicePrefix[pi++];
                        }
                        for (ni = i; ni < 158 && name[ni] && di < 174; ni++) {
                            device[di++] = name[ni];
                        }
                        device[di] = 0;
                    }
                    RtlInitUnicodeString(&deviceName, device);
                    if (NT_SUCCESS(IoGetDeviceObjectPointer(&deviceName, FILE_READ_DATA, &fileObject, &deviceObject)) &&
                        deviceObject && deviceObject->DriverObject) {
                        found++;
                        if (install) {
                            BOOLEAN already = FALSE;
                            ULONG k;
                            for (k = 0; k < g_Wraith.NicHookCount; k++) {
                                if (g_Wraith.NicHooks[k].DriverObject == deviceObject->DriverObject) {
                                    already = TRUE;
                                    break;
                                }
                            }
                            if (!already &&
                                g_Wraith.NicHookCount < (sizeof(g_Wraith.NicHooks) / sizeof(g_Wraith.NicHooks[0]))) {
                                if (NT_SUCCESS(WraithHookDispatchObject(&g_Wraith.NicHooks[g_Wraith.NicHookCount],
                                                                        deviceObject->DriverObject,
                                                                        IRP_MJ_DEVICE_CONTROL, WraithNicDispatch))) {
                                    g_Wraith.NicHookCount++;
                                    g_Wraith.HooksInstalled |= WRAITH_HOOK_NIC;
                                }
                            }
                        }
                        ObDereferenceObject(fileObject);
                    }
                    break;
                }
            }
        }
        filter = nextFilter;
    }
    if (nicCount) {
        *nicCount = found;
    }
    if (found == 0) {
        WraithFormat(detail, detailCap, "no NDIS miniport filter instances found");
        return STATUS_NOT_FOUND;
    }
    WraithFormat(detail, detailCap, "%u NDIS miniport instance(s)", found);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI WrNicCompletion(PDEVICE_OBJECT device, PIRP irp, PVOID context);

static void WrNicInstallCompletion(PIO_STACK_LOCATION io, PIRP irp, BOOLEAN current)
{
    WR_NIC_CTX *ctx = (WR_NIC_CTX *)ExAllocatePoolWithTag(NonPagedPool, sizeof(WR_NIC_CTX), WR_TAG);
    if (!ctx) {
        return;
    }
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->current = current;
    ctx->bufferLength = io->Parameters.DeviceIoControl.OutputBufferLength;
    ctx->oldRoutine = io->CompletionRoutine;
    ctx->oldContext = io->Context;
    ctx->oldControl = io->Control;
    io->Control = SL_INVOKE_ON_SUCCESS | SL_INVOKE_ON_ERROR | SL_INVOKE_ON_CANCEL;
    io->Context = ctx;
    io->CompletionRoutine = WrNicCompletion;
    InterlockedIncrement(&g_Wraith.pending_completions);
}

static NTSTATUS NTAPI WrNicCompletion(PDEVICE_OBJECT device, PIRP irp, PVOID context)
{
    WR_NIC_CTX *ctx = (WR_NIC_CTX *)context;
    PIO_COMPLETION_ROUTINE oldRoutine = NULL;
    PVOID oldContext = NULL;
    UCHAR oldControl = 0;

    InterlockedIncrement(&g_Wraith.in_flight);
    if (ctx) {
        oldRoutine = ctx->oldRoutine;
        oldContext = ctx->oldContext;
        oldControl = ctx->oldControl;
        if (NT_SUCCESS(irp->IoStatus.Status) && g_Wraith.active && !g_Wraith.unloading && ctx->bufferLength >= 6) {
            PUCHAR output = NULL;
            KIRQL irql;
            UCHAR mac[6];
            if (irp->MdlAddress) {
                output = MmGetSystemAddressForMdlSafe(irp->MdlAddress, NormalPagePriority);
            }
            if (!output) {
                output = (PUCHAR)irp->AssociatedIrp.SystemBuffer;
            }
            if (output) {
                KeAcquireSpinLock(&g_Wraith.Lock, &irql);
                RtlCopyMemory(mac, ctx->current ? g_Wraith.Config.nic.current : g_Wraith.Config.nic.permanent, 6);
                KeReleaseSpinLock(&g_Wraith.Lock, irql);
                RtlCopyMemory(output, mac, 6);
                InterlockedIncrement(&g_Wraith.HitNicMac);
            }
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

NTSTATUS WraithNicDispatch(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION io = IoGetCurrentIrpStackLocation(irp);
    PDRIVER_DISPATCH original = NULL;
    KIRQL irql;
    ULONG i;
    NTSTATUS status;

    KeAcquireSpinLock(&g_Wraith.Lock, &irql);
    for (i = 0; i < g_Wraith.NicHookCount; i++) {
        if (g_Wraith.NicHooks[i].DriverObject == device->DriverObject) {
            original = g_Wraith.NicHooks[i].Original;
            break;
        }
    }
    KeReleaseSpinLock(&g_Wraith.Lock, irql);

    if (!original) {
        irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return STATUS_INVALID_DEVICE_REQUEST;
    }

    InterlockedIncrement(&g_Wraith.in_flight);
    if (g_Wraith.active && !g_Wraith.unloading &&
        io->Parameters.DeviceIoControl.IoControlCode == IOCTL_NDIS_QUERY_GLOBAL_STATS) {
        ULONG *oid = (ULONG *)irp->AssociatedIrp.SystemBuffer;
        if (oid && io->Parameters.DeviceIoControl.InputBufferLength >= sizeof(ULONG)) {
            ULONG value = *oid;
            if (value == OID_802_3_CURRENT_ADDRESS || value == OID_802_3_PERMANENT_ADDRESS ||
                value == OID_802_5_CURRENT_ADDRESS || value == OID_802_5_PERMANENT_ADDRESS) {
                WrNicInstallCompletion(io, irp,
                                       value == OID_802_3_CURRENT_ADDRESS || value == OID_802_5_CURRENT_ADDRESS);
            }
        }
    }
    status = original(device, irp);
    InterlockedDecrement(&g_Wraith.in_flight);
    return status;
}

static NTSTATUS WraithNsiDispatch(PDEVICE_OBJECT device, PIRP irp)
{
    PIO_STACK_LOCATION io = IoGetCurrentIrpStackLocation(irp);
    PDRIVER_DISPATCH original = g_Wraith.NsiproxyHook.Original;
    NTSTATUS status;
    ULONG code;

    if (!original) {
        irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    InterlockedIncrement(&g_Wraith.in_flight);
    code = io->Parameters.DeviceIoControl.IoControlCode;
    status = original(device, irp);
    if (NT_SUCCESS(status) && g_Wraith.active && !g_Wraith.unloading &&
        (code == WR_IOCTL_NSI_PROXY_ARP || code == WR_IOCTL_ARP_TABLE)) {
        ULONG length = io->Parameters.DeviceIoControl.OutputBufferLength;
        if (irp->UserBuffer && length > 0 && length <= 0x8000) {
            WR_TRY {
                RtlZeroMemory(irp->UserBuffer, length);
                InterlockedIncrement(&g_Wraith.HitArp);
            }
            WR_EXCEPT {
                /* buffer no longer addressable: nothing to flush */
            }
        }
    }
    InterlockedDecrement(&g_Wraith.in_flight);
    return status;
}

NTSTATUS WraithNicInstall(VOID)
{
    WR_NIC_FIND find;
    NTSTATUS status;
    ULONG count = 0;
    char detail[96];

    if (!g_Wraith.NsiproxyHook.Installed) {
        if (NT_SUCCESS(WraithHookDispatch(&g_Wraith.NsiproxyHook, L"\\Driver\\nsiproxy", IRP_MJ_DEVICE_CONTROL, WraithNsiDispatch))) {
            g_Wraith.HooksInstalled |= WRAITH_HOOK_NSIPROXY;
        }
    }
    status = WrNicResolveFilters(&find, detail, sizeof(detail));
    if (!NT_SUCCESS(status)) {
        WraithSetLastError(detail);
        return status;
    }
    status = WrNicWalk(&find, TRUE, &count, detail, sizeof(detail));
    if (!NT_SUCCESS(status)) {
        WraithSetLastError(detail);
        return status;
    }
    return STATUS_SUCCESS;
}

VOID WraithNicUninstall(VOID)
{
    KIRQL irql;
    ULONG i;
    ULONG count;

    KeAcquireSpinLock(&g_Wraith.Lock, &irql);
    count = g_Wraith.NicHookCount;
    g_Wraith.NicHookCount = 0;
    KeReleaseSpinLock(&g_Wraith.Lock, irql);

    for (i = 0; i < count && i < (sizeof(g_Wraith.NicHooks) / sizeof(g_Wraith.NicHooks[0])); i++) {
        WraithUnhookDispatch(&g_Wraith.NicHooks[i]);
    }
    WraithUnhookDispatch(&g_Wraith.NsiproxyHook);
    g_Wraith.HooksInstalled &= ~(WRAITH_HOOK_NIC | WRAITH_HOOK_NSIPROXY);
}
