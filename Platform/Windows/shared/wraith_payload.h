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
