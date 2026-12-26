/*
 * Small probe used by tests/run_tests.sh to check what a process sees with
 * WraithSpoofer.dylib injected. The real hardware on the system must stay
 * unchanged while these values are swapped.
 */

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <net/if_types.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <uuid/uuid.h>

static void print_cf(const char *label, CFTypeRef ref)
{
    char buf[256] = "(null)";
    if (ref && CFGetTypeID(ref) == CFStringGetTypeID()) {
        CFStringGetCString((CFStringRef)ref, buf, sizeof(buf), kCFStringEncodingUTF8);
    }
    printf("%s=%s\n", label, buf);
}

static void print_dict_string(const char *label, CFTypeRef dictRef, CFStringRef key)
{
    char buf[256] = "(null)";
    if (dictRef && CFGetTypeID(dictRef) == CFDictionaryGetTypeID()) {
        CFTypeRef value = CFDictionaryGetValue((CFDictionaryRef)dictRef, key);
        if (value && CFGetTypeID(value) == CFStringGetTypeID()) {
            CFStringGetCString((CFStringRef)value, buf, sizeof(buf), kCFStringEncodingUTF8);
        }
    }
    printf("%s=%s\n", label, buf);
}

static void print_mac_list(void)
{
    struct ifaddrs *list = NULL;
    if (getifaddrs(&list) != 0) {
        printf("macs=(getifaddrs failed)\n");
        return;
    }
    printf("macs=");
    int first = 1;
    for (struct ifaddrs *ifa = list; ifa; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || !ifa->ifa_name) continue;
        if (ifa->ifa_addr->sa_family != AF_LINK) continue;
        struct sockaddr_dl *sdl = (struct sockaddr_dl *)ifa->ifa_addr;
        if (sdl->sdl_type != IFT_ETHER || sdl->sdl_alen < 6) continue;
        unsigned char *m = (unsigned char *)LLADDR(sdl);
        if (!first) printf(",");
        first = 0;
        printf("%s:%02x:%02x:%02x:%02x:%02x:%02x", ifa->ifa_name,
               m[0], m[1], m[2], m[3], m[4], m[5]);
    }
    printf("\n");
    freeifaddrs(list);
}

static void print_sysctls(void)
{
    char brand[256] = {0};
    size_t size = sizeof(brand);
    if (sysctlbyname("machdep.cpu.brand_string", brand, &size, NULL, 0) == 0) {
        printf("cpu_brand=%s\n", brand);
    } else {
        printf("cpu_brand=(failed)\n");
    }

    char model[128] = {0};
    size = sizeof(model);
    if (sysctlbyname("hw.model", model, &size, NULL, 0) == 0) {
        printf("hw_model=%s\n", model);
    } else {
        printf("hw_model=(failed)\n");
    }

    uint64_t memory = 0;
    size = sizeof(memory);
    if (sysctlbyname("hw.memsize", &memory, &size, NULL, 0) == 0) {
        printf("mem_bytes=%llu\n", (unsigned long long)memory);
    } else {
        printf("mem_bytes=(failed)\n");
    }

    int mib_model[2] = { CTL_HW, HW_MODEL };
    char mib_buf[128] = {0};
    size = sizeof(mib_buf);
    if (sysctl(mib_model, 2, mib_buf, &size, NULL, 0) == 0) {
        printf("sysctl_hw_model=%s\n", mib_buf);
    } else {
        printf("sysctl_hw_model=(failed)\n");
    }

    int mib_mem[2] = { CTL_HW, HW_MEMSIZE };
    uint64_t mib_memory = 0;
    size = sizeof(mib_memory);
    if (sysctl(mib_mem, 2, &mib_memory, &size, NULL, 0) == 0) {
        printf("sysctl_mem_bytes=%llu\n", (unsigned long long)mib_memory);
    } else {
        printf("sysctl_mem_bytes=(failed)\n");
    }
}

static void print_battery(void)
{
    io_service_t battery = IOServiceGetMatchingService(kIOMainPortDefault,
                                                        IOServiceMatching("AppleSmartBattery"));
    if (!battery) {
        printf("battery_serial=(no-battery)\nbattery_company=(no-battery)\nbattery_model=(no-battery)\n");
        printf("props_battery_serial=(no-battery)\n");
        return;
    }

    CFTypeRef serial = IORegistryEntryCreateCFProperty(battery, CFSTR("Serial"), kCFAllocatorDefault, 0);
    print_cf("battery_serial", serial);
    if (serial) CFRelease(serial);

    CFTypeRef company = IORegistryEntryCreateCFProperty(battery, CFSTR("Manufacturer"), kCFAllocatorDefault, 0);
    print_cf("battery_company", company);
    if (company) CFRelease(company);

    CFTypeRef model = IORegistryEntryCreateCFProperty(battery, CFSTR("DeviceName"), kCFAllocatorDefault, 0);
    print_cf("battery_model", model);
    if (model) CFRelease(model);

    CFMutableDictionaryRef props = NULL;
    if (IORegistryEntryCreateCFProperties(battery, &props, kCFAllocatorDefault, 0) == KERN_SUCCESS && props) {
        CFTypeRef propSerial = CFDictionaryGetValue(props, CFSTR("Serial"));
        print_cf("props_battery_serial", propSerial);
        CFRelease(props);
    } else {
        printf("props_battery_serial=(failed)\n");
    }

    IOObjectRelease(battery);
}

static void print_storage(void)
{
    io_service_t storage = IOServiceGetMatchingService(kIOMainPortDefault,
                                                        IOServiceMatching("IOEmbeddedNVMeBlockDevice"));
    if (!storage) {
        printf("ssd_serial=(no-storage)\nssd_product=(no-storage)\nssd_vendor=(no-storage)\n");
        printf("props_ssd_serial=(no-storage)\n");
        return;
    }

    CFTypeRef characteristics = IORegistryEntryCreateCFProperty(storage, CFSTR("Device Characteristics"),
                                                               kCFAllocatorDefault, 0);
    print_dict_string("ssd_serial", characteristics, CFSTR("Serial Number"));
    print_dict_string("ssd_product", characteristics, CFSTR("Product Name"));
    print_dict_string("ssd_vendor", characteristics, CFSTR("Vendor Name"));
    if (characteristics) CFRelease(characteristics);

    CFMutableDictionaryRef props = NULL;
    if (IORegistryEntryCreateCFProperties(storage, &props, kCFAllocatorDefault, 0) == KERN_SUCCESS && props) {
        CFTypeRef propCharacteristics = CFDictionaryGetValue(props, CFSTR("Device Characteristics"));
        print_dict_string("props_ssd_serial", propCharacteristics, CFSTR("Serial Number"));
        print_dict_string("props_ssd_product", propCharacteristics, CFSTR("Product Name"));
        CFRelease(props);
    } else {
        printf("props_ssd_serial=(failed)\nprops_ssd_product=(failed)\n");
    }

    IOObjectRelease(storage);
}

int main(void)
{
    @autoreleasepool {
        io_service_t service = IOServiceGetMatchingService(kIOMainPortDefault,
                                                           IOServiceMatching("IOPlatformExpertDevice"));
        if (!service) {
            fprintf(stderr, "no IOPlatformExpertDevice\n");
            return 1;
        }

        CFTypeRef uuid = IORegistryEntryCreateCFProperty(service, CFSTR("IOPlatformUUID"),
                                                         kCFAllocatorDefault, 0);
        print_cf("uuid", uuid);
        if (uuid) CFRelease(uuid);

        CFTypeRef serial = IORegistryEntryCreateCFProperty(service, CFSTR("IOPlatformSerialNumber"),
                                                           kCFAllocatorDefault, 0);
        print_cf("serial", serial);
        if (serial) CFRelease(serial);

        CFTypeRef searched = IORegistryEntrySearchCFProperty(service, kIOServicePlane,
                                                             CFSTR("IOPlatformUUID"),
                                                             kCFAllocatorDefault, 0);
        print_cf("search_uuid", searched);
        if (searched) CFRelease(searched);

        CFMutableDictionaryRef props = NULL;
        if (IORegistryEntryCreateCFProperties(service, &props, kCFAllocatorDefault, 0) == KERN_SUCCESS && props) {
            CFTypeRef p = CFDictionaryGetValue(props, CFSTR("IOPlatformUUID"));
            print_cf("props_uuid", p);
            p = CFDictionaryGetValue(props, CFSTR("IOPlatformSerialNumber"));
            print_cf("props_serial", p);
            CFRelease(props);
        } else {
            printf("props_uuid=(failed)\nprops_serial=(failed)\n");
        }

        char raw[256] = {0};
        uint32_t raw_size = sizeof(raw);
        if (IORegistryEntryGetProperty(service, "IOPlatformUUID", raw, &raw_size) == KERN_SUCCESS) {
            printf("raw_uuid=%s\n", raw);
        } else {
            printf("raw_uuid=(failed)\n");
        }

        IOObjectRelease(service);

        uuid_t host_uuid;
        if (gethostuuid(host_uuid, NULL) == 0) {
            char ubuf[64];
            uuid_unparse_upper(host_uuid, ubuf);
            printf("hostuuid=%s\n", ubuf);
        } else {
            printf("hostuuid=(failed)\n");
        }

        char hostname[256] = {0};
        if (gethostname(hostname, sizeof(hostname)) == 0) {
            printf("hostname=%s\n", hostname);
        } else {
            printf("hostname=(failed)\n");
        }

        struct utsname un;
        if (uname(&un) == 0) {
            printf("nodename=%s\n", un.nodename);
        } else {
            printf("nodename=(failed)\n");
        }

        const char *want_if = getenv("WRAITH_IF");
        if (!want_if || !*want_if) want_if = "en0";
        struct ifaddrs *list = NULL;
        if (getifaddrs(&list) == 0) {
            for (struct ifaddrs *ifa = list; ifa; ifa = ifa->ifa_next) {
                if (!ifa->ifa_addr || !ifa->ifa_name) continue;
                if (strcmp(ifa->ifa_name, want_if) != 0) continue;
                if (ifa->ifa_addr->sa_family != AF_LINK) continue;
                struct sockaddr_dl *sdl = (struct sockaddr_dl *)ifa->ifa_addr;
                if (sdl->sdl_type != IFT_ETHER || sdl->sdl_alen < 6) continue;
                unsigned char *m = (unsigned char *)LLADDR(sdl);
                printf("mac=%02x:%02x:%02x:%02x:%02x:%02x\n", m[0], m[1], m[2], m[3], m[4], m[5]);
                break;
            }
            freeifaddrs(list);
        }
        print_mac_list();

        print_sysctls();

        printf("ns_mem_bytes=%llu\n",
               (unsigned long long)[[NSProcessInfo processInfo] physicalMemory]);

        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (device != nil && device.name != nil) {
            printf("gpu_name=%s\n", device.name.UTF8String);
        } else {
            printf("gpu_name=(none)\n");
        }

        print_battery();
        print_storage();
    }
    return 0;
}
