/*
 * WraithSpoofer.dylib
 *
 * Injected into RobloxPlayer with DYLD_INSERT_LIBRARIES. It rebinds the
 * handful of libc/IOKit/sysctl imports in the main executable that Roblox uses
 * to identify the machine, and returns the identity supplied by the Wraith
 * Spoofer app. The real hardware, drivers and system-wide settings are never
 * touched.
 *
 * Configuration comes from the environment:
 *   WRAITH_UUID             spoofed IOPlatformUUID (36-char UUID)
 *   WRAITH_SERIAL           spoofed IOPlatformSerialNumber
 *   WRAITH_MODEL            spoofed hw.model (for example Mac15,6)
 *   WRAITH_MAC              spoofed MAC for the primary interface (aa:bb:cc:dd:ee:ff)
 *   WRAITH_IF               primary interface name (default en0)
 *   WRAITH_HOSTNAME         spoofed hostname
 *   WRAITH_CPU_MODEL        spoofed machdep.cpu.brand_string (brand + model)
 *   WRAITH_GPU_MODEL        spoofed Metal device name (see WraithHardware.m)
 *   WRAITH_RAM_BYTES        spoofed hw.memsize in bytes (see WraithHardware.m too)
 *   WRAITH_SSD_MODEL        spoofed SSD product name
 *   WRAITH_SSD_COMPANY      spoofed SSD vendor name
 *   WRAITH_SSD_SERIAL       spoofed SSD serial number
 *   WRAITH_BATTERY_MODEL    spoofed battery model / device name
 *   WRAITH_BATTERY_COMPANY  spoofed battery manufacturer
 *   WRAITH_BATTERY_SERIAL   spoofed battery serial number
 *   WRAITH_ID               identity id, written to the session file
 *   WRAITH_LOG              file to append verification events to
 *   WRAITH_SESSION          file to write the active session record to
 */

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mach-o/nlist.h>
#include <mach/mach.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <net/if_types.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>
#include <uuid/uuid.h>

#define MS_LOG_PATH_MAX 1024
#define MS_MAX_REBINDS 16

static pthread_once_t g_once = PTHREAD_ONCE_INIT;

static int g_uuid_ok = 0;
static int g_serial_ok = 0;
static int g_mac_ok = 0;
static int g_host_ok = 0;
static int g_model_ok = 0;
static int g_cpu_ok = 0;
static int g_ram_bytes_ok = 0;
static int g_ssd_model_ok = 0;
static int g_ssd_company_ok = 0;
static int g_ssd_serial_ok = 0;
static int g_battery_model_ok = 0;
static int g_battery_company_ok = 0;
static int g_battery_serial_ok = 0;

static char g_uuid[64];
static char g_serial[64];
static char g_mac_str[32];
static char g_host[256];
static char g_primary_if[IFNAMSIZ];
static char g_ident_id[128];
static char g_log_path[MS_LOG_PATH_MAX];
static char g_session_path[MS_LOG_PATH_MAX];
static char g_model[64];
static char g_cpu_model[192];
static uint64_t g_ram_bytes = 0;
static char g_ssd_model[192];
static char g_ssd_company[96];
static char g_ssd_serial[96];
static char g_battery_model[192];
static char g_battery_company[96];
static char g_battery_serial[96];

static unsigned char g_uuid_bytes[16];
static unsigned char g_mac[6];

static char g_progname[64];
static int g_is_main_process = 0;

static int g_logged_uuid = 0;
static int g_logged_serial = 0;
static int g_logged_mac = 0;
static int g_logged_hostuuid = 0;
static int g_logged_hostname = 0;
static int g_logged_uname = 0;
static int g_logged_model = 0;
static int g_logged_cpu = 0;
static int g_logged_ram_size = 0;
static int g_logged_ssd_serial = 0;
static int g_logged_ssd_company = 0;
static int g_logged_battery_serial = 0;
static int g_logged_battery_company = 0;

static void ms_ensure_init(void);

/* ------------------------------------------------------------------ */
/* Small helpers                                                       */
/* ------------------------------------------------------------------ */

static int ms_hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int ms_parse_uuid(const char *s, unsigned char out[16])
{
    if (!s || strlen(s) != 36) return 0;
    int o = 0;
    for (int i = 0; i < 36; ) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (s[i] != '-') return 0;
            i++;
            continue;
        }
        int hi = ms_hexval((unsigned char)s[i]);
        int lo = ms_hexval((unsigned char)s[i + 1]);
        if (hi < 0 || lo < 0) return 0;
        out[o++] = (unsigned char)((hi << 4) | lo);
        i += 2;
    }
    return o == 16;
}

static int ms_parse_mac(const char *s, unsigned char out[6])
{
    if (!s) return 0;
    size_t len = strlen(s);
    if (len != 17) return 0;
    for (int i = 0; i < 6; i++) {
        int hi = ms_hexval((unsigned char)s[i * 3]);
        int lo = ms_hexval((unsigned char)s[i * 3 + 1]);
        if (hi < 0 || lo < 0) return 0;
        if (i < 5 && s[i * 3 + 2] != ':' && s[i * 3 + 2] != '-') return 0;
        out[i] = (unsigned char)((hi << 4) | lo);
    }
    return 1;
}

static void ms_format_mac(const unsigned char mac[6], char out[18])
{
    snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

static void ms_copy_env(const char *name, char *dst, size_t n)
{
    const char *v = getenv(name);
    if (!dst || n == 0) return;
    if (!v) {
        dst[0] = '\0';
        return;
    }
    snprintf(dst, n, "%s", v);
}

static int ms_contains_ci(const char *haystack, const char *needle)
{
    if (!haystack || !needle || !*needle) return 0;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

static void ms_timestamp(char *buf, size_t n)
{
    time_t now = time(NULL);
    struct tm tmv;
    gmtime_r(&now, &tmv);
    strftime(buf, n, "%Y-%m-%dT%H:%M:%SZ", &tmv);
}

static void ms_write_all(int fd, const char *buf, size_t len)
{
    size_t off = 0;
    while (off < len) {
        ssize_t w = write(fd, buf + off, len - off);
        if (w <= 0) break;
        off += (size_t)w;
    }
}

static void ms_log(const char *fmt, ...)
{
    if (!g_is_main_process || g_log_path[0] != '/') return;

    char ts[32];
    char msg[768];
    char line[1024];
    ms_timestamp(ts, sizeof(ts));

    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    int n = snprintf(line, sizeof(line), "%s pid=%d %s\n", ts, (int)getpid(), msg);
    if (n <= 0) return;
    if ((size_t)n >= sizeof(line)) n = (int)sizeof(line) - 1;

    int fd = open(g_log_path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd >= 0) {
        ms_write_all(fd, line, (size_t)n);
        close(fd);
    }
}

static size_t ms_json_escape(const char *src, char *dst, size_t dst_size)
{
    if (!dst || dst_size == 0) return 0;
    size_t o = 0;
    if (!src) src = "";
    for (size_t i = 0; src[i] != '\0' && o + 7 < dst_size; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') {
            dst[o++] = '\\';
            dst[o++] = (char)c;
        } else if (c == '\n') {
            dst[o++] = '\\';
            dst[o++] = 'n';
        } else if (c == '\r') {
            dst[o++] = '\\';
            dst[o++] = 'r';
        } else if (c == '\t') {
            dst[o++] = '\\';
            dst[o++] = 't';
        } else if (c < 0x20) {
            o += (size_t)snprintf(dst + o, dst_size - o, "\\u%04x", c);
        } else {
            dst[o++] = (char)c;
        }
    }
    dst[o] = '\0';
    return o;
}

static void ms_write_session(void)
{
    if (!g_is_main_process || g_session_path[0] != '/') return;
    if (g_ident_id[0] == '\0') return;

    char ts[32];
    char esc_id[256];
    char esc_host[512];
    char esc_if[64];
    char buf[1400];

    ms_timestamp(ts, sizeof(ts));
    ms_json_escape(g_ident_id, esc_id, sizeof(esc_id));
    ms_json_escape(g_host, esc_host, sizeof(esc_host));
    ms_json_escape(g_primary_if, esc_if, sizeof(esc_if));

    int n = snprintf(buf, sizeof(buf),
                     "{\"pid\":%d,\"started\":\"%s\",\"id\":\"%s\",\"uuid\":\"%s\","
                     "\"serial\":\"%s\",\"mac\":\"%s\",\"hostname\":\"%s\",\"iface\":\"%s\"}\n",
                     (int)getpid(), ts, esc_id, g_uuid, g_serial, g_mac_str, esc_host, esc_if);
    if (n <= 0) return;
    if ((size_t)n >= sizeof(buf)) n = (int)sizeof(buf) - 1;

    int fd = open(g_session_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd >= 0) {
        ms_write_all(fd, buf, (size_t)n);
        close(fd);
    }
}

/* ------------------------------------------------------------------ */
/* IORegistry entry matching                                           */
/* ------------------------------------------------------------------ */

static void ms_entry_class_and_name(io_registry_entry_t entry, char *cls, size_t cls_size,
                                    char *name, size_t name_size)
{
    if (cls && cls_size) cls[0] = '\0';
    if (name && name_size) name[0] = '\0';
    if (!entry) return;

    CFStringRef c = IOObjectCopyClass(entry);
    if (c) {
        if (cls && cls_size) CFStringGetCString(c, cls, (CFIndex)cls_size, kCFStringEncodingUTF8);
        CFRelease(c);
    }
    io_name_t io_name;
    if (name && name_size && IORegistryEntryGetName(entry, io_name) == KERN_SUCCESS) {
        snprintf(name, name_size, "%s", io_name);
    }
}

static int ms_entry_is_battery(io_registry_entry_t entry)
{
    char cls[128], name[128];
    ms_entry_class_and_name(entry, cls, sizeof(cls), name, sizeof(name));
    return ms_contains_ci(cls, "battery") || ms_contains_ci(name, "battery");
}

static int ms_entry_is_storage(io_registry_entry_t entry)
{
    char cls[128], name[128];
    ms_entry_class_and_name(entry, cls, sizeof(cls), name, sizeof(name));
    return ms_contains_ci(cls, "blockstorage") || ms_contains_ci(cls, "blockdevice") ||
           ms_contains_ci(cls, "nvme") || ms_contains_ci(cls, "iomedia") ||
           ms_contains_ci(cls, "appleans") || ms_contains_ci(name, "ssd");
}

/* ------------------------------------------------------------------ */
/* Spoofed values                                                      */
/* ------------------------------------------------------------------ */

static int ms_cfkey_equals(CFStringRef key, const char *lit)
{
    if (!key) return 0;
    if (CFGetTypeID(key) != CFStringGetTypeID()) return 0;
    char buf[96];
    if (!CFStringGetCString(key, buf, sizeof(buf), kCFStringEncodingUTF8)) return 0;
    return strcmp(buf, lit) == 0;
}

static CFTypeRef ms_make_cfstring(const char *value, CFAllocatorRef allocator)
{
    if (!value || !*value) return NULL;
    CFAllocatorRef alloc = allocator ? allocator : kCFAllocatorDefault;
    return CFStringCreateWithCString(alloc, value, kCFStringEncodingUTF8);
}

static CFTypeRef ms_patch_characteristics(CFDictionaryRef original, CFAllocatorRef allocator)
{
    if (!original || CFGetTypeID(original) != CFDictionaryGetTypeID()) return NULL;
    CFAllocatorRef alloc = allocator ? allocator : kCFAllocatorDefault;
    CFMutableDictionaryRef dict = CFDictionaryCreateMutableCopy(alloc, 0, original);
    if (!dict) return NULL;

    if (g_ssd_serial_ok) {
        CFStringRef s = ms_make_cfstring(g_ssd_serial, alloc);
        if (s) {
            CFDictionarySetValue(dict, CFSTR("Serial Number"), s);
            CFRelease(s);
            ms_log("event=hit kind=ssdSerial value=%s", g_ssd_serial);
        }
    }
    if (g_ssd_model_ok) {
        CFStringRef s = ms_make_cfstring(g_ssd_model, alloc);
        if (s) {
            CFDictionarySetValue(dict, CFSTR("Product Name"), s);
            CFRelease(s);
        }
    }
    if (g_ssd_company_ok) {
        CFStringRef s = ms_make_cfstring(g_ssd_company, alloc);
        if (s) {
            CFDictionarySetValue(dict, CFSTR("Vendor Name"), s);
            CFRelease(s);
            if (__atomic_exchange_n(&g_logged_ssd_company, 1, __ATOMIC_RELAXED) == 0) {
                ms_log("event=hit kind=ssdCompany value=%s", g_ssd_company);
            }
        }
    }
    return dict;
}

static const char *ms_ssd_value_for_key(CFStringRef key)
{
    if (ms_cfkey_equals(key, "Serial Number") || ms_cfkey_equals(key, "Serial") ||
        ms_cfkey_equals(key, "SerialNumber")) {
        return g_ssd_serial_ok ? g_ssd_serial : NULL;
    }
    if (ms_cfkey_equals(key, "Product Name") || ms_cfkey_equals(key, "Model") ||
        ms_cfkey_equals(key, "Model Number")) {
        return g_ssd_model_ok ? g_ssd_model : NULL;
    }
    if (ms_cfkey_equals(key, "Vendor Name") || ms_cfkey_equals(key, "Manufacturer") ||
        ms_cfkey_equals(key, "Vendor")) {
        return g_ssd_company_ok ? g_ssd_company : NULL;
    }
    return NULL;
}

static const char *ms_battery_value_for_key(CFStringRef key)
{
    if (ms_cfkey_equals(key, "Serial") || ms_cfkey_equals(key, "Serial Number") ||
        ms_cfkey_equals(key, "BatterySerialNumber") ||
        ms_cfkey_equals(key, "Battery Serial Number")) {
        return g_battery_serial_ok ? g_battery_serial : NULL;
    }
    if (ms_cfkey_equals(key, "DeviceName") || ms_cfkey_equals(key, "Device Name") ||
        ms_cfkey_equals(key, "Model") || ms_cfkey_equals(key, "Model Number") ||
        ms_cfkey_equals(key, "Product Name")) {
        return g_battery_model_ok ? g_battery_model : NULL;
    }
    if (ms_cfkey_equals(key, "Manufacturer") || ms_cfkey_equals(key, "Vendor") ||
        ms_cfkey_equals(key, "Vendor Name")) {
        return g_battery_company_ok ? g_battery_company : NULL;
    }
    return NULL;
}

static void ms_log_value_hit(const char *value)
{
    if (!value) return;
    if (value == g_battery_serial && g_battery_serial_ok) {
        if (__atomic_exchange_n(&g_logged_battery_serial, 1, __ATOMIC_RELAXED) == 0) {
            ms_log("event=hit kind=batterySerial value=%s", value);
        }
    } else if (value == g_ssd_serial && g_ssd_serial_ok) {
        if (__atomic_exchange_n(&g_logged_ssd_serial, 1, __ATOMIC_RELAXED) == 0) {
            ms_log("event=hit kind=ssdSerial value=%s", value);
        }
    } else if (value == g_ssd_company && g_ssd_company_ok) {
        if (__atomic_exchange_n(&g_logged_ssd_company, 1, __ATOMIC_RELAXED) == 0) {
            ms_log("event=hit kind=ssdCompany value=%s", value);
        }
    } else if (value == g_battery_company && g_battery_company_ok) {
        if (__atomic_exchange_n(&g_logged_battery_company, 1, __ATOMIC_RELAXED) == 0) {
            ms_log("event=hit kind=batteryCompany value=%s", value);
        }
    }
}

static CFTypeRef ms_spoof_property_value(io_registry_entry_t entry, CFStringRef key,
                                         CFAllocatorRef allocator)
{
    CFAllocatorRef alloc = allocator ? allocator : kCFAllocatorDefault;

    if (g_uuid_ok && ms_cfkey_equals(key, "IOPlatformUUID")) {
        if (__atomic_exchange_n(&g_logged_uuid, 1, __ATOMIC_RELAXED) == 0) {
            ms_log("event=hit kind=IOPlatformUUID value=%s", g_uuid);
        }
        return ms_make_cfstring(g_uuid, alloc);
    }
    if (g_serial_ok && ms_cfkey_equals(key, "IOPlatformSerialNumber")) {
        if (__atomic_exchange_n(&g_logged_serial, 1, __ATOMIC_RELAXED) == 0) {
            ms_log("event=hit kind=IOPlatformSerialNumber value=%s", g_serial);
        }
        return ms_make_cfstring(g_serial, alloc);
    }

    if (ms_entry_is_battery(entry)) {
        const char *value = ms_battery_value_for_key(key);
        if (value) {
            ms_log_value_hit(value);
            return ms_make_cfstring(value, alloc);
        }
    }

    if (ms_entry_is_storage(entry)) {
        if (ms_cfkey_equals(key, "Device Characteristics") && g_ssd_serial_ok) {
            CFTypeRef real = IORegistryEntryCreateCFProperty(entry, key, alloc, 0);
            CFTypeRef patched = ms_patch_characteristics((CFDictionaryRef)real, alloc);
            if (real) CFRelease(real);
            if (patched) {
                if (__atomic_exchange_n(&g_logged_ssd_serial, 1, __ATOMIC_RELAXED) == 0) {
                    ms_log("event=hit kind=ssdSerial value=%s", g_ssd_serial);
                }
                return patched;
            }
            return NULL;
        }
        const char *value = ms_ssd_value_for_key(key);
        if (value) {
            ms_log_value_hit(value);
            return ms_make_cfstring(value, alloc);
        }
    }
    return NULL;
}

static void ms_replace_dict_string(CFMutableDictionaryRef dict, CFStringRef key,
                                   const char *value, CFAllocatorRef alloc)
{
    if (!value || !*value) return;
    CFStringRef s = ms_make_cfstring(value, alloc);
    if (!s) return;
    CFDictionarySetValue(dict, key, s);
    CFRelease(s);
}

static CFTypeRef ms_ior_create_prop(io_registry_entry_t entry, CFStringRef key,
                                    CFAllocatorRef allocator, IOOptionBits options)
{
    ms_ensure_init();
    CFTypeRef spoof = ms_spoof_property_value(entry, key, allocator);
    if (spoof) return spoof;
    return IORegistryEntryCreateCFProperty(entry, key, allocator, options);
}

static CFTypeRef ms_ior_search_prop(io_registry_entry_t entry, const io_name_t plane,
                                    CFStringRef key, CFAllocatorRef allocator, IOOptionBits options)
{
    ms_ensure_init();
    CFTypeRef spoof = ms_spoof_property_value(entry, key, allocator);
    if (spoof) return spoof;
    return IORegistryEntrySearchCFProperty(entry, plane, key, allocator, options);
}

static kern_return_t ms_ior_create_props(io_registry_entry_t entry,
                                         CFMutableDictionaryRef *properties,
                                         CFAllocatorRef allocator, IOOptionBits options)
{
    ms_ensure_init();

    kern_return_t kr = IORegistryEntryCreateCFProperties(entry, properties, allocator, options);
    if (kr != KERN_SUCCESS || !properties || !*properties) return kr;

    CFAllocatorRef alloc = allocator ? allocator : kCFAllocatorDefault;
    CFMutableDictionaryRef dict = *properties;

    if (g_uuid_ok && CFDictionaryContainsKey(dict, CFSTR("IOPlatformUUID"))) {
        ms_replace_dict_string(dict, CFSTR("IOPlatformUUID"), g_uuid, alloc);
        if (__atomic_exchange_n(&g_logged_uuid, 1, __ATOMIC_RELAXED) == 0) {
            ms_log("event=hit kind=IOPlatformUUID value=%s", g_uuid);
        }
    }
    if (g_serial_ok && CFDictionaryContainsKey(dict, CFSTR("IOPlatformSerialNumber"))) {
        ms_replace_dict_string(dict, CFSTR("IOPlatformSerialNumber"), g_serial, alloc);
        if (__atomic_exchange_n(&g_logged_serial, 1, __ATOMIC_RELAXED) == 0) {
            ms_log("event=hit kind=IOPlatformSerialNumber value=%s", g_serial);
        }
    }

    if (ms_entry_is_battery(entry)) {
        const CFStringRef serialKeys[] = {
            CFSTR("Serial"), CFSTR("Serial Number"), CFSTR("BatterySerialNumber"),
            CFSTR("Battery Serial Number")
        };
        for (size_t i = 0; i < sizeof(serialKeys) / sizeof(serialKeys[0]); i++) {
            if (g_battery_serial_ok && CFDictionaryContainsKey(dict, serialKeys[i])) {
                ms_replace_dict_string(dict, serialKeys[i], g_battery_serial, alloc);
                if (__atomic_exchange_n(&g_logged_battery_serial, 1, __ATOMIC_RELAXED) == 0) {
                    ms_log("event=hit kind=batterySerial value=%s", g_battery_serial);
                }
            }
        }
        if (g_battery_model_ok) {
            const CFStringRef modelKeys[] = {
                CFSTR("DeviceName"), CFSTR("Device Name"), CFSTR("Model"),
                CFSTR("Model Number"), CFSTR("Product Name")
            };
            for (size_t i = 0; i < sizeof(modelKeys) / sizeof(modelKeys[0]); i++) {
                if (CFDictionaryContainsKey(dict, modelKeys[i])) {
                    ms_replace_dict_string(dict, modelKeys[i], g_battery_model, alloc);
                }
            }
        }
        if (g_battery_company_ok) {
            if (CFDictionaryContainsKey(dict, CFSTR("Manufacturer"))) {
                ms_replace_dict_string(dict, CFSTR("Manufacturer"), g_battery_company, alloc);
            }
            if (__atomic_exchange_n(&g_logged_battery_company, 1, __ATOMIC_RELAXED) == 0) {
                ms_log("event=hit kind=batteryCompany value=%s", g_battery_company);
            }
        }
    }

    if (ms_entry_is_storage(entry)) {
        CFTypeRef characteristics = CFDictionaryGetValue(dict, CFSTR("Device Characteristics"));
        if (characteristics && CFGetTypeID(characteristics) == CFDictionaryGetTypeID() &&
            g_ssd_serial_ok) {
            CFTypeRef patched = ms_patch_characteristics((CFDictionaryRef)characteristics, alloc);
            if (patched) {
                CFDictionarySetValue(dict, CFSTR("Device Characteristics"), patched);
                CFRelease(patched);
                if (__atomic_exchange_n(&g_logged_ssd_serial, 1, __ATOMIC_RELAXED) == 0) {
                    ms_log("event=hit kind=ssdSerial value=%s", g_ssd_serial);
                }
            }
        }
        const CFStringRef serialKeys[] = { CFSTR("Serial Number"), CFSTR("Serial") };
        for (size_t i = 0; i < sizeof(serialKeys) / sizeof(serialKeys[0]); i++) {
            if (g_ssd_serial_ok && CFDictionaryContainsKey(dict, serialKeys[i])) {
                ms_replace_dict_string(dict, serialKeys[i], g_ssd_serial, alloc);
            }
        }
        const CFStringRef modelKeys[] = { CFSTR("Product Name"), CFSTR("Model") };
        for (size_t i = 0; i < sizeof(modelKeys) / sizeof(modelKeys[0]); i++) {
            if (g_ssd_model_ok && CFDictionaryContainsKey(dict, modelKeys[i])) {
                ms_replace_dict_string(dict, modelKeys[i], g_ssd_model, alloc);
            }
        }
        const CFStringRef vendorKeys[] = { CFSTR("Vendor Name"), CFSTR("Manufacturer") };
        for (size_t i = 0; i < sizeof(vendorKeys) / sizeof(vendorKeys[0]); i++) {
            if (g_ssd_company_ok && CFDictionaryContainsKey(dict, vendorKeys[i])) {
                ms_replace_dict_string(dict, vendorKeys[i], g_ssd_company, alloc);
                if (__atomic_exchange_n(&g_logged_ssd_company, 1, __ATOMIC_RELAXED) == 0) {
                    ms_log("event=hit kind=ssdCompany value=%s", g_ssd_company);
                }
            }
        }
    }
    return kr;
}

static const char *ms_get_prop_value(io_registry_entry_t entry, const char *name)
{
    if (!name) return NULL;
    if (g_uuid_ok && strcmp(name, "IOPlatformUUID") == 0) {
        if (__atomic_exchange_n(&g_logged_uuid, 1, __ATOMIC_RELAXED) == 0) {
            ms_log("event=hit kind=IOPlatformUUID value=%s", g_uuid);
        }
        return g_uuid;
    }
    if (g_serial_ok && strcmp(name, "IOPlatformSerialNumber") == 0) {
        if (__atomic_exchange_n(&g_logged_serial, 1, __ATOMIC_RELAXED) == 0) {
            ms_log("event=hit kind=IOPlatformSerialNumber value=%s", g_serial);
        }
        return g_serial;
    }
    if (ms_entry_is_battery(entry)) {
        CFStringRef key = CFStringCreateWithCString(kCFAllocatorDefault, name, kCFStringEncodingUTF8);
        const char *value = key ? ms_battery_value_for_key(key) : NULL;
        if (key) CFRelease(key);
        if (value) {
            ms_log_value_hit(value);
            return value;
        }
    }
    if (ms_entry_is_storage(entry)) {
        CFStringRef key = CFStringCreateWithCString(kCFAllocatorDefault, name, kCFStringEncodingUTF8);
        const char *value = key ? ms_ssd_value_for_key(key) : NULL;
        if (key) CFRelease(key);
        if (value) {
            ms_log_value_hit(value);
            return value;
        }
    }
    return NULL;
}

static kern_return_t ms_ior_get_prop(io_registry_entry_t entry, const io_name_t name,
                                     io_struct_inband_t buffer, uint32_t *size)
{
    ms_ensure_init();

    const char *value = ms_get_prop_value(entry, name);
    if (value) {
        if (!size) return kIOReturnBadArgument;
        uint32_t need = (uint32_t)strlen(value) + 1;
        if (!buffer || *size < need) {
            *size = need;
            return kIOReturnNoSpace;
        }
        memcpy(buffer, value, need);
        *size = need;
        return KERN_SUCCESS;
    }

    return IORegistryEntryGetProperty(entry, name, buffer, size);
}

/* ------------------------------------------------------------------ */
/* sysctl spoofing                                                     */
/* ------------------------------------------------------------------ */

static int ms_copy_sysctl_bytes(const void *src, size_t len, void *oldp, size_t *oldlenp)
{
    if (!oldlenp) {
        errno = EINVAL;
        return -1;
    }
    if (!oldp) {
        *oldlenp = len;
        return 0;
    }
    if (*oldlenp < len) {
        *oldlenp = len;
        errno = ENOMEM;
        return -1;
    }
    memcpy(oldp, src, len);
    *oldlenp = len;
    return 0;
}

static int ms_copy_sysctl_string(const char *value, void *oldp, size_t *oldlenp)
{
    return ms_copy_sysctl_bytes(value, strlen(value) + 1, oldp, oldlenp);
}

static int ms_sysctlbyname(const char *name, void *oldp, size_t *oldlenp,
                           void *newp, size_t newlen)
{
    ms_ensure_init();
    if (name && (!newp || newlen == 0)) {
        if (g_cpu_ok && strcmp(name, "machdep.cpu.brand_string") == 0) {
            if (__atomic_exchange_n(&g_logged_cpu, 1, __ATOMIC_RELAXED) == 0) {
                ms_log("event=hit kind=cpuBrand value=%s", g_cpu_model);
            }
            return ms_copy_sysctl_string(g_cpu_model, oldp, oldlenp);
        }
        if (g_model_ok && strcmp(name, "hw.model") == 0) {
            if (__atomic_exchange_n(&g_logged_model, 1, __ATOMIC_RELAXED) == 0) {
                ms_log("event=hit kind=hwModel value=%s", g_model);
            }
            return ms_copy_sysctl_string(g_model, oldp, oldlenp);
        }
        if (g_ram_bytes_ok &&
            (strcmp(name, "hw.memsize") == 0 || strcmp(name, "hw.memsize_usable") == 0 ||
             strcmp(name, "hw.physmem") == 0)) {
            uint64_t value = g_ram_bytes;
            if (__atomic_exchange_n(&g_logged_ram_size, 1, __ATOMIC_RELAXED) == 0) {
                ms_log("event=hit kind=ramSize value=%llu", (unsigned long long)value);
            }
            return ms_copy_sysctl_bytes(&value, sizeof(value), oldp, oldlenp);
        }
    }
    return sysctlbyname(name, oldp, oldlenp, newp, newlen);
}

static int ms_sysctl(int *name, u_int namelen, void *oldp, size_t *oldlenp,
                     void *newp, size_t newlen)
{
    ms_ensure_init();
    if (name && namelen >= 2 && (!newp || newlen == 0)) {
        if (name[0] == CTL_HW && name[1] == HW_MODEL && g_model_ok) {
            if (__atomic_exchange_n(&g_logged_model, 1, __ATOMIC_RELAXED) == 0) {
                ms_log("event=hit kind=hwModel value=%s", g_model);
            }
            return ms_copy_sysctl_string(g_model, oldp, oldlenp);
        }
#ifdef HW_MEMSIZE
        if (name[0] == CTL_HW && name[1] == HW_MEMSIZE && g_ram_bytes_ok) {
            uint64_t value = g_ram_bytes;
            if (__atomic_exchange_n(&g_logged_ram_size, 1, __ATOMIC_RELAXED) == 0) {
                ms_log("event=hit kind=ramSize value=%llu", (unsigned long long)value);
            }
            return ms_copy_sysctl_bytes(&value, sizeof(value), oldp, oldlenp);
        }
#endif
    }
    return sysctl(name, namelen, oldp, oldlenp, newp, newlen);
}

/* ------------------------------------------------------------------ */
/* Network / hostname spoofing                                         */
/* ------------------------------------------------------------------ */

static uint64_t ms_fnv1a(uint64_t h, const void *data, size_t len)
{
    const unsigned char *p = (const unsigned char *)data;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static void ms_mac_for_interface(const char *name, unsigned char out[6])
{
    if (!name) name = "";
    if (g_primary_if[0] != '\0' && strcmp(name, g_primary_if) == 0) {
        memcpy(out, g_mac, 6);
        return;
    }

    uint64_t h = 14695981039346656037ULL;
    h = ms_fnv1a(h, g_mac, 6);
    h = ms_fnv1a(h, name, strlen(name));
    /* Avalanche the bits so every byte of every derived MAC looks random. */
    h ^= h >> 30;
    h *= 0xbf58476d1ce4e5b9ULL;
    h ^= h >> 27;
    h *= 0x94d049bb133111ebULL;
    h ^= h >> 31;

    for (int i = 0; i < 6; i++) {
        out[i] = (unsigned char)((h >> (8 * i)) & 0xFF);
    }
    /* Locally administered, unicast. */
    out[0] = (unsigned char)((out[0] & 0xFC) | 0x02);
    if (memcmp(out, g_mac, 6) == 0) out[5] ^= 0x01;
}

static int ms_getifaddrs(struct ifaddrs **ifap)
{
    ms_ensure_init();

    int rc = getifaddrs(ifap);
    if (rc != 0 || !ifap || !*ifap || !g_mac_ok) return rc;

    int spoofed = 0;
    char first_if[IFNAMSIZ] = "";
    char first_new[18] = "";
    char first_orig[18] = "";
    char primary_if[IFNAMSIZ] = "";
    char primary_new[18] = "";
    char primary_orig[18] = "";

    for (struct ifaddrs *ifa = *ifap; ifa != NULL; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || !ifa->ifa_name) continue;
        if (ifa->ifa_addr->sa_family != AF_LINK) continue;

        struct sockaddr_dl *sdl = (struct sockaddr_dl *)ifa->ifa_addr;
        if (sdl->sdl_type != IFT_ETHER) continue;
        if (sdl->sdl_alen < 6) continue;

        unsigned char newmac[6];
        ms_mac_for_interface(ifa->ifa_name, newmac);

        unsigned char *bytes = (unsigned char *)LLADDR(sdl);
        if (memcmp(bytes, newmac, 6) == 0) continue;

        if (spoofed == 0) {
            snprintf(first_if, sizeof(first_if), "%s", ifa->ifa_name);
            ms_format_mac(bytes, first_orig);
            ms_format_mac(newmac, first_new);
        }
        if (strcmp(ifa->ifa_name, g_primary_if) == 0) {
            snprintf(primary_if, sizeof(primary_if), "%s", ifa->ifa_name);
            ms_format_mac(bytes, primary_orig);
            ms_format_mac(newmac, primary_new);
        }
        memcpy(bytes, newmac, 6);
        spoofed++;
    }

    if (spoofed > 0 && __atomic_exchange_n(&g_logged_mac, 1, __ATOMIC_RELAXED) == 0) {
        if (primary_if[0] != '\0') {
            ms_log("event=hit kind=getifaddrs if=%s value=%s orig=%s count=%d",
                   primary_if, primary_new, primary_orig, spoofed);
        } else {
            ms_log("event=hit kind=getifaddrs if=%s value=%s orig=%s count=%d",
                   first_if, first_new, first_orig, spoofed);
        }
    }
    return rc;
}

static int ms_gethostuuid(uuid_t id, const struct timespec *wait)
{
    ms_ensure_init();
    if (!g_uuid_ok || !id) return gethostuuid(id, wait);
    memcpy(id, g_uuid_bytes, 16);
    if (__atomic_exchange_n(&g_logged_hostuuid, 1, __ATOMIC_RELAXED) == 0) {
        ms_log("event=hit kind=gethostuuid value=%s", g_uuid);
    }
    return 0;
}

static int ms_gethostname(char *name, size_t namelen)
{
    ms_ensure_init();
    if (!g_host_ok || !name || namelen == 0) return gethostname(name, namelen);
    snprintf(name, namelen, "%s", g_host);
    if (__atomic_exchange_n(&g_logged_hostname, 1, __ATOMIC_RELAXED) == 0) {
        ms_log("event=hit kind=gethostname value=%s", g_host);
    }
    return 0;
}

static int ms_uname(struct utsname *buf)
{
    ms_ensure_init();
    int rc = uname(buf);
    if (rc == 0 && g_host_ok && buf) {
        snprintf(buf->nodename, sizeof(buf->nodename), "%s", g_host);
        if (__atomic_exchange_n(&g_logged_uname, 1, __ATOMIC_RELAXED) == 0) {
            ms_log("event=hit kind=uname value=%s", g_host);
        }
    }
    return rc;
}

/* ------------------------------------------------------------------ */
/* Metal device hooks (implemented in WraithHardware.m)                */
/* ------------------------------------------------------------------ */

extern void *MTLCreateSystemDefaultDevice(void);
extern void *MTLCopyAllDevices(void);
extern void WraithHookGPUDevice(void *device);
extern void WraithHookGPUDeviceList(void *devices);

static void *ms_mtl_create_default(void)
{
    void *device = MTLCreateSystemDefaultDevice();
    WraithHookGPUDevice(device);
    return device;
}

static void *ms_mtl_copy_all(void)
{
    void *devices = MTLCopyAllDevices();
    WraithHookGPUDeviceList(devices);
    return devices;
}

/* ------------------------------------------------------------------ */
/* Minimal fishhook-style rebinding of the main executable's imports   */
/* ------------------------------------------------------------------ */

typedef struct {
    const char *symbol;
    void *replacement;
    int patched;
} ms_rebind_entry;

static ms_rebind_entry g_rebinds[MS_MAX_REBINDS] = {
    { "_IORegistryEntryCreateCFProperty",   (void *)&ms_ior_create_prop,   0 },
    { "_IORegistryEntrySearchCFProperty",   (void *)&ms_ior_search_prop,   0 },
    { "_IORegistryEntryCreateCFProperties", (void *)&ms_ior_create_props,  0 },
    { "_IORegistryEntryGetProperty",        (void *)&ms_ior_get_prop,      0 },
    { "_getifaddrs",                        (void *)&ms_getifaddrs,        0 },
    { "_gethostuuid",                       (void *)&ms_gethostuuid,       0 },
    { "_gethostname",                       (void *)&ms_gethostname,       0 },
    { "_uname",                             (void *)&ms_uname,             0 },
    { "_sysctlbyname",                      (void *)&ms_sysctlbyname,      0 },
    { "_sysctl",                            (void *)&ms_sysctl,            0 },
    { "_MTLCreateSystemDefaultDevice",      (void *)&ms_mtl_create_default, 0 },
    { "_MTLCopyAllDevices",                 (void *)&ms_mtl_copy_all,      0 },
};

static int ms_make_writable(void *addr, size_t len)
{
    long pagesize = sysconf(_SC_PAGESIZE);
    if (pagesize <= 0) pagesize = 16384;
    uintptr_t start = (uintptr_t)addr & ~((uintptr_t)pagesize - 1);
    uintptr_t end = ((uintptr_t)addr + len + (uintptr_t)pagesize - 1) & ~((uintptr_t)pagesize - 1);
    if (mprotect((void *)start, end - start, PROT_READ | PROT_WRITE) == 0) return 1;

    /* Fall back to vm_protect with copy-on-write for read-only data pages. */
    return vm_protect(mach_task_self(), (vm_address_t)start, (vm_size_t)(end - start),
                      false, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY) == KERN_SUCCESS ? 1 : 0;
}

static void ms_rebind_main_executable(void)
{
    uint32_t image_count = _dyld_image_count();
    const struct mach_header_64 *header = NULL;
    intptr_t slide = 0;

    for (uint32_t i = 0; i < image_count; i++) {
        const struct mach_header_64 *h = (const struct mach_header_64 *)_dyld_get_image_header(i);
        if (!h || h->magic != MH_MAGIC_64) continue;
        if (h->filetype == MH_EXECUTE) {
            header = h;
            slide = _dyld_get_image_vmaddr_slide(i);
            break;
        }
    }
    if (!header) {
        ms_log("event=rebind patched=0 error=no-main-executable");
        return;
    }

    const struct load_command *lc = (const struct load_command *)(header + 1);
    const struct symtab_command *symtab_cmd = NULL;
    const struct dysymtab_command *dysymtab_cmd = NULL;
    const struct segment_command_64 *linkedit_seg = NULL;

    for (uint32_t c = 0; c < header->ncmds; c++) {
        if (lc->cmd == LC_SYMTAB) {
            symtab_cmd = (const struct symtab_command *)lc;
        } else if (lc->cmd == LC_DYSYMTAB) {
            dysymtab_cmd = (const struct dysymtab_command *)lc;
        } else if (lc->cmd == LC_SEGMENT_64) {
            const struct segment_command_64 *seg = (const struct segment_command_64 *)lc;
            if (strncmp(seg->segname, "__LINKEDIT", sizeof(seg->segname)) == 0) {
                linkedit_seg = seg;
            }
        }
        lc = (const struct load_command *)((const uint8_t *)lc + lc->cmdsize);
    }

    if (!symtab_cmd || !dysymtab_cmd || !linkedit_seg) {
        ms_log("event=rebind patched=0 error=missing-symtab");
        return;
    }

    intptr_t linkedit_base = (intptr_t)slide + (intptr_t)linkedit_seg->vmaddr - (intptr_t)linkedit_seg->fileoff;
    const struct nlist_64 *symtab = (const struct nlist_64 *)(linkedit_base + (intptr_t)symtab_cmd->symoff);
    const char *strtab = (const char *)(linkedit_base + (intptr_t)symtab_cmd->stroff);
    const uint32_t *indirect = (const uint32_t *)(linkedit_base + (intptr_t)dysymtab_cmd->indirectsymoff);
    uint32_t nsyms = symtab_cmd->nsyms;
    uint32_t nindirect = dysymtab_cmd->nindirectsyms;

    int patched_total = 0;
    lc = (const struct load_command *)(header + 1);
    for (uint32_t c = 0; c < header->ncmds; c++) {
        if (lc->cmd == LC_SEGMENT_64) {
            const struct segment_command_64 *seg = (const struct segment_command_64 *)lc;
            const struct section_64 *sect = (const struct section_64 *)(seg + 1);
            for (uint32_t s = 0; s < seg->nsects; s++, sect++) {
                uint32_t type = sect->flags & SECTION_TYPE;
                if (type != S_NON_LAZY_SYMBOL_POINTERS && type != S_LAZY_SYMBOL_POINTERS) continue;
                size_t count = (size_t)sect->size / sizeof(void *);
                void **slots = (void **)((uintptr_t)slide + (uintptr_t)sect->addr);
                for (size_t i = 0; i < count; i++) {
                    uint32_t indirect_idx = sect->reserved1 + (uint32_t)i;
                    if (indirect_idx >= nindirect) continue;
                    uint32_t symidx = indirect[indirect_idx];
                    if (symidx & (INDIRECT_SYMBOL_LOCAL | INDIRECT_SYMBOL_ABS)) continue;
                    if (symidx >= nsyms) continue;
                    const char *name = strtab + symtab[symidx].n_un.n_strx;
                    for (int r = 0; r < MS_MAX_REBINDS; r++) {
                        if (!g_rebinds[r].symbol) continue;
                        if (strcmp(name, g_rebinds[r].symbol) != 0) continue;
                        void **slot = &slots[i];
                        if (*slot != g_rebinds[r].replacement) {
                            if (!ms_make_writable(slot, sizeof(void *))) {
                                ms_log("event=rebind-error symbol=%s", name);
                                break;
                            }
                            *slot = g_rebinds[r].replacement;
                            patched_total++;
                        }
                        g_rebinds[r].patched = 1;
                        break;
                    }
                }
            }
        }
        lc = (const struct load_command *)((const uint8_t *)lc + lc->cmdsize);
    }

    char detail[512];
    size_t off = 0;
    detail[0] = '\0';
    for (int r = 0; r < MS_MAX_REBINDS; r++) {
        if (!g_rebinds[r].symbol || g_rebinds[r].patched) continue;
        int n = snprintf(detail + off, sizeof(detail) - off, "%s%s",
                         off ? "," : "", g_rebinds[r].symbol);
        if (n > 0 && off + (size_t)n < sizeof(detail)) off += (size_t)n;
    }
    ms_log("event=rebind patched=%d missing=%s", patched_total, off ? detail : "-");
}

/* ------------------------------------------------------------------ */
/* Initialisation                                                      */
/* ------------------------------------------------------------------ */

static void ms_init_once(void)
{
    const char *pn = getprogname();
    if (pn) {
        snprintf(g_progname, sizeof(g_progname), "%s", pn);
        g_is_main_process = (strcmp(pn, "RobloxPlayer") == 0);
    }

    ms_copy_env("WRAITH_LOG", g_log_path, sizeof(g_log_path));
    ms_copy_env("WRAITH_SESSION", g_session_path, sizeof(g_session_path));
    ms_copy_env("WRAITH_ID", g_ident_id, sizeof(g_ident_id));

    char tmp[128];
    ms_copy_env("WRAITH_UUID", tmp, sizeof(tmp));
    if (tmp[0] != '\0') {
        for (size_t i = 0; tmp[i] != '\0'; i++) {
            if (tmp[i] >= 'a' && tmp[i] <= 'z') tmp[i] = (char)(tmp[i] - 'a' + 'A');
        }
        if (ms_parse_uuid(tmp, g_uuid_bytes)) {
            snprintf(g_uuid, sizeof(g_uuid), "%s", tmp);
            g_uuid_ok = 1;
        }
    }

    ms_copy_env("WRAITH_SERIAL", tmp, sizeof(tmp));
    if (tmp[0] != '\0') {
        snprintf(g_serial, sizeof(g_serial), "%s", tmp);
        g_serial_ok = 1;
    }

    ms_copy_env("WRAITH_MODEL", g_model, sizeof(g_model));
    if (g_model[0] != '\0') g_model_ok = 1;

    ms_copy_env("WRAITH_MAC", tmp, sizeof(tmp));
    if (tmp[0] != '\0' && ms_parse_mac(tmp, g_mac)) {
        ms_format_mac(g_mac, g_mac_str);
        g_mac_ok = 1;
    }

    ms_copy_env("WRAITH_HOSTNAME", g_host, sizeof(g_host));
    if (g_host[0] != '\0') g_host_ok = 1;

    ms_copy_env("WRAITH_IF", g_primary_if, sizeof(g_primary_if));
    if (g_primary_if[0] == '\0') snprintf(g_primary_if, sizeof(g_primary_if), "en0");

    ms_copy_env("WRAITH_CPU_MODEL", g_cpu_model, sizeof(g_cpu_model));
    if (g_cpu_model[0] != '\0') g_cpu_ok = 1;

    ms_copy_env("WRAITH_RAM_BYTES", tmp, sizeof(tmp));
    if (tmp[0] != '\0') {
        unsigned long long bytes = strtoull(tmp, NULL, 10);
        if (bytes >= 1024ULL * 1024ULL) {
            g_ram_bytes = (uint64_t)bytes;
            g_ram_bytes_ok = 1;
        }
    }

    ms_copy_env("WRAITH_SSD_MODEL", g_ssd_model, sizeof(g_ssd_model));
    if (g_ssd_model[0] != '\0') g_ssd_model_ok = 1;
    ms_copy_env("WRAITH_SSD_COMPANY", g_ssd_company, sizeof(g_ssd_company));
    if (g_ssd_company[0] != '\0') g_ssd_company_ok = 1;
    ms_copy_env("WRAITH_SSD_SERIAL", g_ssd_serial, sizeof(g_ssd_serial));
    if (g_ssd_serial[0] != '\0') g_ssd_serial_ok = 1;

    ms_copy_env("WRAITH_BATTERY_MODEL", g_battery_model, sizeof(g_battery_model));
    if (g_battery_model[0] != '\0') g_battery_model_ok = 1;
    ms_copy_env("WRAITH_BATTERY_COMPANY", g_battery_company, sizeof(g_battery_company));
    if (g_battery_company[0] != '\0') g_battery_company_ok = 1;
    ms_copy_env("WRAITH_BATTERY_SERIAL", g_battery_serial, sizeof(g_battery_serial));
    if (g_battery_serial[0] != '\0') g_battery_serial_ok = 1;
}

static void ms_ensure_init(void)
{
    pthread_once(&g_once, ms_init_once);
}

__attribute__((constructor))
static void ms_ctor(void)
{
    ms_ensure_init();
    if (g_is_main_process) {
        ms_log("event=loaded id=%s uuid=%s serial=%s model=%s mac=%s if=%s host=%s cpu=%s gpu_ram=%s",
               g_ident_id, g_uuid_ok ? g_uuid : "-", g_serial_ok ? g_serial : "-",
               g_model_ok ? g_model : "-", g_mac_ok ? g_mac_str : "-", g_primary_if,
               g_host_ok ? g_host : "-", g_cpu_ok ? g_cpu_model : "-",
               g_ram_bytes_ok ? "set" : "-");
        ms_write_session();
    }
    ms_rebind_main_executable();
}
