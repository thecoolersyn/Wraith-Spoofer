/*
 * Wraith Spoofer for Windows — manual-map kernel payload internals.
 *
 * The payload is copied into non-paged pool by the usermode iQVW64 loader
 * (the same BYOVD technique as the Real 3.4.4 spoofer, see Core/byovd.cpp)
 * and its DriverEntry is called with NULL arguments. It finds its
 * configuration through the WRAITH_PAYLOAD_MAGIC_TEXT marker in .data, applies
 * the spoof, and stays resident (the pool allocation is kept) so the loader
 * can call the entry again to restore and unhook.
 *
 * The spoofing engine (SMBIOS physical-table patch, \Driver\disk hook, NDIS
 * miniport hook) is adapted from FiYHer/EASY-HWID-SPOOFER (GPL-3.0), see
 * NOTICE.md; the buffer patching lives in shared/wraith_logic.c and is unit
 * tested on the host before it ever runs in ring 0.
 */
#ifndef WRAITH_DRIVER_H
#define WRAITH_DRIVER_H

#include <ntddk.h>
#include <ntimage.h>
#include <ntdddisk.h>
#include <ntddscsi.h>
#include <ntddndis.h>
#include <ata.h>

#include "../shared/wraith_abi.h"
#include "../shared/wraith_logic.h"
#include "../shared/wraith_payload.h"

#define WR_TAG ((ULONG)'WrtS')

/* ------------------------------------------------------------------ */
/* WDK compatibility shims                                             */
/* ------------------------------------------------------------------ */

NTSTATUS ZwQuerySystemInformation(ULONG systemInformationClass, PVOID systemInformation,
                                  ULONG systemInformationLength, PULONG returnLength);
NTSTATUS ObReferenceObjectByName(PUNICODE_STRING objectName, ULONG attributes, PACCESS_STATE accessState,
                                 ACCESS_MASK desiredAccess, POBJECT_TYPE objectType, KPROCESSOR_MODE accessMode,
                                 PVOID parseContext, PVOID *object);
extern POBJECT_TYPE *IoDriverObjectType;

#ifndef MM_COPY_MEMORY_VIRTUAL
#define MM_COPY_MEMORY_VIRTUAL 0x00000001
typedef union _WRAITH_MM_COPY_ADDRESS {
    PVOID VirtualAddress;
    PHYSICAL_ADDRESS PhysicalAddress;
} WRAITH_MM_COPY_ADDRESS;
NTSTATUS MmCopyMemory(PVOID targetAddress, WRAITH_MM_COPY_ADDRESS sourceAddress, SIZE_T numberOfBytes,
                      ULONG flags, PSIZE_T numberOfBytesTransferred);
#else
typedef MM_COPY_ADDRESS WRAITH_MM_COPY_ADDRESS;
#endif

#ifndef KeMemoryBarrier
#if defined(_MSC_VER)
#define KeMemoryBarrier() _ReadWriteBarrier()
#else
#define KeMemoryBarrier() __asm__ __volatile__("" ::: "memory")
#endif
#endif

#ifndef OID_802_3_PERMANENT_ADDRESS
#define OID_802_3_PERMANENT_ADDRESS 0x01010101
#endif
#ifndef OID_802_3_CURRENT_ADDRESS
#define OID_802_3_CURRENT_ADDRESS 0x01010102
#endif
#ifndef OID_802_5_PERMANENT_ADDRESS
#define OID_802_5_PERMANENT_ADDRESS 0x02010101
#endif
#ifndef OID_802_5_CURRENT_ADDRESS
#define OID_802_5_CURRENT_ADDRESS 0x02010102
#endif

/* NDIS 6 IF block physical address (see ndis.h / ifdef.h). */
typedef struct _WRAITH_IF_PHYSICAL_ADDRESS {
    USHORT Length;
    UCHAR Address[32];
} WRAITH_IF_PHYSICAL_ADDRESS;

/* ------------------------------------------------------------------ */
/* Dispatch hook engine                                                */
/* ------------------------------------------------------------------ */

typedef struct _WRAITH_HOOK {
    PDRIVER_OBJECT DriverObject;       /* referenced while installed        */
    PDRIVER_DISPATCH Original;         /* the driver's own dispatch routine */
    PDRIVER_DISPATCH Replacement;
    UCHAR MajorFunction;
    BOOLEAN Installed;
} WRAITH_HOOK;

typedef struct _WRAITH_GLOBALS {
    KSPIN_LOCK Lock;

    volatile LONG in_flight;           /* threads inside a hook / completion  */
    volatile LONG pending_completions; /* completion contexts still queued    */
    volatile LONG unloading;           /* hooks switch to pass-through        */

    volatile LONG active;              /* spoof applied                       */
    wraith_config Config;              /* last applied configuration          */
    ULONG Applied;
    ULONG Unsupported;
    ULONG Failed;

    PVOID KernelBase;                  /* ntoskrnl base, filled from the config */

    /* SMBIOS (physical table) */
    BOOLEAN SmbiosApplied;
    BOOLEAN SmbiosHaveOriginal;
    BOOLEAN SmbiosSnapshotFull;        /* in-image snapshot holds the whole table */
    ULONG SmbiosLength;
    PHYSICAL_ADDRESS SmbiosPhysical;
    ULONG SmbiosStructures;

    /* hooks */
    WRAITH_HOOK DiskHook;
    WRAITH_HOOK NsiproxyHook;
    ULONG HooksInstalled;
    WRAITH_HOOK NicHooks[16];
    ULONG NicHookCount;

    /* deep-mode disk serials (storport RAID_UNIT_EXTENSION) */
    BOOLEAN DiskPhysicalApplied;
    UCHAR DiskPhysicalOriginal[8][64];
    ULONG DiskPhysicalOriginalLength[8];
    ULONG DiskPhysicalCount;

    /* counters */
    volatile LONG HitStorageDesc;
    volatile LONG HitAtaIdentify;
    volatile LONG HitSmartData;
    volatile LONG HitNicMac;
    volatile LONG HitArp;

    char LastError[96];
} WRAITH_GLOBALS;

extern WRAITH_GLOBALS g_Wraith;

/* In-image snapshot of the SMBIOS table taken before the first patch. Lives in
   the payload's .data, which is resident while the pool allocation is kept, so
   RESTORE can put the original bytes back without help from user mode. */
extern UCHAR g_WraithSmbiosSnapshot[WRAITH_SMBIOS_MAX_LEN];

/* wraith_payload.c */
VOID WraithSetLastError(const char *text);
VOID WraithFormat(char *dst, ULONG cap, const char *fmt, ...);

/* wraith_hook.c */
PVOID WraithGetModuleBase(const char *moduleName, PULONG sizeOut);
PVOID WraithFindPattern(PVOID base, ULONG size, const UCHAR *pattern, const char *mask);
PVOID WraithFindPatternImage(PVOID imageBase, const UCHAR *pattern, const char *mask);
BOOLEAN WraithReadVirtual(PVOID address, PVOID out, ULONG length);
NTSTATUS WraithHookDispatch(WRAITH_HOOK *hook, PCWSTR driverName, UCHAR major, PDRIVER_DISPATCH replacement);
NTSTATUS WraithHookDispatchObject(WRAITH_HOOK *hook, PDRIVER_OBJECT driver, UCHAR major, PDRIVER_DISPATCH replacement);
VOID WraithUnhookDispatch(WRAITH_HOOK *hook);
BOOLEAN WraithShouldInvokeOld(UCHAR oldControl, NTSTATUS status);
NTSTATUS WraithInvokeOld(PIO_COMPLETION_ROUTINE routine, PVOID context, PDEVICE_OBJECT device, PIRP irp,
                         UCHAR oldControl);

/* wraith_smbios.c */
NTSTATUS WraithSmbiosApply(const wraith_smbios_cfg *cfg, wraith_smbios_result *result);
BOOLEAN WraithSmbiosRestore(VOID);
VOID WraithSmbiosCleanup(VOID);

/* wraith_storage.c */
NTSTATUS WraithStorageInstall(VOID);
VOID WraithStorageUninstall(VOID);
NTSTATUS WraithDiskPhysicalApply(const wraith_disk_cfg *cfg, ULONG *disksPatched);
VOID WraithDiskPhysicalRestore(VOID);
NTSTATUS WraithDiskDispatch(PDEVICE_OBJECT device, PIRP irp);

/* wraith_nic.c */
NTSTATUS WraithNicDispatch(PDEVICE_OBJECT device, PIRP irp);
NTSTATUS WraithNicInstall(VOID);
VOID WraithNicUninstall(VOID);

/* Structured exception handling is only available to the MSVC/WDK build; the
   mingw compile check compiles the guarded call as a plain call. */
#ifdef _MSC_VER
#define WR_TRY __try
#define WR_EXCEPT __except (EXCEPTION_EXECUTE_HANDLER)
#else
#define WR_TRY if (1)
#define WR_EXCEPT if (0)
#endif

#endif /* WRAITH_DRIVER_H */
