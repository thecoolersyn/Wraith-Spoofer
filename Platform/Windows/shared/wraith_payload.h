/*
 * Wraith Spoofer for Windows — manual-map kernel payload contract.
 *
 * The payload (WraithPayload.sys) is never loaded as a service: the usermode
 * loader maps it into non-paged pool through the iQVW64 vulnerable driver
 * (the same technique as the Real 3.4.4 spoofer) and calls its DriverEntry
 * with NULL arguments. The payload finds its own configuration by the magic
 * below: the loader searches the staged image for "WRTHCFG1" and writes this
 * struct in place before the image is copied into kernel memory. The payload
 * writes its results into the same struct, which the loader reads back with
 * the vulnerable driver's kernel memcpy.
 *
 * Because the pool allocation stays resident while the spoof is live, the
 * payload keeps its globals (hook state, original SMBIOS snapshot) and the
 * loader can call its entry again with WRAITH_PAYLOAD_ACTION_RESTORE.
 */
#ifndef WRAITH_PAYLOAD_H
#define WRAITH_PAYLOAD_H

#include "wraith_abi.h"

#define WRAITH_PAYLOAD_MAGIC_TEXT "WRTHCFG1"
#define WRAITH_PAYLOAD_VERSION 2u

#define WRAITH_PAYLOAD_ACTION_APPLY   1u
#define WRAITH_PAYLOAD_ACTION_RESTORE 2u

#define WRAITH_PAYLOAD_STAGE_NONE        0u
#define WRAITH_PAYLOAD_STAGE_ENTERED     1u
#define WRAITH_PAYLOAD_STAGE_SMBIOS      2u
#define WRAITH_PAYLOAD_STAGE_HOOKS       3u
#define WRAITH_PAYLOAD_STAGE_DONE        4u
#define WRAITH_PAYLOAD_STAGE_RESTORED    10u

typedef struct {
    /* --- found by the loader in the image; do not move the magic --- */
    char magic[8];           /* WRAITH_PAYLOAD_MAGIC_TEXT */
    unsigned int version;    /* WRAITH_PAYLOAD_VERSION */
    unsigned int action;     /* WRAITH_PAYLOAD_ACTION_* */
    unsigned int targets;    /* WRAITH_T_* mask */
    unsigned int reserved0;

    unsigned long long ntoskrnl_base; /* kernel VA of ntoskrnl.exe, filled by the loader */
    unsigned long long kernel_size;   /* sizeof ntoskrnl image, filled by the loader      */

    wraith_smbios_cfg smbios;
    wraith_disk_cfg disk;
    wraith_nic_cfg nic;

    /* --- results, written by the payload --- */
    unsigned int status;              /* NTSTATUS of the last action                 */
    unsigned int applied;             /* WRAITH_T_* targets applied                  */
    unsigned int unsupported;         /* WRAITH_T_* targets not present on this build */
    unsigned int failed;              /* WRAITH_T_* targets that failed              */
    unsigned int smbios_structures;
    unsigned int smbios_strings;
    unsigned int smbios_bytes;
    unsigned int smbios_table_length;
    unsigned long long smbios_physical;
    unsigned int hooks_installed;     /* WRAITH_HOOK_* bitmask                       */
    unsigned int stage;               /* WRAITH_PAYLOAD_STAGE_*                      */
    unsigned int in_flight;
    unsigned int pending_completions;
    unsigned int reserved1[6];
    char detail[96];                  /* short human-readable result                 */
} wraith_payload_config;

#endif /* WRAITH_PAYLOAD_H */
