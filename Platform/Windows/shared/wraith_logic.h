/*
 * Wraith Spoofer for Windows — portable spoofing logic.
 *
 * Everything in here is plain C with no OS dependencies so the exact same code
 * runs inside the kernel driver, inside the usermode app, and in the host-side
 * unit tests (tests/host) that are run on macOS/Linux with ASan + UBSan.
 *
 * The buffer patchers never write outside the buffer they are handed and never
 * change the layout of a structure: SMBIOS strings are rewritten with the same
 * byte length (padded with spaces), disk descriptors are truncated to the
 * original NUL-terminated string, ATA strings are written into their fixed
 * fields. That is what keeps a bad pattern match from corrupting memory.
 */
#ifndef WRAITH_LOGIC_H
#define WRAITH_LOGIC_H

#include <stddef.h>
#include <stdint.h>
#include "wraith_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Randomness — implemented by each platform (driver / Win32 / tests)  */
/* ------------------------------------------------------------------ */
void wraith_random_bytes(uint8_t *out, size_t len);

/* ------------------------------------------------------------------ */
/* Identity generation                                                 */
/* ------------------------------------------------------------------ */
int  wraith_gen_uuid(char out[37]);                       /* uppercase UUID v4          */
int  wraith_gen_mac(char out[18]);                        /* aa:bb:cc:dd:ee:ff (LAA)    */
int  wraith_gen_serial(char *out, size_t cap);            /* 12 char base34 serial      */
int  wraith_gen_processor_id(char out[17]);               /* 16 hex char CPU id         */
int  wraith_gen_hostname(const char *prefix, char *out, size_t cap);
int  wraith_gen_bios_date(char out[16]);                  /* MM/DD/YYYY                 */
int  wraith_format_mac(const uint8_t mac[6], char out[18]);
int  wraith_parse_mac(const char *text, uint8_t out[6]);
int  wraith_parse_uuid(const char *text, uint8_t out[16]); /* also fills SMBIOS byte order */
void wraith_uuid_to_smbios(const uint8_t guid[16], uint8_t out[16]);
void wraith_uuid_from_smbios(const uint8_t smbios[16], uint8_t out[16]);
void wraith_bytes_to_hex(const uint8_t *in, size_t len, char *out);
int  wraith_hex_to_bytes(const char *hex, uint8_t *out, size_t cap);

/* ------------------------------------------------------------------ */
/* Validation                                                          */
/* ------------------------------------------------------------------ */
int wraith_valid_uuid(const char *v);
int wraith_valid_mac(const char *v);
int wraith_valid_hostname(const char *v);
int wraith_valid_serial(const char *v);   /* 4..32 printable, no spaces */
int wraith_valid_company(const char *v);  /* 1..47 printable            */
int wraith_valid_model(const char *v);    /* 1..63 printable            */
int wraith_valid_bios_date(const char *v);/* MM/DD/YYYY                 */

/* ------------------------------------------------------------------ */
/* SMBIOS                                                              */
/* ------------------------------------------------------------------ */
#define WRAITH_SMBIOS_MAX_LEN (1024u * 64u)

typedef struct {
    uint32_t validated;        /* 1 when wraith_smbios_validate passed         */
    uint32_t structures;       /* structures walked                            */
    uint32_t strings_patched;  /* strings rewritten                            */
    uint32_t bytes_patched;    /* string bytes rewritten                       */
    uint32_t fields_skipped;   /* requested fields not present in the table    */
    uint32_t patched_flags;    /* WRAITH_T_SMBIOS_* targets that were patched  */
    char     reason[64];       /* why validation failed (validated == 0)       */
} wraith_smbios_result;

/* Validate the raw SMBIOS table (physical memory copy or mssmbios registry cache). */
int wraith_smbios_validate(const uint8_t *table, size_t length, char *reason, size_t reason_cap);

/* Count the structures of a table that already passed validation. */
int wraith_smbios_count(const uint8_t *table, size_t length, uint32_t *structures_out);

/* Patch the table in place. Same-length string rewrites only; returns 1 on change. */
int wraith_smbios_apply(uint8_t *table, size_t length, const wraith_smbios_cfg *cfg, wraith_smbios_result *result);

/* Read helpers used by the usermode probe and the verifier. `field_offset` is the
   byte offset of the string-index / value field inside the structure (see
   SMBIOS spec, e.g. type 1 serial = 0x07, type 2 serial = 0x07, type 4 version = 0x10). */
int wraith_smbios_read_string(const uint8_t *table, size_t length, uint8_t type, size_t field_offset,
                              char *out, size_t out_cap);
int wraith_smbios_read_bytes(const uint8_t *table, size_t length, uint8_t type, size_t field_offset,
                             uint8_t *out, size_t n);

/* ------------------------------------------------------------------ */
/* Storage (disk serial / model / firmware)                            */
/* ------------------------------------------------------------------ */
#define WRAITH_STORAGE_DESC 0x01u
#define WRAITH_STORAGE_ATA  0x02u
#define WRAITH_STORAGE_SMART 0x04u

typedef struct {
    uint32_t patched;       /* WRAITH_STORAGE_* bitmask of what was rewritten   */
    char serial[64];
    char product[64];
    char revision[64];
} wraith_disk_result;

/* STORAGE_DEVICE_DESCRIPTOR from IOCTL_STORAGE_QUERY_PROPERTY(StorageDeviceProperty). */
int wraith_storage_patch_descriptor(uint8_t *buffer, size_t length, const wraith_disk_cfg *cfg, wraith_disk_result *result);

/* 512-byte ATA IDENTIFY DEVICE data (IOCTL_ATA_PASS_THROUGH / SMART_RCV_DRIVE_DATA). */
int wraith_storage_patch_identify(uint8_t *identify, size_t length, const wraith_disk_cfg *cfg, wraith_disk_result *result);

/* ATA strings are stored byte-swapped per 16-bit word and space padded. */
void wraith_ata_write_string(uint8_t *field, size_t field_len, const char *value);

/* ------------------------------------------------------------------ */
/* Kernel module list (SystemModuleInformation, x64)                   */
/* ------------------------------------------------------------------ */
#define WRAITH_MODULE_ENTRY_SIZE 0x128u

/* 1 when a module path names `wanted` (case-insensitive basename compare).
   ntoskrnl.exe also matches the ntkrnlmp.exe / ntkrnlpa.exe / ntkrpamp.exe
   kernel image aliases. The path does not need to be NUL terminated. */
int wraith_module_name_matches(const char *path, size_t path_len, const char *wanted);

/* Finds `wanted` in an RTL_PROCESS_MODULES buffer (SystemModuleInformation,
   x64 entry layout). Returns 0 when the module is absent or every matching
   entry carries a zero ImageBase (Windows 11 24H2+ hides kernel addresses
   unless SeDebugPrivilege is enabled); *zero_base is set to 1 in the latter
   case. `size` is the byte length of the buffer; out-of-range counts and
   entries are clamped. */
uint64_t wraith_find_module_base(const uint8_t *buffer, size_t size, const char *wanted, int *zero_base);

/* ------------------------------------------------------------------ */
/* Small helpers                                                       */
/* ------------------------------------------------------------------ */
uint32_t wraith_crc32(const uint8_t *data, size_t len);
size_t   wraith_strnlen(const char *s, size_t max);
void     wraith_trim_copy(char *dst, size_t cap, const char *src);

/* Normalizes a .ROBLOSECURITY cookie: accepts the raw value, ".ROBLOSECURITY=...",
   a "Cookie:" header or a quoted value, and drops attributes after ';'. Returns 1
   and writes a NUL-terminated value to out when valid. */
int wraith_normalize_cookie(const char *raw, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
#endif /* WRAITH_LOGIC_H */
