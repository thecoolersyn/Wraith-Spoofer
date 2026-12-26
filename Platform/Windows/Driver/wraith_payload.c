/*
 * Wraith Spoofer for Windows — manual-map kernel payload entry.
 *
 * DriverEntry is called by the usermode loader twice:
 *   APPLY    (first call, right after the image is mapped into pool memory):
 *            patch SMBIOS / install the disk + NIC hooks using the
 *            configuration the loader wrote into g_WraithPayloadConfig.
 *   RESTORE  (revert, same image still resident): put the original SMBIOS
 *            bytes back, unhook, wait for in-flight hooks to drain; the loader
 *            frees the pool afterwards.
 */
#include "wraith_driver.h"

#include <stdarg.h>

WRAITH_GLOBALS g_Wraith;
UCHAR g_WraithSmbiosSnapshot[WRAITH_SMBIOS_MAX_LEN];

wraith_payload_config g_WraithPayloadConfig = {
    {'W', 'R', 'T', 'H', 'C', 'F', 'G', '1'},
    WRAITH_PAYLOAD_VERSION,
    0, /* action */
    0, /* targets */
    0, /* reserved0 */
    0, /* ntoskrnl_base */
    0, /* kernel_size */
    {0}, /* smbios */
    {0}, /* disk */
    {0}, /* nic */
    0, /* status */
    0, /* applied */
    0, /* unsupported */
    0, /* failed */
    0, /* smbios_structures */
    0, /* smbios_strings */
    0, /* smbios_bytes */
    0, /* smbios_table_length */
    0, /* smbios_physical */
    0, /* hooks_installed */
    0, /* stage */
    0, /* in_flight */
    0, /* pending_completions */
    {0}, /* reserved1 */
    {0}, /* detail */
};

VOID WraithSetLastError(const char *text)
{
    wraith_trim_copy(g_Wraith.LastError, sizeof(g_Wraith.LastError), text ? text : "");
}

static VOID wr_append(char *dst, ULONG cap, ULONG *pos, const char *text)
{
    if (!text) {
        text = "(null)";
    }
    while (*text) {
        if (*pos + 1 >= cap) {
            break;
        }
        dst[(*pos)++] = *text++;
    }
    dst[*pos] = 0;
}

static VOID wr_append_num(char *dst, ULONG cap, ULONG *pos, unsigned long long value, unsigned int base, int upper)
{
    char tmp[24];
    ULONG n = 0;
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    if (base < 2 || base > 16) {
        return;
    }
    if (value == 0) {
        tmp[n++] = '0';
    }
    while (value != 0 && n < sizeof(tmp)) {
        tmp[n++] = digits[value % base];
        value /= base;
    }
    while (n > 0) {
        if (*pos + 1 >= cap) {
            break;
        }
        dst[(*pos)++] = tmp[--n];
    }
    dst[*pos] = 0;
}

/* Tiny formatter for payload diagnostics: %s %u %x %X %q %Q (q/Q = 64-bit hex) %% */
VOID WraithFormat(char *dst, ULONG cap, const char *fmt, ...)
{
    va_list args;
    ULONG pos = 0;
    const char *p;
    if (!dst || cap == 0) {
        return;
    }
    dst[0] = 0;
    va_start(args, fmt);
    for (p = fmt; p && *p; p++) {
        char c = *p;
        if (c != '%') {
            if (pos + 1 < cap) {
                dst[pos++] = c;
            }
            continue;
        }
        c = *++p;
        if (!c) {
            break;
        }
        if (c == 's') {
            wr_append(dst, cap, &pos, va_arg(args, const char *));
        } else if (c == 'u') {
            wr_append_num(dst, cap, &pos, (unsigned long long)va_arg(args, unsigned int), 10, 0);
        } else if (c == 'x') {
            wr_append_num(dst, cap, &pos, (unsigned long long)va_arg(args, unsigned int), 16, 0);
        } else if (c == 'X') {
            wr_append_num(dst, cap, &pos, (unsigned long long)va_arg(args, unsigned int), 16, 1);
        } else if (c == 'q') {
            wr_append_num(dst, cap, &pos, va_arg(args, unsigned long long), 16, 0);
        } else if (c == 'Q') {
            wr_append_num(dst, cap, &pos, va_arg(args, unsigned long long), 16, 1);
        } else if (c == '%') {
            if (pos + 1 < cap) {
                dst[pos++] = '%';
            }
        }
    }
    va_end(args);
    dst[pos] = 0;
}

static void wr_terminate_fields(wraith_payload_config *cfg)
{
    cfg->smbios.system_manufacturer[WRAITH_FIELD_LEN - 1] = 0;
    cfg->smbios.system_product[WRAITH_FIELD_LEN - 1] = 0;
    cfg->smbios.system_serial[WRAITH_FIELD_LEN - 1] = 0;
    cfg->smbios.board_serial[WRAITH_FIELD_LEN - 1] = 0;
    cfg->smbios.bios_version[WRAITH_FIELD_LEN - 1] = 0;
    cfg->smbios.bios_date[15] = 0;
    cfg->smbios.cpu_manufacturer[WRAITH_FIELD_LEN - 1] = 0;
    cfg->smbios.cpu_version[WRAITH_MODEL_LEN - 1] = 0;
    cfg->smbios.ram_manufacturer[WRAITH_FIELD_LEN - 1] = 0;
    cfg->smbios.ram_serial[WRAITH_FIELD_LEN - 1] = 0;
    cfg->smbios.ram_part_number[WRAITH_FIELD_LEN - 1] = 0;
    cfg->disk.serial[WRAITH_FIELD_LEN - 1] = 0;
    cfg->disk.product[WRAITH_FIELD_LEN - 1] = 0;
    cfg->disk.revision[WRAITH_FIELD_LEN - 1] = 0;
}

static void wr_write_results(wraith_payload_config *cfg)
{
    cfg->applied = g_Wraith.Applied;
    cfg->unsupported = g_Wraith.Unsupported;
    cfg->failed = g_Wraith.Failed;
    cfg->hooks_installed = g_Wraith.HooksInstalled;
    cfg->in_flight = (unsigned int)InterlockedCompareExchange(&g_Wraith.in_flight, 0, 0);
    cfg->pending_completions = (unsigned int)InterlockedCompareExchange(&g_Wraith.pending_completions, 0, 0);
    wraith_trim_copy(cfg->detail, sizeof(cfg->detail), g_Wraith.LastError);
}

static NTSTATUS WraithPayloadApply(wraith_payload_config *cfg)
{
    wraith_smbios_result smbios_result;
    NTSTATUS status;
    ULONG requested;
    ULONG applied = 0;
    ULONG unsupported = 0;
    ULONG failed = 0;

    cfg->stage = WRAITH_PAYLOAD_STAGE_ENTERED;
    RtlZeroMemory(&g_Wraith, sizeof(g_Wraith));
    KeInitializeSpinLock(&g_Wraith.Lock);
    g_Wraith.KernelBase = (PVOID)(ULONG_PTR)cfg->ntoskrnl_base;

    wr_terminate_fields(cfg);
    requested = cfg->targets;
    g_Wraith.Config.size = sizeof(wraith_config);
    g_Wraith.Config.targets = requested;
    g_Wraith.Config.smbios = cfg->smbios;
    g_Wraith.Config.disk = cfg->disk;
    g_Wraith.Config.nic = cfg->nic;

    if ((requested & WRAITH_T_SMBIOS_ALL) != 0) {
        RtlZeroMemory(&smbios_result, sizeof(smbios_result));
        status = WraithSmbiosApply(&cfg->smbios, &smbios_result);
        if (NT_SUCCESS(status) || status == STATUS_NOT_SUPPORTED) {
            ULONG patched = smbios_result.patched_flags & WRAITH_T_SMBIOS_ALL;
            applied |= patched & requested;
            unsupported |= (requested & WRAITH_T_SMBIOS_ALL) & ~patched;
            cfg->smbios_structures = smbios_result.structures;
            cfg->smbios_strings = smbios_result.strings_patched;
            cfg->smbios_bytes = smbios_result.bytes_patched;
        } else {
            unsupported |= requested & WRAITH_T_SMBIOS_ALL;
        }
    }
    cfg->stage = WRAITH_PAYLOAD_STAGE_SMBIOS;

    if ((requested & WRAITH_T_DISK_HOOK) != 0) {
        if (NT_SUCCESS(WraithStorageInstall())) {
            applied |= WRAITH_T_DISK_HOOK;
        } else {
            failed |= WRAITH_T_DISK_HOOK;
        }
    }
    if ((requested & WRAITH_T_DISK_PHYSICAL) != 0) {
        ULONG disks = 0;
        if (NT_SUCCESS(WraithDiskPhysicalApply(&cfg->disk, &disks)) && disks > 0) {
            applied |= WRAITH_T_DISK_PHYSICAL;
        } else {
            unsupported |= WRAITH_T_DISK_PHYSICAL;
        }
    }
    if ((requested & WRAITH_T_NIC_HOOK) != 0) {
        if (NT_SUCCESS(WraithNicInstall())) {
            applied |= WRAITH_T_NIC_HOOK;
        } else {
            unsupported |= WRAITH_T_NIC_HOOK;
        }
    }
    cfg->stage = WRAITH_PAYLOAD_STAGE_HOOKS;

    g_Wraith.Applied = applied;
    g_Wraith.Unsupported = unsupported;
    g_Wraith.Failed = failed;
    g_Wraith.active = (applied != 0) ? 1 : 0;
    cfg->smbios_table_length = g_Wraith.SmbiosLength;
    cfg->smbios_physical = (unsigned long long)g_Wraith.SmbiosPhysical.QuadPart;
    cfg->stage = WRAITH_PAYLOAD_STAGE_DONE;
    wr_write_results(cfg);
    return STATUS_SUCCESS;
}

static NTSTATUS WraithPayloadRestore(wraith_payload_config *cfg)
{
    LARGE_INTEGER interval;
    ULONG waited;
    KIRQL irql;

    cfg->stage = WRAITH_PAYLOAD_STAGE_ENTERED;
    InterlockedExchange(&g_Wraith.unloading, 1);
    InterlockedExchange(&g_Wraith.active, 0);

    (void)WraithSmbiosRestore();
    WraithDiskPhysicalRestore();
    WraithStorageUninstall();
    WraithNicUninstall();

    /* Let in-flight hook calls and outstanding completion routines drain
       before the loader releases the pool image. */
    interval.QuadPart = -10000; /* 1 ms */
    for (waited = 0; waited < 3000; waited++) {
        if (InterlockedCompareExchange(&g_Wraith.in_flight, 0, 0) == 0 &&
            InterlockedCompareExchange(&g_Wraith.pending_completions, 0, 0) == 0) {
            break;
        }
        KeDelayExecutionThread(KernelMode, FALSE, &interval);
    }

    KeAcquireSpinLock(&g_Wraith.Lock, &irql);
    g_Wraith.Applied = 0;
    g_Wraith.Unsupported = 0;
    g_Wraith.Failed = 0;
    RtlZeroMemory(&g_Wraith.Config, sizeof(g_Wraith.Config));
    KeReleaseSpinLock(&g_Wraith.Lock, irql);

    cfg->smbios_table_length = g_Wraith.SmbiosLength;
    cfg->smbios_physical = (unsigned long long)g_Wraith.SmbiosPhysical.QuadPart;
    cfg->stage = WRAITH_PAYLOAD_STAGE_RESTORED;
    wr_write_results(cfg);
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(PVOID driverObject, PVOID registryPath)
{
    wraith_payload_config *cfg = &g_WraithPayloadConfig;
    UNREFERENCED_PARAMETER(driverObject);
    UNREFERENCED_PARAMETER(registryPath);

    /* Compare byte by byte: a string literal would land in .rdata and the
       loader's magic search in .data must stay unique. */
    if (cfg->magic[0] != 'W' || cfg->magic[1] != 'R' || cfg->magic[2] != 'T' || cfg->magic[3] != 'H' ||
        cfg->magic[4] != 'C' || cfg->magic[5] != 'F' || cfg->magic[6] != 'G' || cfg->magic[7] != '1') {
        return STATUS_INVALID_PARAMETER;
    }
    if (cfg->version != WRAITH_PAYLOAD_VERSION) {
        return STATUS_REVISION_MISMATCH;
    }
    if (cfg->action == WRAITH_PAYLOAD_ACTION_APPLY) {
        return WraithPayloadApply(cfg);
    }
    if (cfg->action == WRAITH_PAYLOAD_ACTION_RESTORE) {
        return WraithPayloadRestore(cfg);
    }
    return STATUS_INVALID_PARAMETER;
}
