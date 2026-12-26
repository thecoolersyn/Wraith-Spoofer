#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wraith_logic.h"

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        g_checks++;                                                        \
        if (!(cond)) {                                                     \
            g_failures++;                                                  \
            printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, msg);         \
        }                                                                  \
    } while (0)

/* Deterministic randomness for reproducible tests. */
static uint64_t g_rng = 0x9E3779B97F4A7C15ull;
static uint32_t rng_next(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 7;
    g_rng ^= g_rng << 17;
    return (uint32_t)(g_rng >> 16);
}

void wraith_random_bytes(uint8_t *out, size_t len)
{
    size_t i;
    for (i = 0; i < len; i++) {
        out[i] = (uint8_t)(rng_next() & 0xFF);
    }
}

static uint32_t put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
    return 4;
}

/* ------------------------------------------------------------------ */
/* SMBIOS fixture                                                      */
/* ------------------------------------------------------------------ */

/*
 * Builds a small but realistic SMBIOS table:
 *   type 0 BIOS (vendor/version/date)
 *   type 1 System (manufacturer, product, version, serial, uuid)
 *   type 2 Board (manufacturer, product, version, serial)
 *   type 3 Chassis (manufacturer, version, serial)
 *   type 4 Processor (socket, manufacturer, processor id, version)
 *   type 17 Memory Device (locator, bank, manufacturer, serial, part)
 *   type 127 end of table
 * Returns the total byte length written into out (capacity cap).
 */
#define APPEND_STRINGS(lit)            \
    do {                               \
        memcpy(out + pos, lit, sizeof(lit)); \
        pos += sizeof(lit);            \
    } while (0)
#define APPEND_STRUCT(arr)             \
    do {                               \
        memcpy(out + pos, arr, sizeof(arr)); \
        pos += sizeof(arr);            \
    } while (0)

static size_t build_fixture(uint8_t *out, size_t cap)
{
    size_t pos = 0;
    /* type 0 — BIOS information */
    {
        uint8_t s0[0x12] = { 0 };
        s0[0] = 0; s0[1] = sizeof(s0);
        s0[4] = 1; s0[5] = 2; s0[8] = 3; /* vendor, version, release date */
        APPEND_STRUCT(s0);
        APPEND_STRINGS("American Megatrends Inc.\0" "2.F0\0" "03/14/2024\0");
    }
    /* type 1 — system information */
    {
        uint8_t s1[0x1B] = { 0 };
        s1[0] = 1; s1[1] = sizeof(s1);
        s1[4] = 1; s1[5] = 2; s1[6] = 3; s1[7] = 4; s1[0x19] = 5; s1[0x1A] = 6;
        APPEND_STRUCT(s1);
        APPEND_STRINGS("Micro-Star International Co., Ltd.\0" "MS-7E26\0" "1.0\0" "To be filled by O.E.M.\0" "Default string\0" "Default string\0");
    }
    /* type 2 — baseboard information */
    {
        uint8_t s2[0x0F] = { 0 };
        s2[0] = 2; s2[1] = sizeof(s2);
        s2[4] = 1; s2[5] = 2; s2[6] = 3; s2[7] = 4;
        APPEND_STRUCT(s2);
        APPEND_STRINGS("Micro-Star International Co., Ltd.\0" "MAG B650 TOMAHAWK WIFI (MS-7E26)\0" "1.0\0" "1A2B3C4D5E6F\0");
    }
    /* type 3 — chassis information */
    {
        uint8_t s3[0x15] = { 0 };
        s3[0] = 3; s3[1] = sizeof(s3);
        s3[4] = 1; s3[6] = 2; s3[7] = 3;
        APPEND_STRUCT(s3);
        APPEND_STRINGS("Micro-Star International Co., Ltd.\0" "1.0\0" "Default string\0");
    }
    /* type 4 — processor information */
    {
        uint8_t s4[0x30] = { 0 };
        s4[0] = 4; s4[1] = sizeof(s4);
        s4[4] = 1;        /* socket designation        */
        s4[5] = 3;        /* processor type            */
        s4[6] = 0x6B;     /* processor family          */
        s4[7] = 2;        /* processor manufacturer    */
        s4[8] = 0xFF; s4[9] = 0xFB; s4[10] = 0xEB; s4[11] = 0xBF; /* processor id */
        s4[12] = 0x71; s4[13] = 0x06; s4[14] = 0x09; s4[15] = 0x00;
        s4[0x10] = 3;     /* processor version         */
        APPEND_STRUCT(s4);
        APPEND_STRINGS("AM5\0" "Advanced Micro Devices, Inc.\0" "AMD Ryzen 7 7800X3D 8-Core Processor\0");
    }
    /* type 17 — memory device (SMBIOS 2.6+ layout) */
    {
        uint8_t s17[0x28] = { 0 };
        s17[0] = 17; s17[1] = sizeof(s17);
        s17[0x10] = 1; /* device locator   */
        s17[0x11] = 2; /* bank locator     */
        s17[0x17] = 3; /* manufacturer     */
        s17[0x18] = 4; /* serial number    */
        s17[0x19] = 5; /* asset tag        */
        s17[0x1A] = 6; /* part number      */
        APPEND_STRUCT(s17);
        APPEND_STRINGS("DIMM 0\0" "BANK 0\0" "Samsung\0" "12345678\0" "AssetTag\0" "M323R2GA3BB0-CQK\0");
    }
    /* type 127 — end of table */
    {
        uint8_t end[4] = { 127, 4, 0, 0 };
        APPEND_STRUCT(end);
        out[pos++] = 0;
        out[pos++] = 0;
    }
    if (pos > cap) {
        return 0;
    }
    return pos;
}
#undef APPEND_STRINGS
#undef APPEND_STRUCT

static wraith_smbios_cfg fixture_cfg(void)
{
    wraith_smbios_cfg c;
    uint8_t guid[16];
    memset(&c, 0, sizeof(c));
    strcpy(c.system_manufacturer, "ASUSTeK COMPUTER INC.");
    strcpy(c.system_product, "ROG STRIX B650E-F GAMING WIFI");
    strcpy(c.system_serial, "WRAITH0001");
    strcpy(c.board_serial, "B7C1D2E3F4");
    strcpy(c.bios_version, "3042");
    strcpy(c.bios_date, "11/08/2025");
    strcpy(c.cpu_manufacturer, "Advanced Micro Devices, Inc.");
    strcpy(c.cpu_version, "AMD Ryzen 9 9950X 16-Core Processor");
    strcpy(c.ram_manufacturer, "Corsair");
    strcpy(c.ram_serial, "CB0FFEE1234");
    strcpy(c.ram_part_number, "CMK32GX5M2B6000Z30");
    wraith_parse_uuid("9F3C2B7A-5D41-4E86-B0A2-7C1D5E9F4A63", guid);
    wraith_uuid_to_smbios(guid, c.system_uuid);
    memset(c.cpu_processor_id, 0, 8);
    memcpy(c.cpu_processor_id, "\xFF\xFB\xEB\xBF\xEA\x06\x09\x00", 8);
    c.flags = WRAITH_T_SMBIOS_ALL;
    return c;
}

/* Resolve a string index in a (valid) SMBIOS table. */
static const char *fixture_string(const uint8_t *t, size_t pos, uint8_t index)
{
    size_t slen = t[pos + 1];
    const char *p = (const char *)t + pos + slen;
    if (index == 0) {
        return NULL;
    }
    while (--index) {
        p += strlen(p) + 1;
    }
    return p;
}

/* Does `slot` (fixed length) hold `value` truncated + space padded? */
static int matches_padded(const char *slot, const char *value, size_t slot_len)
{
    size_t vlen = strlen(value);
    size_t n = vlen < slot_len ? vlen : slot_len;
    size_t i;
    if (strlen(slot) != slot_len) {
        return 0;
    }
    if (memcmp(slot, value, n) != 0) {
        return 0;
    }
    for (i = n; i < slot_len; i++) {
        if (slot[i] != ' ') {
            return 0;
        }
    }
    return 1;
}

static size_t find_type(const uint8_t *t, size_t len, uint8_t type)
{
    size_t pos = 0;
    while (pos + 4 <= len) {
        size_t slen = t[pos + 1], p;
        if (t[pos] == type) {
            return pos;
        }
        if (t[pos] == 127) {
            break;
        }
        p = pos + slen;
        while (p + 1 < len && !(t[p] == 0 && t[p + 1] == 0)) {
            p++;
        }
        pos = p + 2;
    }
    return (size_t)-1;
}

static void test_generators(void)
{
    int i;
    char uuid[37], mac[18], serial[16], proc[17], host[64], date[16];
    printf("generators\n");
    for (i = 0; i < 500; i++) {
        uint8_t raw[6];
        CHECK(wraith_gen_uuid(uuid), "uuid generated");
        CHECK(wraith_valid_uuid(uuid), "uuid valid");
        CHECK(uuid[14] == '4', "uuid version 4");
        CHECK(uuid[19] == '8' || uuid[19] == '9' || uuid[19] == 'A' || uuid[19] == 'B', "uuid variant");
        CHECK(wraith_gen_mac(mac), "mac generated");
        CHECK(wraith_valid_mac(mac), "mac valid (unicast LAA)");
        CHECK(wraith_parse_mac(mac, raw), "mac parses");
        CHECK((raw[0] & 0x03) == 0x02, "locally administered unicast");
        CHECK(wraith_format_mac(raw, mac), "mac formats");
    }
    CHECK(wraith_gen_serial(serial, sizeof(serial)), "serial generated");
    CHECK(strlen(serial) == 12, "serial is 12 chars");
    CHECK(wraith_valid_serial(serial), "serial valid");
    CHECK(wraith_gen_processor_id(proc), "processor id generated");
    CHECK(strlen(proc) == 16, "processor id is 16 hex chars");
    for (i = 0; i < 16; i++) {
        CHECK((proc[i] >= '0' && proc[i] <= '9') || (proc[i] >= 'A' && proc[i] <= 'F'), "processor id hex");
    }
    CHECK(wraith_gen_hostname("DESKTOP", host, sizeof(host)), "hostname generated");
    CHECK(strncmp(host, "DESKTOP-", 8) == 0, "hostname prefix");
    CHECK(wraith_valid_hostname(host), "hostname valid");
    CHECK(wraith_gen_bios_date(date), "bios date generated");
    CHECK(wraith_valid_bios_date(date), "bios date valid");

    printf("validators\n");
    CHECK(wraith_valid_uuid("9F3C2B7A-5D41-4E86-B0A2-7C1D5E9F4A63"), "uuid valid");
    CHECK(!wraith_valid_uuid("9F3C2B7A5D414E86B0A27C1D5E9F4A63"), "uuid missing dashes");
    CHECK(!wraith_valid_uuid("9F3C2B7A-5D41-4E86-B0A2-7C1D5E9F4A6Z"), "uuid bad char");
    CHECK(wraith_valid_mac("3a:7f:22:19:c4:8b"), "mac valid");
    CHECK(!wraith_valid_mac("00:7f:22:19:c4:8b"), "mac not locally administered");
    CHECK(!wraith_valid_mac("3b:7f:22:19:c4:8b"), "mac multicast");
    CHECK(!wraith_valid_mac("3a:7f:22:19:c4"), "mac too short");
    CHECK(wraith_valid_hostname("DESKTOP-AB12CD"), "hostname valid");
    CHECK(!wraith_valid_hostname("bad host"), "hostname with space");
    CHECK(!wraith_valid_hostname("-leading"), "hostname leading dash");
    CHECK(wraith_valid_serial("WRAITH0001"), "serial valid");
    CHECK(!wraith_valid_serial("ab"), "serial too short");
    CHECK(!wraith_valid_serial("has space"), "serial with space");
    CHECK(wraith_valid_company("ASUSTeK COMPUTER INC."), "company valid");
    CHECK(wraith_valid_model("ROG STRIX B650E-F GAMING WIFI"), "model valid");
    CHECK(!wraith_valid_model(""), "empty model");
    CHECK(wraith_valid_bios_date("03/14/2024"), "bios date valid");
    CHECK(!wraith_valid_bios_date("2024-03-14"), "bios date wrong shape");

    printf("uuid smbios round trip\n");
    {
        uint8_t guid[16], smbios[16], back[16];
        uint8_t expect[16] = { 0x9F, 0x3C, 0x2B, 0x7A, 0x5D, 0x41, 0x4E, 0x86, 0xB0, 0xA2, 0x7C, 0x1D, 0x5E, 0x9F, 0x4A, 0x63 };
        CHECK(wraith_parse_uuid("9F3C2B7A-5D41-4E86-B0A2-7C1D5E9F4A63", guid), "parse uuid");
        CHECK(memcmp(guid, expect, 16) == 0, "uuid bytes");
        wraith_uuid_to_smbios(guid, smbios);
        CHECK(smbios[0] == 0x7A && smbios[1] == 0x2B && smbios[2] == 0x3C && smbios[3] == 0x9F, "smbios little-endian tail");
        CHECK(smbios[4] == 0x41 && smbios[5] == 0x5D && smbios[6] == 0x86 && smbios[7] == 0x4E, "smbios fields 2/3");
        CHECK(smbios[8] == 0xB0 && smbios[15] == 0x63, "smbios node bytes untouched");
        wraith_uuid_from_smbios(smbios, back);
        CHECK(memcmp(back, guid, 16) == 0, "smbios round trip");
    }
}

static void test_smbios(void)
{
    uint8_t table[2048];
    uint8_t orig[2048];
    size_t len, orig_len, pos1, pos1_orig, pos2, pos4, pos17, pos0, p;
    char reason[64];
    wraith_smbios_cfg cfg = fixture_cfg();
    wraith_smbios_result res;

    printf("smbios fixture\n");
    memset(table, 0, sizeof(table));
    len = build_fixture(table, sizeof(table));
    CHECK(len > 100, "fixture built");

    CHECK(wraith_smbios_validate(table, len, reason, sizeof(reason)), "fixture validates");
    {
        uint32_t cnt = 0;
        CHECK(wraith_smbios_count(table, len, &cnt) == 1 && cnt == 7, "structure count");
    }
    CHECK(wraith_smbios_apply(table, len, &cfg, &res) == 1, "apply returns changed");
    CHECK(res.validated == 1, "result validated");
    CHECK(res.structures == 7, "walked 7 structures");
    CHECK((res.patched_flags & WRAITH_T_SMBIOS_SYSTEM) != 0, "system patched");
    CHECK((res.patched_flags & WRAITH_T_SMBIOS_BOARD) != 0, "board patched");
    CHECK((res.patched_flags & WRAITH_T_SMBIOS_BIOS) != 0, "bios patched");
    CHECK((res.patched_flags & WRAITH_T_SMBIOS_CPU) != 0, "cpu patched");
    CHECK((res.patched_flags & WRAITH_T_SMBIOS_RAM) != 0, "ram patched");
    CHECK(wraith_smbios_validate(table, len, reason, sizeof(reason)), "table still validates after patch");

    /* Layout must be byte-identical in size: the walk must land on the same offsets. */
    pos0 = find_type(table, len, 0);
    pos1 = find_type(table, len, 1);
    pos2 = find_type(table, len, 2);
    pos4 = find_type(table, len, 4);
    pos17 = find_type(table, len, 17);
    CHECK(pos0 == 0 && pos1 != (size_t)-1 && pos2 != (size_t)-1 && pos4 != (size_t)-1 && pos17 != (size_t)-1, "structures found at same offsets");

    orig_len = build_fixture(orig, sizeof(orig));
    CHECK(orig_len == len, "pristine fixture same size");
    pos1_orig = find_type(orig, orig_len, 1);

    /* Type 1: same-length serial rewrite -> truncated to the original slot, space padded. */
    {
        const char *serial = fixture_string(table, pos1, table[pos1 + 7]);
        const char *orig_serial = fixture_string(orig, pos1_orig, orig[pos1_orig + 7]);
        const char *orig_mfg = fixture_string(orig, pos1_orig, orig[pos1_orig + 4]);
        const char *orig_product = fixture_string(orig, pos1_orig, orig[pos1_orig + 5]);
        CHECK(serial != NULL, "type1 serial resolvable");
        CHECK(strlen(serial) == strlen(orig_serial), "type1 serial keeps original length");
        CHECK(strncmp(serial, "WRAITH0001", 10) == 0, "type1 serial replaced");
        CHECK(serial[10] == ' ' && serial[strlen(orig_serial) - 1] == ' ', "type1 serial padded with spaces");
        CHECK(strlen(fixture_string(table, pos1, table[pos1 + 4])) == strlen(orig_mfg), "type1 manufacturer same length");
        CHECK(matches_padded(fixture_string(table, pos1, table[pos1 + 4]), "ASUSTeK COMPUTER INC.", strlen(orig_mfg)), "type1 manufacturer replaced");
        CHECK(strlen(fixture_string(table, pos1, table[pos1 + 5])) == strlen(orig_product), "type1 product slot length");
        CHECK(strncmp(fixture_string(table, pos1, table[pos1 + 5]), "ROG STRIX B650E-F GAMING WIFI", strlen(orig_product)) == 0, "type1 product truncated to slot");
    }
    /* Type 1 UUID bytes written in place */
    CHECK(table[pos1 + 8] == 0x7A && table[pos1 + 11] == 0x9F, "type1 uuid written");
    /* Type 2 board serial */
    CHECK(matches_padded(fixture_string(table, pos2, table[pos2 + 7]), "B7C1D2E3F4", 12), "board serial replaced");
    /* Type 4 cpu version and processor id */
    CHECK(strncmp(fixture_string(table, pos4, table[pos4 + 0x10]), "AMD Ryzen 9 9950X 16-Core Processor", 35) == 0, "cpu version replaced");
    CHECK(table[pos4 + 8] == 0xFF && table[pos4 + 9] == 0xFB && table[pos4 + 12] == 0xEA, "processor id written");
    /* Type 17 ram */
    CHECK(strcmp(fixture_string(table, pos17, table[pos17 + 0x17]), "Corsair") == 0, "ram manufacturer replaced");
    CHECK(strcmp(fixture_string(table, pos17, table[pos17 + 0x18]), "CB0FFEE1") == 0, "ram serial truncated to 8-char slot");
    CHECK(strcmp(fixture_string(table, pos17, table[pos17 + 0x1A]), "CMK32GX5M2B6000Z") == 0, "ram part number truncated to 16");
    /* Type 0 bios version / date */
    CHECK(strcmp(fixture_string(table, pos0, table[pos0 + 5]), "3042") == 0, "bios version replaced");
    CHECK(strcmp(fixture_string(table, pos0, table[pos0 + 8]), "11/08/2025") == 0, "bios date replaced");
    /* table terminator intact */
    p = len;
    CHECK(table[p - 2] == 0 && table[p - 1] == 0, "table terminator intact");
    (void)p;

    printf("smbios read helpers\n");
    {
        uint8_t t5[2048];
        size_t l5 = build_fixture(t5, sizeof(t5));
        char serial[64], product[64], bios[64];
        uint8_t uuid[16], procId[8];
        CHECK(wraith_smbios_read_string(t5, l5, 1, 0x07, serial, sizeof(serial)) == 1, "read type1 serial");
        CHECK(strcmp(serial, "To be filled by O.E.M.") == 0, "read type1 serial value");
        CHECK(wraith_smbios_read_string(t5, l5, 1, 0x05, product, sizeof(product)) == 1, "read type1 product");
        CHECK(strcmp(product, "MS-7E26") == 0, "read type1 product value");
        CHECK(wraith_smbios_read_string(t5, l5, 0, 0x05, bios, sizeof(bios)) == 1, "read type0 bios version");
        CHECK(strcmp(bios, "2.F0") == 0, "read bios version value");
        CHECK(wraith_smbios_read_bytes(t5, l5, 1, 0x08, uuid, 16) == 1, "read type1 uuid");
        CHECK(wraith_smbios_read_bytes(t5, l5, 4, 0x08, procId, 8) == 1 && procId[0] == 0xFF, "read processor id");
        CHECK(wraith_smbios_read_string(t5, l5, 4, 0x10, bios, sizeof(bios)) == 1, "read cpu version");
        CHECK(strcmp(bios, "AMD Ryzen 7 7800X3D 8-Core Processor") == 0, "read cpu version value");
        CHECK(wraith_smbios_read_string(t5, l5, 1, 0x07, serial, 6) == 1 && strcmp(serial, "To be") == 0, "read truncates to buffer");
        CHECK(wraith_smbios_read_string(t5, l5, 9, 0x07, serial, sizeof(serial)) == 0, "absent type returns 0");
        CHECK(wraith_smbios_read_string(t5, l5, 1, 0x40, serial, sizeof(serial)) == 0, "offset beyond header returns 0");
        {
            wraith_smbios_cfg c = fixture_cfg();
            wraith_smbios_result r;
            CHECK(wraith_smbios_apply(t5, l5, &c, &r) == 1, "apply for read test");
            CHECK(wraith_smbios_read_string(t5, l5, 1, 0x07, serial, sizeof(serial)) == 1, "read spoofed serial");
            CHECK(strncmp(serial, "WRAITH0001", 10) == 0, "reader sees spoofed serial");
        }
    }

    printf("smbios edge cases\n");
    /* Struct with a field longer than the slot: value is truncated, never overflows. */
    {
        uint8_t t2[2048];
        size_t l2 = build_fixture(t2, sizeof(t2));
        wraith_smbios_cfg c = fixture_cfg();
        memset(c.system_serial, 'X', sizeof(c.system_serial) - 1);
        c.system_serial[sizeof(c.system_serial) - 1] = 0;
        CHECK(wraith_smbios_apply(t2, l2, &c, &res) == 1, "apply with overlong serial");
        CHECK(wraith_smbios_validate(t2, l2, reason, sizeof(reason)), "still valid after truncation");
        CHECK(strlen(fixture_string(t2, find_type(t2, l2, 1), t2[find_type(t2, l2, 1) + 7])) == 22, "serial slot length unchanged");
    }
    /* Disabled flags leave everything alone. */
    {
        uint8_t t3[2048];
        size_t l3 = build_fixture(t3, sizeof(t3));
        wraith_smbios_cfg c = fixture_cfg();
        c.flags = WRAITH_T_SMBIOS_BOARD;
        CHECK(wraith_smbios_apply(t3, l3, &c, &res) == 1, "board-only apply");
        CHECK((res.patched_flags & ~WRAITH_T_SMBIOS_BOARD) == 0, "only board flag set");
        CHECK(strcmp(fixture_string(t3, find_type(t3, l3, 1), t3[find_type(t3, l3, 1) + 7]), "To be filled by O.E.M.") == 0, "type1 serial untouched");
        CHECK(matches_padded(fixture_string(t3, find_type(t3, l3, 2), t3[find_type(t3, l3, 2) + 7]), "B7C1D2E3F4", 12), "board touched");
    }
    /* Empty values and zero strings are skipped, not written. */
    {
        uint8_t t4[2048];
        size_t l4 = build_fixture(t4, sizeof(t4));
        wraith_smbios_cfg c;
        memset(&c, 0, sizeof(c));
        c.flags = WRAITH_T_SMBIOS_ALL;
        CHECK(wraith_smbios_apply(t4, l4, &c, &res) == 0, "empty cfg changes nothing");
        CHECK(res.fields_skipped > 0 && res.strings_patched == 0, "everything skipped");
    }
    /* Invalid tables are rejected. */
    {
        uint8_t bad[2048];
        size_t l;
        CHECK(!wraith_smbios_validate(NULL, 100, reason, sizeof(reason)), "null table rejected");
        CHECK(!wraith_smbios_validate(bad, 10, reason, sizeof(reason)), "short table rejected");
        l = build_fixture(bad, sizeof(bad));
        bad[0] = 1; /* first structure must be type 0 */
        CHECK(!wraith_smbios_validate(bad, l, reason, sizeof(reason)), "non-type-0 first rejected");
        l = build_fixture(bad, sizeof(bad));
        CHECK(!wraith_smbios_validate(bad, l - 60, reason, sizeof(reason)), "truncated table rejected");
        l = build_fixture(bad, sizeof(bad));
        bad[1] = 0; /* structure length 0 */
        CHECK(!wraith_smbios_validate(bad, l, reason, sizeof(reason)), "zero length structure rejected");
    }
    /* Fuzz: random truncations and byte corruptions must never write out of bounds
       (ASan is watching) and a validated table must still validate after apply. */
    printf("smbios fuzz\n");
    {
        int iter;
        uint8_t fz[2048];
        for (iter = 0; iter < 4000; iter++) {
            size_t l = build_fixture(fz, sizeof(fz));
            size_t cut = (size_t)(rng_next() % (unsigned)l);
            wraith_smbios_cfg c = fixture_cfg();
            if (iter & 1) {
                l = cut;
            }
            if (iter % 3 == 0) {
                size_t k, n = rng_next() % 8;
                for (k = 0; k <= n && l > 0; k++) {
                    fz[rng_next() % (unsigned)l] = (uint8_t)rng_next();
                }
            }
            if (wraith_smbios_validate(fz, l, reason, sizeof(reason))) {
                CHECK(wraith_smbios_apply(fz, l, &c, &res) >= 0, "apply returned");
                if (res.validated) {
                    CHECK(wraith_smbios_validate(fz, l, reason, sizeof(reason)), "validated table stays valid");
                }
            } else {
                (void)wraith_smbios_apply(fz, l, &c, &res);
                CHECK(res.validated == 0, "invalid table reported unvalidated");
            }
        }
    }
}

static size_t build_descriptor(uint8_t *out, size_t cap)
{
    /* STORAGE_DEVICE_DESCRIPTOR: 36-byte header (padded to 40) + strings */
    const char *vendor = "NVMe\0";
    const char *product = "Samsung SSD 990 PRO 2TB\0";
    const char *revision = "4B2QJXD7\0";
    const char *serial = "S6Z2NX0T123456\0";
    size_t off_strings = 40;
    size_t total = off_strings + strlen(vendor) + 1 + strlen(product) + 1 + strlen(revision) + 1 + strlen(serial) + 1;
    if (total > cap) {
        return 0;
    }
    memset(out, 0, total);
    put32(out + 0, 2);            /* Version */
    put32(out + 4, (uint32_t)total); /* Size */
    out[8] = 0;                   /* DeviceType */
    out[11] = 1;                  /* CommandQueueing */
    put32(out + 12, (uint32_t)off_strings);
    put32(out + 16, (uint32_t)(off_strings + strlen(vendor) + 1));
    put32(out + 20, (uint32_t)(off_strings + strlen(vendor) + 1 + strlen(product) + 1));
    put32(out + 24, (uint32_t)(off_strings + strlen(vendor) + 1 + strlen(product) + 1 + strlen(revision) + 1));
    put32(out + 28, 17); /* BusType Nvme */
    put32(out + 32, 0);  /* RawPropertiesLength */
    memcpy(out + off_strings, vendor, strlen(vendor) + 1);
    memcpy(out + off_strings + strlen(vendor) + 1, product, strlen(product) + 1);
    memcpy(out + off_strings + strlen(vendor) + 1 + strlen(product) + 1, revision, strlen(revision) + 1);
    memcpy(out + off_strings + strlen(vendor) + 1 + strlen(product) + 1 + strlen(revision) + 1, serial, strlen(serial) + 1);
    return total;
}

static void test_storage(void)
{
    uint8_t buf[512];
    size_t len;
    wraith_disk_cfg cfg;
    wraith_disk_result res;

    printf("storage descriptor\n");
    memset(&cfg, 0, sizeof(cfg));
    strcpy(cfg.serial, "WRAITHSSD12345");
    strcpy(cfg.product, "Wraith NVMe 9000 2TB");
    strcpy(cfg.revision, "9Z9Z9Z9Z");
    len = build_descriptor(buf, sizeof(buf));
    CHECK(len > 40, "descriptor built");
    CHECK(wraith_storage_patch_descriptor(buf, len, &cfg, &res) == 1, "descriptor patched");
    CHECK(res.patched == WRAITH_STORAGE_DESC, "patched flag");
    {
        uint32_t off_v, off_p, off_r, off_s;
        memcpy(&off_v, buf + 12, 4);
        memcpy(&off_p, buf + 16, 4);
        memcpy(&off_r, buf + 20, 4);
        memcpy(&off_s, buf + 24, 4);
        CHECK(off_s + 14 <= len && off_p + 21 <= len && off_r + 8 <= len && off_v + 4 <= len, "offsets inside buffer");
        CHECK(strcmp((const char *)buf + off_s, "WRAITHSSD12345") == 0, "serial replaced (fits original 14-char slot)");
        CHECK(strcmp((const char *)buf + off_p, "Wraith NVMe 9000 2TB") == 0, "product replaced (fits 23-char slot)");
        CHECK(strcmp((const char *)buf + off_r, "9Z9Z9Z9Z") == 0, "revision replaced");
        CHECK(strcmp((const char *)buf + off_v, "NVMe") == 0, "vendor untouched");
        CHECK(strcmp(res.serial, "WRAITHSSD12345") == 0, "result serial");
        CHECK(strcmp(res.product, "Wraith NVMe 9000 2TB") == 0, "result product");
    }
    /* too-short buffer */
    CHECK(wraith_storage_patch_descriptor(buf, 20, &cfg, &res) == 0, "short buffer untouched");
    /* descriptor claiming a larger size than the buffer must be clamped, not trusted */
    {
        uint8_t b2[512];
        size_t l2 = build_descriptor(b2, sizeof(b2));
        uint32_t off_s;
        put32(b2 + 4, 0xFFFFFF00u);
        memcpy(&off_s, b2 + 24, 4);
        CHECK(wraith_storage_patch_descriptor(b2, l2, &cfg, &res) == 1, "huge Size field clamped");
        CHECK(strcmp((const char *)b2 + off_s, "WRAITHSSD12345") == 0, "still patched inside the buffer");
    }
    /* hostile offsets: must not write outside the buffer */
    printf("storage fuzz\n");
    {
        int iter;
        uint8_t fz[1024];
        for (iter = 0; iter < 6000; iter++) {
            size_t l = build_descriptor(fz, sizeof(fz));
            wraith_disk_cfg c = cfg;
            if (iter % 4 == 0) {
                put32(fz + 16 + (rng_next() % 3) * 4, rng_next());
            }
            if (iter % 5 == 0) {
                l = rng_next() % (unsigned)l;
            }
            if (iter % 7 == 0) {
                put32(fz + 4, rng_next());
            }
            if (l >= 36) {
                CHECK(wraith_storage_patch_descriptor(fz, l, &c, &res) >= 0, "no crash");
            }
        }
    }

    printf("ata identify\n");
    {
        uint8_t id[512];
        size_t i;
        memset(id, 0, sizeof(id));
        /* original serial is word-swapped: "S6Z2..." reads as chars swapped per word */
        wraith_ata_write_string(id + 20, 20, "S6Z2NX0T12345678");
        wraith_ata_write_string(id + 54, 40, "Samsung SSD 990 PRO 2TB");
        CHECK(id[21] == 'S' && id[20] == '6', "ata string word swapped");
        CHECK(wraith_storage_patch_identify(id, sizeof(id), &cfg, &res) == 1, "identify patched");
        CHECK(res.patched == WRAITH_STORAGE_ATA, "identify patched flag");
        /* serial now spells WRAITHSSD12345 when unswapped */
        {
            char tmp[21];
            for (i = 0; i < 20; i += 2) {
                tmp[i] = (char)id[20 + i + 1];
                tmp[i + 1] = (char)id[20 + i];
            }
            tmp[20] = 0;
            CHECK(strncmp(tmp, "WRAITHSSD12345", 14) == 0 && tmp[14] == ' ', "identify serial unswapped + space padded");
            CHECK(strcmp(res.serial, "WRAITHSSD12345") == 0, "identify result serial");
        }
        CHECK(id[46 + 1] == '9' && id[46] == 'Z', "firmware written swapped");
        CHECK(wraith_storage_patch_identify(id, 100, &cfg, &res) == 0, "short identify rejected");
        {
            int iter;
            uint8_t fz[512];
            for (iter = 0; iter < 2000; iter++) {
                size_t l = rng_next() % 512;
                memset(fz, 0, sizeof(fz));
                (void)wraith_storage_patch_identify(fz, l, &cfg, &res);
            }
            CHECK(1, "identify fuzz survived");
        }
    }

    printf("misc\n");
    {
        const uint8_t data[9] = { '1','2','3','4','5','6','7','8','9' };
        CHECK(wraith_crc32(data, 9) == 0xCBF43926u, "crc32 known vector");
        {
            uint8_t out[8];
            char hex[17];
            wraith_bytes_to_hex(data, 4, hex);
            CHECK(strcmp(hex, "31323334") == 0, "bytes to hex");
            CHECK(wraith_hex_to_bytes("31323334", out, sizeof(out)) == 4 && out[3] == '4', "hex to bytes");
            CHECK(wraith_hex_to_bytes("31323", out, sizeof(out)) == 0, "odd hex rejected");
            CHECK(wraith_hex_to_bytes("zz", out, sizeof(out)) == 0, "bad hex rejected");
        }
        {
            char t[8];
            wraith_trim_copy(t, sizeof(t), "  hi  ");
            CHECK(strcmp(t, "hi") == 0, "trim");
            wraith_trim_copy(t, sizeof(t), "abcdefghij");
            CHECK(strcmp(t, "abcdefg") == 0, "trim truncates");
        }
    }
}

/* ------------------------------------------------------------------ */
/* Kernel module list (SystemModuleInformation)                        */
/* ------------------------------------------------------------------ */

static void put_module(uint8_t *buf, uint32_t index, uint64_t base, const char *path, uint16_t name_off)
{
    uint8_t *e = buf + 8 + (size_t)index * WRAITH_MODULE_ENTRY_SIZE;
    size_t len = strlen(path);
    int i;
    for (i = 0; i < 8; i++) {
        e[0x10 + i] = (uint8_t)((base >> (8 * i)) & 0xFF);
    }
    e[0x26] = (uint8_t)(name_off & 0xFF);
    e[0x27] = (uint8_t)((name_off >> 8) & 0xFF);
    if (len > 255) {
        len = 255;
    }
    memcpy(e + 0x28, path, len);
    e[0x28 + len] = 0;
}

static void test_module_list(void)
{
    uint8_t buf[8 + 3 * 0x128];
    const char *kernel_path = "\\SystemRoot\\system32\\ntoskrnl.exe";
    uint64_t base;
    int zero;

    printf("module list\n");
    memset(buf, 0, sizeof(buf));
    put32(buf, 3);
    put_module(buf, 0, 0xfffff80100010000ull, "\\SystemRoot\\system32\\hal.dll", 21);
    put_module(buf, 1, 0xfffff80212340000ull, kernel_path, 21);
    put_module(buf, 2, 0xfffff8000000a000ull, "\\SystemRoot\\system32\\drivers\\ndis.sys", 29);

    base = wraith_find_module_base(buf, sizeof(buf), "ntoskrnl.exe", &zero);
    CHECK(base == 0xfffff80212340000ull && zero == 0, "finds ntoskrnl in the module list");
    CHECK(wraith_find_module_base(buf, sizeof(buf), "ndis.sys", &zero) == 0xfffff8000000a000ull,
          "finds a driver by base name");
    CHECK(wraith_find_module_base(buf, sizeof(buf), "hal.dll", &zero) == 0xfffff80100010000ull, "finds hal");
    CHECK(wraith_find_module_base(buf, sizeof(buf), "missing.sys", &zero) == 0 && zero == 0, "absent module");

    CHECK(wraith_module_name_matches(kernel_path, strlen(kernel_path), "ntoskrnl.exe"), "path basename match");
    CHECK(wraith_module_name_matches("\\SystemRoot\\system32\\NTOSKRNL.EXE", 34, "ntoskrnl.exe"),
          "case-insensitive match");
    CHECK(wraith_module_name_matches("\\SystemRoot\\system32\\ntkrnlmp.exe", 34, "ntoskrnl.exe"), "ntkrnlmp alias");
    CHECK(wraith_module_name_matches("\\SystemRoot\\system32\\ntkrpamp.exe", 34, "ntoskrnl.exe"), "ntkrpamp alias");
    CHECK(wraith_module_name_matches("C:/Windows/System32/ntoskrnl.exe", 34, "ntoskrnl.exe"), "forward slash path");
    CHECK(!wraith_module_name_matches("\\SystemRoot\\system32\\ndis.sys", 29, "ntoskrnl.exe"), "non-kernel module");
    CHECK(!wraith_module_name_matches("\\SystemRoot\\system32\\ntoskrnl.exe.old", 38, "ntoskrnl.exe"),
          "suffix is not ntoskrnl");
    CHECK(!wraith_module_name_matches("", 0, "ntoskrnl.exe") && !wraith_module_name_matches(kernel_path, 33, ""),
          "empty inputs");

    put_module(buf, 1, 0xfffff80212340000ull, "\\SystemRoot\\system32\\ntkrnlmp.exe", 21);
    CHECK(wraith_find_module_base(buf, sizeof(buf), "ntoskrnl.exe", &zero) == 0xfffff80212340000ull,
          "alias entry matched");

    put_module(buf, 1, 0, kernel_path, 21);
    CHECK(wraith_find_module_base(buf, sizeof(buf), "ntoskrnl.exe", &zero) == 0 && zero == 1,
          "zero ImageBase flagged");

    put_module(buf, 1, 0xfffff80212340000ull, kernel_path, 21);
    put32(buf, 0xFFFFFFFFu);
    CHECK(wraith_find_module_base(buf, sizeof(buf), "hal.dll", &zero) == 0xfffff80100010000ull,
          "large count clamped");
    CHECK(wraith_find_module_base(buf, 8 + WRAITH_MODULE_ENTRY_SIZE, "ndis.sys", &zero) == 0,
          "truncated buffer stays in bounds");
    CHECK(wraith_find_module_base(buf, 7, "ntoskrnl.exe", &zero) == 0, "short buffer rejected");

    memset(buf + 8 + 0x28, 'a', 0x100);
    CHECK(wraith_find_module_base(buf, 8 + WRAITH_MODULE_ENTRY_SIZE, "ntoskrnl.exe", &zero) == 0,
          "unterminated name safe");
}

/* ------------------------------------------------------------------ */
/* Cookie normalization                                                */
/* ------------------------------------------------------------------ */

static void test_cookie_normalize(void)
{
    char out[256];
    char input[512];
    const char *value = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

    printf("cookie normalize\n");
    CHECK(wraith_normalize_cookie(value, out, sizeof(out)) && strcmp(out, value) == 0, "raw cookie accepted");
    snprintf(input, sizeof(input), ".ROBLOSECURITY=%s; path=/", value);
    CHECK(wraith_normalize_cookie(input, out, sizeof(out)) && strcmp(out, value) == 0, "cookie header stripped");
    snprintf(input, sizeof(input), "Cookie: .ROBLOSECURITY=%s; other=1", value);
    CHECK(wraith_normalize_cookie(input, out, sizeof(out)) && strcmp(out, value) == 0,
          "Cookie: prefix and attributes dropped");
    snprintf(input, sizeof(input), "  \"%s\"  ", value);
    CHECK(wraith_normalize_cookie(input, out, sizeof(out)) && strcmp(out, value) == 0, "quoted cookie trimmed");
    snprintf(input, sizeof(input), "cookie: %s\r\n", value);
    CHECK(wraith_normalize_cookie(input, out, sizeof(out)) && strcmp(out, value) == 0,
          "case-insensitive prefix and CRLF");
    CHECK(!wraith_normalize_cookie("short", out, sizeof(out)), "too short rejected");
    CHECK(!wraith_normalize_cookie("", out, sizeof(out)), "empty rejected");
    CHECK(!wraith_normalize_cookie(value, out, 10), "small output buffer rejected");
    snprintf(input, sizeof(input), "%s space", value);
    CHECK(!wraith_normalize_cookie(input, out, sizeof(out)), "embedded space rejected");
    snprintf(input, sizeof(input), "Cookie: .ROBLOSECURITY=%s; path=/; secure", value);
    CHECK(wraith_normalize_cookie(input, out, sizeof(out)) && strcmp(out, value) == 0, "trailing attributes ignored");
}

int main(void)
{
    printf("Wraith portable logic tests\n");
    test_generators();
    test_smbios();
    test_storage();
    test_module_list();
    test_cookie_normalize();
    printf("\n%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
