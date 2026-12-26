/*
 * Wraith Spoofer for Windows — shared usermode / kernel payload ABI.
 *
 * Plain C, no platform headers: included by the kernel payload, the usermode
 * Core, the GUI and the host-side tests.
 */
#ifndef WRAITH_ABI_H
#define WRAITH_ABI_H

#ifdef __cplusplus
extern "C" {
#endif

#define WRAITH_ABI_VERSION 0x00020000u

/*
 * Spoof targets. The kernel payload reports which targets it actually applied
 * and which it could not resolve on this Windows build (they are skipped, never
 * guessed at).
 */
#define WRAITH_T_UNKNOWN          0x00000000u
#define WRAITH_T_SMBIOS_SYSTEM    0x00000001u /* type 1 manufacturer/product/serial/uuid + type 3 serial */
#define WRAITH_T_SMBIOS_BOARD     0x00000002u /* type 2 board serial                                     */
#define WRAITH_T_SMBIOS_BIOS      0x00000004u /* type 0 BIOS version / release date                      */
#define WRAITH_T_SMBIOS_CPU       0x00000008u /* type 4 processor version / manufacturer / processor id  */
#define WRAITH_T_SMBIOS_RAM       0x00000010u /* type 17 memory serial / manufacturer / part number      */
#define WRAITH_T_DISK_HOOK        0x00000020u /* \Driver\disk dispatch hook (serial / model)             */
#define WRAITH_T_DISK_PHYSICAL    0x00000040u /* storport RAID_UNIT_EXTENSION serial patch (deep mode)   */
#define WRAITH_T_NIC_HOOK         0x00000080u /* NDIS miniport MAC override + nsiproxy ARP flush         */
#define WRAITH_T_SMBIOS_ALL       (WRAITH_T_SMBIOS_SYSTEM | WRAITH_T_SMBIOS_BOARD | WRAITH_T_SMBIOS_BIOS | WRAITH_T_SMBIOS_CPU | WRAITH_T_SMBIOS_RAM)
#define WRAITH_T_KERNEL_SAFE      (WRAITH_T_SMBIOS_ALL | WRAITH_T_DISK_HOOK | WRAITH_T_NIC_HOOK)
#define WRAITH_T_KERNEL_ALL       (WRAITH_T_KERNEL_SAFE | WRAITH_T_DISK_PHYSICAL)

#define WRAITH_HOOK_DISK     0x01u
#define WRAITH_HOOK_NSIPROXY 0x02u
#define WRAITH_HOOK_NIC      0x04u

#define WRAITH_FIELD_LEN 48
#define WRAITH_MODEL_LEN 64

typedef struct {
    char system_manufacturer[WRAITH_FIELD_LEN]; /* SMBIOS type 1/2/3 manufacturer        */
    char system_product[WRAITH_FIELD_LEN];      /* SMBIOS type 1/2 product name          */
    char system_serial[WRAITH_FIELD_LEN];       /* SMBIOS type 1 serial (+ type 3)       */
    char board_serial[WRAITH_FIELD_LEN];        /* SMBIOS type 2 board serial            */
    char bios_version[WRAITH_FIELD_LEN];        /* SMBIOS type 0 BIOS version            */
    char bios_date[16];                         /* SMBIOS type 0 release date MM/DD/YYYY */
    char cpu_manufacturer[WRAITH_FIELD_LEN];    /* SMBIOS type 4 processor manufacturer  */
    char cpu_version[WRAITH_MODEL_LEN];         /* SMBIOS type 4 processor version       */
    char ram_manufacturer[WRAITH_FIELD_LEN];    /* SMBIOS type 17 manufacturer           */
    char ram_serial[WRAITH_FIELD_LEN];          /* SMBIOS type 17 serial                 */
    char ram_part_number[WRAITH_FIELD_LEN];     /* SMBIOS type 17 part number            */
    unsigned char system_uuid[16];              /* SMBIOS type 1 uuid (mixed-endian)     */
    unsigned char cpu_processor_id[8];          /* SMBIOS type 4 processor id            */
    unsigned int flags;                         /* WRAITH_T_SMBIOS_* mask                */
    unsigned int reserved;
} wraith_smbios_cfg;

typedef struct {
    char serial[WRAITH_FIELD_LEN];   /* disk serial number (STORAGE_DEVICE_DESCRIPTOR)   */
    char product[WRAITH_FIELD_LEN];  /* disk product / model name                        */
    char revision[WRAITH_FIELD_LEN]; /* firmware revision                                */
    unsigned int flags;              /* WRAITH_T_DISK_HOOK / WRAITH_T_DISK_PHYSICAL      */
    unsigned int reserved;
} wraith_disk_cfg;

typedef struct {
    unsigned char permanent[6];
    unsigned char current[6];
    unsigned int flags; /* WRAITH_T_NIC_HOOK */
    unsigned int reserved;
} wraith_nic_cfg;

typedef struct {
    unsigned int size;    /* sizeof(wraith_config) */
    unsigned int targets; /* WRAITH_T_* mask of what to apply */
    wraith_smbios_cfg smbios;
    wraith_disk_cfg disk;
    wraith_nic_cfg nic;
} wraith_config;

#ifdef __cplusplus
}
#endif
#endif /* WRAITH_ABI_H */
