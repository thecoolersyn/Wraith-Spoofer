/*
 * Wraith Spoofer for Windows — portable spoofing logic.
 * No libc, no OS headers: safe to compile into the kernel driver.
 */
#include "wraith_logic.h"

/* ------------------------------------------------------------------ */
/* Tiny freestanding helpers                                           */
/* ------------------------------------------------------------------ */

static void wr_copy(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--) {
        *d++ = *s++;
    }
}

static void wr_zero(void *dst, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    while (n--) {
        *d++ = 0;
    }
}

static size_t wr_len(const char *s)
{
    size_t n = 0;
    if (!s) {
        return 0;
    }
    while (s[n]) {
        n++;
    }
    return n;
}

size_t wraith_strnlen(const char *s, size_t max)
{
    size_t n = 0;
    if (!s) {
        return 0;
    }
    while (n < max && s[n]) {
        n++;
    }
    return n;
}

void wraith_trim_copy(char *dst, size_t cap, const char *src)
{
    size_t b, e, n, i;
    if (!dst || cap == 0) {
        return;
    }
    if (!src) {
        dst[0] = 0;
        return;
    }
    b = 0;
    e = wr_len(src);
    while (b < e && (src[b] == ' ' || src[b] == '\t' || src[b] == '\r' || src[b] == '\n')) {
        b++;
    }
    while (e > b && (src[e - 1] == ' ' || src[e - 1] == '\t' || src[e - 1] == '\r' || src[e - 1] == '\n')) {
        e--;
    }
    n = e - b;
    if (n >= cap) {
        n = cap - 1;
    }
    for (i = 0; i < n; i++) {
        dst[i] = src[b + i];
    }
    dst[n] = 0;
}

static int wr_is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static int wr_printable(const char *v, size_t min_len, size_t max_len, int allow_space)
{
    size_t b, e, i;
    if (!v) {
        return 0;
    }
    b = 0;
    e = wr_len(v);
    if (e < min_len || e > max_len + 2) {
        return 0;
    }
    while (b < e && wr_is_space(v[b])) {
        b++;
    }
    while (e > b && wr_is_space(v[e - 1])) {
        e--;
    }
    if (e - b < min_len || e - b > max_len) {
        return 0;
    }
    for (i = b; i < e; i++) {
        unsigned char c = (unsigned char)v[i];
        if (c < 0x20 || c > 0x7E) {
            return 0;
        }
        if (!allow_space && c == ' ') {
            return 0;
        }
    }
    return 1;
}

static int wr_hex_val(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static int wr_is_hex(char c)
{
    return wr_hex_val(c) >= 0;
}

static const char kWrUpperHex[] = "0123456789ABCDEF";
static const char kWrLowerHex[] = "0123456789abcdef";
static const char kWrSerialAlphabet[] = "0123456789ABCDEFGHJKLMNPQRSTUVWXYZ";
static const char kWrHostAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

static void wr_hex_byte(uint8_t value, char *out)
{
    out[0] = kWrUpperHex[(value >> 4) & 0x0F];
    out[1] = kWrUpperHex[value & 0x0F];
}

static void wr_lower_hex_byte(uint8_t value, char *out)
{
    out[0] = kWrLowerHex[(value >> 4) & 0x0F];
    out[1] = kWrLowerHex[value & 0x0F];
}

void wraith_bytes_to_hex(const uint8_t *in, size_t len, char *out)
{
    size_t i;
    if (!out) {
        return;
    }
    for (i = 0; i < len; i++) {
        wr_hex_byte(in[i], out + i * 2);
    }
    out[len * 2] = 0;
}

int wraith_hex_to_bytes(const char *hex, uint8_t *out, size_t cap)
{
    size_t n, i;
    if (!hex || !out) {
        return 0;
    }
    n = wr_len(hex);
    if (n == 0 || (n & 1) || n / 2 > cap) {
        return 0;
    }
    for (i = 0; i < n / 2; i++) {
        int hi = wr_hex_val(hex[i * 2]);
        int lo = wr_hex_val(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) {
            return 0;
        }
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return (int)(n / 2);
}

/* ------------------------------------------------------------------ */
/* Generation                                                          */
/* ------------------------------------------------------------------ */

int wraith_gen_uuid(char out[37])
{
    uint8_t b[16];
    char hex[33];
    size_t i;
    int k;
    if (!out) {
        return 0;
    }
    wraith_random_bytes(b, sizeof(b));
    b[6] = (uint8_t)((b[6] & 0x0F) | 0x40); /* version 4 */
    b[8] = (uint8_t)((b[8] & 0x3F) | 0x80); /* RFC 4122 variant */
    for (i = 0; i < 16; i++) {
        wr_hex_byte(b[i], hex + i * 2);
    }
    hex[32] = 0;
    k = 0;
    for (i = 0; i < 32; i++) {
        if (i == 8 || i == 12 || i == 16 || i == 20) {
            out[k++] = '-';
        }
        out[k++] = hex[i];
    }
    out[k] = 0;
    return 1;
}

int wraith_format_mac(const uint8_t mac[6], char out[18])
{
    size_t i;
    if (!mac || !out) {
        return 0;
    }
    for (i = 0; i < 6; i++) {
        wr_lower_hex_byte(mac[i], out + i * 3);
        if (i != 5) {
            out[i * 3 + 2] = ':';
        }
    }
    out[17] = 0;
    return 1;
}

int wraith_gen_mac(char out[18])
{
    uint8_t b[6];
    wraith_random_bytes(b, sizeof(b));
    b[0] = (uint8_t)((b[0] & 0xFC) | 0x02); /* locally administered, unicast */
    if ((b[0] | b[1] | b[2] | b[3] | b[4] | b[5]) == 0) {
        b[5] = 0x01;
    }
    return wraith_format_mac(b, out);
}

int wraith_parse_mac(const char *text, uint8_t out[6])
{
    size_t n, i;
    int hi, lo;
    if (!text || !out) {
        return 0;
    }
    n = wr_len(text);
    if (n == 17) {
        for (i = 0; i < 6; i++) {
            if (i != 5 && text[i * 3 + 2] != ':' && text[i * 3 + 2] != '-') {
                return 0;
            }
            hi = wr_hex_val(text[i * 3]);
            lo = wr_hex_val(text[i * 3 + 1]);
            if (hi < 0 || lo < 0) {
                return 0;
            }
            out[i] = (uint8_t)((hi << 4) | lo);
        }
        return 1;
    }
    if (n == 12) {
        for (i = 0; i < 6; i++) {
            hi = wr_hex_val(text[i * 2]);
            lo = wr_hex_val(text[i * 2 + 1]);
            if (hi < 0 || lo < 0) {
                return 0;
            }
            out[i] = (uint8_t)((hi << 4) | lo);
        }
        return 1;
    }
    return 0;
}

int wraith_parse_uuid(const char *text, uint8_t out[16])
{
    size_t i, k;
    if (!text || !out) {
        return 0;
    }
    if (wr_len(text) != 36) {
        return 0;
    }
    k = 0;
    for (i = 0; i < 36;) {
        int hi, lo;
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (text[i] != '-') {
                return 0;
            }
            i++;
            continue;
        }
        hi = wr_hex_val(text[i]);
        lo = wr_hex_val(text[i + 1]);
        if (hi < 0 || lo < 0 || k >= 16) {
            return 0;
        }
        out[k++] = (uint8_t)((hi << 4) | lo);
        i += 2;
    }
    return k == 16;
}

void wraith_uuid_to_smbios(const uint8_t guid[16], uint8_t out[16])
{
    /* SMBIOS stores the first three fields little-endian. */
    out[0] = guid[3]; out[1] = guid[2]; out[2] = guid[1]; out[3] = guid[0];
    out[4] = guid[5]; out[5] = guid[4];
    out[6] = guid[7]; out[7] = guid[6];
    {
        int i;
        for (i = 8; i < 16; i++) {
            out[i] = guid[i];
        }
    }
}

void wraith_uuid_from_smbios(const uint8_t smbios[16], uint8_t out[16])
{
    out[0] = smbios[3]; out[1] = smbios[2]; out[2] = smbios[1]; out[3] = smbios[0];
    out[4] = smbios[5]; out[5] = smbios[4];
    out[6] = smbios[7]; out[7] = smbios[6];
    {
        int i;
        for (i = 8; i < 16; i++) {
            out[i] = smbios[i];
        }
    }
}

int wraith_gen_serial(char *out, size_t cap)
{
    uint8_t bytes[16];
    size_t i, n;
    if (!out || cap < 13) {
        return 0;
    }
    n = 12;
    wraith_random_bytes(bytes, n);
    for (i = 0; i < n; i++) {
        out[i] = kWrSerialAlphabet[bytes[i] % (sizeof(kWrSerialAlphabet) - 1)];
    }
    out[n] = 0;
    return 1;
}

int wraith_gen_processor_id(char out[17])
{
    static const char *flags[3] = { "BFEBFBFF", "178BFBFF", "0090F0FF" };
    static const char *ids[6] = { "000906EA", "000A0671", "00B60F40", "00970F40", "00A20F10", "000A0655" };
    uint8_t r[2];
    size_t i;
    if (!out) {
        return 0;
    }
    wraith_random_bytes(r, sizeof(r));
    for (i = 0; i < 8; i++) {
        out[i] = flags[r[0] % 3][i];
        out[8 + i] = ids[r[1] % 6][i];
    }
    out[16] = 0;
    return 1;
}

int wraith_gen_hostname(const char *prefix, char *out, size_t cap)
{
    uint8_t bytes[8];
    size_t plen, i;
    if (!out || cap < 8) {
        return 0;
    }
    if (!prefix || !prefix[0]) {
        prefix = "DESKTOP";
    }
    plen = wr_len(prefix);
    if (plen + 1 + 4 + 1 > cap) {
        plen = cap - 7;
    }
    for (i = 0; i < plen; i++) {
        out[i] = prefix[i];
    }
    out[plen] = '-';
    wraith_random_bytes(bytes, 4);
    for (i = 0; i < 4; i++) {
        out[plen + 1 + i] = kWrHostAlphabet[bytes[i] % (sizeof(kWrHostAlphabet) - 1)];
    }
    out[plen + 5] = 0;
    return 1;
}

int wraith_gen_bios_date(char out[16])
{
    static const int years[4] = { 2022, 2023, 2024, 2025 };
    uint8_t r[3];
    int mon, day, year;
    if (!out) {
        return 0;
    }
    wraith_random_bytes(r, sizeof(r));
    year = years[r[0] & 3];
    mon = 1 + (r[1] % 12);
    day = 1 + (r[2] % 28);
    out[0] = (char)('0' + (mon / 10));
    out[1] = (char)('0' + (mon % 10));
    out[2] = '/';
    out[3] = (char)('0' + (day / 10));
    out[4] = (char)('0' + (day % 10));
    out[5] = '/';
    out[6] = (char)('0' + (year / 1000));
    out[7] = (char)('0' + ((year / 100) % 10));
    out[8] = (char)('0' + ((year / 10) % 10));
    out[9] = (char)('0' + (year % 10));
    out[10] = 0;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Validation                                                          */
/* ------------------------------------------------------------------ */

int wraith_valid_uuid(const char *v)
{
    size_t i;
    if (!v || wr_len(v) != 36) {
        return 0;
    }
    for (i = 0; i < 36; i++) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (v[i] != '-') {
                return 0;
            }
        } else if (!wr_is_hex(v[i])) {
            return 0;
        }
    }
    return 1;
}

int wraith_valid_mac(const char *v)
{
    uint8_t mac[6];
    if (!v || wr_len(v) != 17) {
        return 0;
    }
    if (!wraith_parse_mac(v, mac)) {
        return 0;
    }
    /* unicast, locally administered */
    return (mac[0] & 0x01) == 0 && (mac[0] & 0x02) != 0;
}

int wraith_valid_hostname(const char *v)
{
    size_t n, i;
    if (!v) {
        return 0;
    }
    n = wr_len(v);
    if (n == 0 || n > 63 || v[0] == '-' || v[n - 1] == '-') {
        return 0;
    }
    for (i = 0; i < n; i++) {
        char c = v[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) {
            return 0;
        }
    }
    return 1;
}

int wraith_valid_serial(const char *v)
{
    return wr_printable(v, 4, 32, 0);
}

int wraith_valid_company(const char *v)
{
    return wr_printable(v, 1, 47, 1);
}

int wraith_valid_model(const char *v)
{
    return wr_printable(v, 1, 63, 1);
}

int wraith_valid_bios_date(const char *v)
{
    if (!v || wr_len(v) != 10) {
        return 0;
    }
    if (v[2] != '/' || v[5] != '/') {
        return 0;
    }
    {
        int i;
        for (i = 0; i < 10; i++) {
            if (i == 2 || i == 5) {
                continue;
            }
            if (v[i] < '0' || v[i] > '9') {
                return 0;
            }
        }
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* SMBIOS                                                              */
/* ------------------------------------------------------------------ */

/*
 * Bounds of one SMBIOS structure at `pos`.
 * end_out       — first byte after the structure (including its string set)
 * strings_end   — offset of the terminating NUL pair (first NUL)
 */
static int wr_smb_bounds(const uint8_t *t, size_t len, size_t pos, size_t *end_out, size_t *strings_end)
{
    size_t slen, p;
    if (!t || pos + 4 > len) {
        return 0;
    }
    slen = t[pos + 1];
    if (slen < 4 || pos + slen > len) {
        return 0;
    }
    p = pos + slen;
    while (p < len) {
        size_t q = p;
        while (q < len && t[q] != 0) {
            q++;
        }
        if (q >= len) {
            return 0;
        }
        if (q + 1 >= len) {
            /* table ends right after a single NUL */
            *end_out = len;
            *strings_end = q;
            return 1;
        }
        if (t[q + 1] == 0) {
            *end_out = q + 2;
            *strings_end = q;
            return 1;
        }
        p = q + 1;
    }
    return 0;
}

int wraith_smbios_validate(const uint8_t *table, size_t length, char *reason, size_t reason_cap)
{
    size_t pos;
    uint32_t count;
    int seen1, seen2;

#define WR_SMB_FAIL(msg)                                                       \
    do {                                                                       \
        const char *m_ = (msg);                                                \
        size_t k_ = 0;                                                         \
        if (reason && reason_cap) {                                            \
            while (m_[k_] && k_ + 1 < reason_cap) {                            \
                reason[k_] = m_[k_];                                           \
                k_++;                                                          \
            }                                                                  \
            reason[k_] = 0;                                                    \
        }                                                                      \
        return 0;                                                              \
    } while (0)

    if (reason && reason_cap) {
        reason[0] = 0;
    }
    if (!table) {
        WR_SMB_FAIL("no table");
    }
    if (length < 0x30) {
        WR_SMB_FAIL("table too short");
    }
    if (length > WRAITH_SMBIOS_MAX_LEN) {
        WR_SMB_FAIL("table implausibly large");
    }

    pos = 0;
    count = 0;
    seen1 = 0;
    seen2 = 0;
    while (pos + 4 <= length) {
        size_t end, strings_end;
        uint8_t type;
        if (!wr_smb_bounds(table, length, pos, &end, &strings_end)) {
            WR_SMB_FAIL("malformed structure");
        }
        type = table[pos];
        if (count == 0 && type != 0) {
            WR_SMB_FAIL("does not start with type 0");
        }
        if (type == 1) {
            seen1 = 1;
        } else if (type == 2) {
            seen2 = 1;
        }
        count++;
        if (type == 127) {
            break;
        }
        if (end <= pos) {
            WR_SMB_FAIL("structure does not advance");
        }
        pos = end;
    }
    if (count < 4) {
        WR_SMB_FAIL("too few structures");
    }
    if (!seen1) {
        WR_SMB_FAIL("no system information (type 1)");
    }
    if (!seen2) {
        WR_SMB_FAIL("no baseboard information (type 2)");
    }
    return 1;
#undef WR_SMB_FAIL
}

int wraith_smbios_count(const uint8_t *table, size_t length, uint32_t *structures_out)
{
    size_t pos = 0;
    uint32_t count = 0;
    if (!table || !structures_out) {
        return 0;
    }
    if (!wraith_smbios_validate(table, length, NULL, 0)) {
        return 0;
    }
    while (pos + 4 <= length) {
        size_t end = 0, strings_end = 0;
        uint8_t type;
        if (!wr_smb_bounds(table, length, pos, &end, &strings_end)) {
            break;
        }
        count++;
        type = table[pos];
        if (type == 127) {
            break;
        }
        pos = end;
    }
    *structures_out = count;
    return 1;
}

static int wr_smb_string_area(const uint8_t *t, size_t struct_off, size_t struct_len, size_t strings_end,
                              uint8_t index, size_t *str_off, size_t *str_len)
{
    size_t p, start;
    if (index == 0) {
        return 0;
    }
    p = struct_off + struct_len;
    while (index > 1) {
        while (p < strings_end && t[p] != 0) {
            p++;
        }
        if (p >= strings_end) {
            return 0;
        }
        p++;
        index--;
    }
    if (p >= strings_end) {
        return 0;
    }
    start = p;
    while (p < strings_end && t[p] != 0) {
        p++;
    }
    *str_off = start;
    *str_len = p - start;
    return 1;
}

static int wr_smb_patch_string(uint8_t *t, size_t pos, size_t struct_len, size_t strings_end,
                               size_t field_off, const char *value, uint32_t flag, wraith_smbios_result *res)
{
    uint8_t idx;
    size_t off = 0, old_len = 0, i, vlen;
    if (field_off >= struct_len) {
        res->fields_skipped++;
        return 0;
    }
    idx = t[pos + field_off];
    if (idx == 0 || !value || !value[0]) {
        res->fields_skipped++;
        return 0;
    }
    if (!wr_smb_string_area(t, pos, struct_len, strings_end, idx, &off, &old_len) || old_len == 0) {
        res->fields_skipped++;
        return 0;
    }
    vlen = wr_len(value);
    for (i = 0; i < old_len; i++) {
        uint8_t c = (i < vlen) ? (uint8_t)value[i] : (uint8_t)' ';
        if (c < 0x20 || c > 0x7E) {
            c = (uint8_t)' ';
        }
        t[off + i] = c;
    }
    res->strings_patched++;
    res->bytes_patched += (uint32_t)old_len;
    res->patched_flags |= flag;
    return 1;
}

static int wr_smb_patch_bytes(uint8_t *t, size_t pos, size_t struct_len, size_t field_off,
                              const uint8_t *bytes, size_t n, uint32_t flag, wraith_smbios_result *res)
{
    size_t i;
    int nonzero = 0;
    if (field_off + n > struct_len) {
        res->fields_skipped++;
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (bytes[i]) {
            nonzero = 1;
        }
    }
    if (!nonzero) {
        res->fields_skipped++;
        return 0;
    }
    for (i = 0; i < n; i++) {
        t[pos + field_off + i] = bytes[i];
    }
    res->bytes_patched += (uint32_t)n;
    res->patched_flags |= flag;
    return 1;
}

int wraith_smbios_apply(uint8_t *table, size_t length, const wraith_smbios_cfg *cfg, wraith_smbios_result *res)
{
    size_t pos;
    uint32_t flags;

    if (!res) {
        return 0;
    }
    wr_zero(res, sizeof(*res));
    if (!table || !cfg) {
        wr_copy(res->reason, "no table", 9);
        return 0;
    }
    if (!wraith_smbios_validate(table, length, res->reason, sizeof(res->reason))) {
        return 0;
    }
    res->validated = 1;
    flags = cfg->flags;

    pos = 0;
    while (pos + 4 <= length) {
        size_t end = 0, strings_end = 0, slen;
        uint8_t type;
        if (!wr_smb_bounds(table, length, pos, &end, &strings_end)) {
            break;
        }
        type = table[pos];
        slen = table[pos + 1];
        res->structures++;

        if (type == 0 && (flags & WRAITH_T_SMBIOS_BIOS)) {
            wr_smb_patch_string(table, pos, slen, strings_end, 0x05, cfg->bios_version, WRAITH_T_SMBIOS_BIOS, res);
            wr_smb_patch_string(table, pos, slen, strings_end, 0x08, cfg->bios_date, WRAITH_T_SMBIOS_BIOS, res);
        } else if (type == 1 && (flags & WRAITH_T_SMBIOS_SYSTEM)) {
            wr_smb_patch_string(table, pos, slen, strings_end, 0x04, cfg->system_manufacturer, WRAITH_T_SMBIOS_SYSTEM, res);
            wr_smb_patch_string(table, pos, slen, strings_end, 0x05, cfg->system_product, WRAITH_T_SMBIOS_SYSTEM, res);
            wr_smb_patch_string(table, pos, slen, strings_end, 0x07, cfg->system_serial, WRAITH_T_SMBIOS_SYSTEM, res);
            wr_smb_patch_bytes(table, pos, slen, 0x08, cfg->system_uuid, 16, WRAITH_T_SMBIOS_SYSTEM, res);
        } else if (type == 2 && (flags & WRAITH_T_SMBIOS_BOARD)) {
            wr_smb_patch_string(table, pos, slen, strings_end, 0x04, cfg->system_manufacturer, WRAITH_T_SMBIOS_BOARD, res);
            wr_smb_patch_string(table, pos, slen, strings_end, 0x05, cfg->system_product, WRAITH_T_SMBIOS_BOARD, res);
            wr_smb_patch_string(table, pos, slen, strings_end, 0x07, cfg->board_serial, WRAITH_T_SMBIOS_BOARD, res);
        } else if (type == 3 && (flags & WRAITH_T_SMBIOS_SYSTEM)) {
            wr_smb_patch_string(table, pos, slen, strings_end, 0x04, cfg->system_manufacturer, WRAITH_T_SMBIOS_SYSTEM, res);
            wr_smb_patch_string(table, pos, slen, strings_end, 0x07, cfg->system_serial, WRAITH_T_SMBIOS_SYSTEM, res);
        } else if (type == 4 && (flags & WRAITH_T_SMBIOS_CPU)) {
            wr_smb_patch_string(table, pos, slen, strings_end, 0x07, cfg->cpu_manufacturer, WRAITH_T_SMBIOS_CPU, res);
            wr_smb_patch_string(table, pos, slen, strings_end, 0x10, cfg->cpu_version, WRAITH_T_SMBIOS_CPU, res);
            wr_smb_patch_bytes(table, pos, slen, 0x08, cfg->cpu_processor_id, 8, WRAITH_T_SMBIOS_CPU, res);
        } else if (type == 17 && (flags & WRAITH_T_SMBIOS_RAM)) {
            wr_smb_patch_string(table, pos, slen, strings_end, 0x17, cfg->ram_manufacturer, WRAITH_T_SMBIOS_RAM, res);
            wr_smb_patch_string(table, pos, slen, strings_end, 0x18, cfg->ram_serial, WRAITH_T_SMBIOS_RAM, res);
            wr_smb_patch_string(table, pos, slen, strings_end, 0x1A, cfg->ram_part_number, WRAITH_T_SMBIOS_RAM, res);
        }

        if (type == 127) {
            break;
        }
        pos = end;
    }
    return res->patched_flags != 0;
}

/* Walk the table and locate the first structure of `type`. */
static int wr_smb_find(const uint8_t *t, size_t len, uint8_t type, size_t *pos_out, size_t *struct_len,
                       size_t *strings_end)
{
    size_t pos = 0;
    while (pos + 4 <= len) {
        size_t end = 0, s_end = 0;
        if (!wr_smb_bounds(t, len, pos, &end, &s_end)) {
            return 0;
        }
        if (t[pos] == type) {
            *pos_out = pos;
            *struct_len = t[pos + 1];
            *strings_end = s_end;
            return 1;
        }
        if (t[pos] == 127) {
            break;
        }
        pos = end;
    }
    return 0;
}

int wraith_smbios_read_string(const uint8_t *table, size_t length, uint8_t type, size_t field_offset,
                              char *out, size_t out_cap)
{
    size_t pos = 0, slen = 0, strings_end = 0, off = 0, len = 0;
    uint8_t idx;
    if (out && out_cap) {
        out[0] = 0;
    }
    if (!table || !out || out_cap == 0 || field_offset >= 0x40) {
        return 0;
    }
    if (!wr_smb_find(table, length, type, &pos, &slen, &strings_end)) {
        return 0;
    }
    if (field_offset >= slen) {
        return 0;
    }
    idx = table[pos + field_offset];
    if (idx == 0) {
        return 0;
    }
    if (!wr_smb_string_area(table, pos, slen, strings_end, idx, &off, &len)) {
        return 0;
    }
    if (len >= out_cap) {
        len = out_cap - 1;
    }
    {
        size_t i;
        for (i = 0; i < len; i++) {
            out[i] = (char)table[off + i];
        }
        out[len] = 0;
    }
    return 1;
}

int wraith_smbios_read_bytes(const uint8_t *table, size_t length, uint8_t type, size_t field_offset,
                             uint8_t *out, size_t n)
{
    size_t pos = 0, slen = 0, strings_end = 0, i;
    if (!table || !out || n == 0) {
        return 0;
    }
    if (!wr_smb_find(table, length, type, &pos, &slen, &strings_end)) {
        return 0;
    }
    if (field_offset + n > slen) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        out[i] = table[pos + field_offset + i];
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Storage                                                             */
/* ------------------------------------------------------------------ */

static uint32_t wr_read32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void wraith_ata_write_string(uint8_t *field, size_t field_len, const char *value)
{
    size_t i, n, vlen;
    if (!field || field_len == 0) {
        return;
    }
    vlen = wr_len(value);
    n = vlen < field_len ? vlen : field_len;
    for (i = 0; i < field_len; i++) {
        unsigned char c = (i < n) ? (unsigned char)value[i] : (unsigned char)' ';
        if (c < 0x20 || c > 0x7E) {
            c = (unsigned char)' ';
        }
        if ((i & 1) == 0 && i + 1 < field_len) {
            field[i + 1] = c;
        } else if ((i & 1) == 1 && i >= 1) {
            field[i - 1] = c;
        } else {
            field[i] = c;
        }
    }
}

static void wr_disk_record(wraith_disk_result *res, const char *serial, const char *product, const char *revision)
{
    if (!res) {
        return;
    }
    wraith_trim_copy(res->serial, sizeof(res->serial), serial ? serial : "");
    wraith_trim_copy(res->product, sizeof(res->product), product ? product : "");
    wraith_trim_copy(res->revision, sizeof(res->revision), revision ? revision : "");
}

int wraith_storage_patch_descriptor(uint8_t *buffer, size_t length, const wraith_disk_cfg *cfg, wraith_disk_result *result)
{
    uint32_t size, off_serial, off_product, off_revision;
    static const char *no_value = "";
    struct {
        uint32_t off;
        const char *value;
    } fields[3];
    int i;

    if (result) {
        wr_zero(result, sizeof(*result));
    }
    if (!buffer || !cfg || length < 36) {
        return 0;
    }
    size = wr_read32(buffer + 4);
    if (size == 0 || size > length) {
        size = (uint32_t)length;
    }
    if (size < 36) {
        return 0;
    }
    off_product = wr_read32(buffer + 16);
    off_revision = wr_read32(buffer + 20);
    off_serial = wr_read32(buffer + 24);

    fields[0].off = off_serial;
    fields[0].value = cfg->serial;
    fields[1].off = off_product;
    fields[1].value = cfg->product;
    fields[2].off = off_revision;
    fields[2].value = cfg->revision;

    for (i = 0; i < 3; i++) {
        size_t old_len, vlen, n, k;
        uint8_t *dst;
        if (fields[i].off == 0 || fields[i].off + 1 >= size) {
            continue;
        }
        dst = buffer + fields[i].off;
        old_len = wraith_strnlen((const char *)dst, size - fields[i].off);
        if (old_len == 0 || old_len >= size - fields[i].off) {
            continue; /* not NUL terminated inside the buffer: leave it alone */
        }
        vlen = wr_len(fields[i].value);
        if (vlen == 0) {
            continue;
        }
        n = vlen < old_len ? vlen : old_len;
        for (k = 0; k < n; k++) {
            uint8_t c = (uint8_t)fields[i].value[k];
            if (c < 0x20 || c > 0x7E) {
                c = (uint8_t)' ';
            }
            dst[k] = c;
        }
        dst[n] = 0;
        if (result) {
            result->patched |= WRAITH_STORAGE_DESC;
        }
    }
    if (result && (result->patched & WRAITH_STORAGE_DESC)) {
        wr_disk_record(result,
                       (off_serial && off_serial < size) ? (const char *)buffer + off_serial : no_value,
                       (off_product && off_product < size) ? (const char *)buffer + off_product : no_value,
                       (off_revision && off_revision < size) ? (const char *)buffer + off_revision : no_value);
    }
    return result ? (result->patched & WRAITH_STORAGE_DESC) != 0 : 1;
}

int wraith_storage_patch_identify(uint8_t *identify, size_t length, const wraith_disk_cfg *cfg, wraith_disk_result *result)
{
    if (result) {
        wr_zero(result, sizeof(*result));
    }
    if (!identify || !cfg || length < 512) {
        return 0;
    }
    if (cfg->serial[0]) {
        wraith_ata_write_string(identify + 20, 20, cfg->serial);
        if (result) {
            result->patched |= WRAITH_STORAGE_ATA;
        }
    }
    if (cfg->revision[0]) {
        wraith_ata_write_string(identify + 46, 8, cfg->revision);
        if (result) {
            result->patched |= WRAITH_STORAGE_ATA;
        }
    }
    if (cfg->product[0]) {
        wraith_ata_write_string(identify + 54, 40, cfg->product);
        if (result) {
            result->patched |= WRAITH_STORAGE_ATA;
        }
    }
    if (result && (result->patched & WRAITH_STORAGE_ATA)) {
        /* Report what the identify data now carries (unswap for display). */
        char tmp[41];
        size_t i;
        for (i = 0; i < 20; i += 2) {
            tmp[i] = (char)identify[20 + i + 1];
            tmp[i + 1] = (char)identify[20 + i];
        }
        tmp[20] = 0;
        wr_disk_record(result, tmp, NULL, NULL);
    }
    return result ? (result->patched & WRAITH_STORAGE_ATA) != 0 : 1;
}

/* ------------------------------------------------------------------ */
/* Kernel module list (SystemModuleInformation, x64)                   */
/* ------------------------------------------------------------------ */

static int wr_ascii_lower(char c)
{
    if (c >= 'A' && c <= 'Z') {
        return c - 'A' + 'a';
    }
    return (int)(unsigned char)c;
}

static int wr_ieq_len(const char *a, size_t a_len, const char *b)
{
    size_t b_len = wr_len(b);
    size_t i;
    if (a_len != b_len) {
        return 0;
    }
    for (i = 0; i < a_len; i++) {
        if (wr_ascii_lower(a[i]) != wr_ascii_lower(b[i])) {
            return 0;
        }
    }
    return 1;
}

static int wr_has_prefix_ci(const char *s, size_t len, const char *prefix)
{
    size_t pl = wr_len(prefix);
    size_t i;
    if (len < pl) {
        return 0;
    }
    for (i = 0; i < pl; i++) {
        if (wr_ascii_lower(s[i]) != wr_ascii_lower(prefix[i])) {
            return 0;
        }
    }
    return 1;
}

static int wr_has_suffix_ci(const char *s, size_t len, const char *suffix)
{
    size_t sl = wr_len(suffix);
    size_t i;
    if (len < sl) {
        return 0;
    }
    for (i = 0; i < sl; i++) {
        if (wr_ascii_lower(s[len - sl + i]) != wr_ascii_lower(suffix[i])) {
            return 0;
        }
    }
    return 1;
}

int wraith_module_name_matches(const char *path, size_t path_len, const char *wanted)
{
    size_t len, start, i, base_len;
    const char *base;
    if (!path || !wanted || wanted[0] == 0) {
        return 0;
    }
    len = wraith_strnlen(path, path_len);
    if (len == 0) {
        return 0;
    }
    start = 0;
    for (i = 0; i < len; i++) {
        if (path[i] == '\\' || path[i] == '/') {
            start = i + 1;
        }
    }
    base = path + start;
    base_len = len - start;
    if (wr_ieq_len(base, base_len, wanted)) {
        return 1;
    }
    if (wr_ieq_len(wanted, wr_len(wanted), "ntoskrnl.exe") && wr_has_suffix_ci(base, base_len, ".exe")) {
        if (wr_has_prefix_ci(base, base_len, "ntoskrnl") ||
            wr_has_prefix_ci(base, base_len, "ntkrnl") ||
            wr_has_prefix_ci(base, base_len, "ntkrpa")) {
            return 1;
        }
    }
    return 0;
}

uint64_t wraith_find_module_base(const uint8_t *buffer, size_t size, const char *wanted, int *zero_base)
{
    uint32_t count, i;
    uint64_t capacity, found = 0;
    int seen_zero = 0;

    if (zero_base) {
        *zero_base = 0;
    }
    if (!buffer || !wanted || wanted[0] == 0 || size < 8 + WRAITH_MODULE_ENTRY_SIZE) {
        return 0;
    }
    count = (uint32_t)buffer[0] | ((uint32_t)buffer[1] << 8) |
            ((uint32_t)buffer[2] << 16) | ((uint32_t)buffer[3] << 24);
    capacity = (size - 8) / WRAITH_MODULE_ENTRY_SIZE;
    if ((uint64_t)count > capacity) {
        count = (uint32_t)capacity;
    }
    for (i = 0; i < count; i++) {
        const uint8_t *entry = buffer + 8 + (size_t)i * WRAITH_MODULE_ENTRY_SIZE;
        const char *full = (const char *)(entry + 0x28);
        uint16_t name_off = (uint16_t)((uint16_t)entry[0x26] | ((uint16_t)entry[0x27] << 8));
        uint64_t image_base = 0;
        int k, match;
        for (k = 7; k >= 0; k--) {
            image_base = (image_base << 8) | (uint64_t)entry[0x10 + k];
        }
        match = wraith_module_name_matches(full, 0x100, wanted);
        if (!match && name_off < 0x100) {
            match = wraith_module_name_matches(full + name_off, (size_t)(0x100 - name_off), wanted);
        }
        if (!match) {
            continue;
        }
        if (image_base != 0) {
            found = image_base;
            break;
        }
        seen_zero = 1;
    }
    if (!found && seen_zero && zero_base) {
        *zero_base = 1;
    }
    return found;
}

/* ------------------------------------------------------------------ */
/* Misc                                                                */
/* ------------------------------------------------------------------ */

static int wr_find_ci(const char *haystack, size_t start, size_t end, const char *needle)
{
    size_t n = wr_len(needle);
    size_t i, j;
    if (n == 0 || start >= end || start + n > end) {
        return 0;
    }
    for (i = start; i + n <= end; i++) {
        int match = 1;
        for (j = 0; j < n; j++) {
            if (wr_ascii_lower(haystack[i + j]) != wr_ascii_lower(needle[j])) {
                match = 0;
                break;
            }
        }
        if (match) {
            return (int)i + 1;
        }
    }
    return 0;
}

int wraith_normalize_cookie(const char *raw, char *out, size_t cap)
{
    size_t b = 0, e, len, i;
    int found;

    if (!raw || !out || cap == 0) {
        return 0;
    }
    out[0] = 0;
    e = wr_len(raw);
    while (b < e && wr_is_space(raw[b])) {
        b++;
    }
    while (e > b && wr_is_space(raw[e - 1])) {
        e--;
    }
    if (b >= e) {
        return 0;
    }
    if (e - b >= 7 && wr_find_ci(raw, b, b + 7, "cookie:") == 1) {
        b += 7;
        while (b < e && wr_is_space(raw[b])) {
            b++;
        }
    }
    found = wr_find_ci(raw, b, e, ".ROBLOSECURITY=");
    if (found) {
        b = (size_t)(found - 1) + 15;
    } else {
        found = wr_find_ci(raw, b, e, "ROBLOSECURITY=");
        if (found) {
            b = (size_t)(found - 1) + 14;
        }
    }
    for (i = b; i < e; i++) {
        if (raw[i] == ';' || raw[i] == '\r' || raw[i] == '\n') {
            e = i;
            break;
        }
    }
    while (b < e && wr_is_space(raw[b])) {
        b++;
    }
    while (e > b && wr_is_space(raw[e - 1])) {
        e--;
    }
    while (b < e && (raw[b] == '"' || raw[b] == '\'')) {
        b++;
    }
    while (e > b && (raw[e - 1] == '"' || raw[e - 1] == '\'')) {
        e--;
    }
    while (b < e && wr_is_space(raw[b])) {
        b++;
    }
    while (e > b && wr_is_space(raw[e - 1])) {
        e--;
    }
    len = e - b;
    if (len < 20 || len + 1 > cap) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)raw[b + i];
        if (c < 0x21 || c > 0x7E) {
            return 0;
        }
        out[i] = raw[b + i];
    }
    out[len] = 0;
    return 1;
}

uint32_t wraith_crc32(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    int b;
    for (i = 0; i < len; i++) {
        crc ^= data[i];
        for (b = 0; b < 8; b++) {
            if (crc & 1) {
                crc = (crc >> 1) ^ 0xEDB88320u;
            } else {
                crc >>= 1;
            }
        }
    }
    return ~crc;
}
