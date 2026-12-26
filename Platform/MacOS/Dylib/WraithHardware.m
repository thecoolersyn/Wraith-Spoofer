// WraithHardware.m
//
// Hardware identity hooks that need the Objective-C runtime:
//   - Metal device name (MTLDevice.name) spoofed to WRAITH_GPU_MODEL, which is
//     what Roblox logs as "Metal renderer: …".
//   - -[NSProcessInfo physicalMemory] spoofed to WRAITH_RAM_BYTES.
//
// CPU brand, hw.model and hw.memsize are rebound in WraithSpoofer.c.

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#import <fcntl.h>
#import <stdarg.h>
#import <stdio.h>
#import <stdlib.h>
#import <string.h>
#import <sys/time.h>
#import <time.h>
#import <unistd.h>

#define WRAITH_LOG_PATH_MAX 1024

static NSString *WraithGPUModelString = nil;
static unsigned long long WraithRAMBytes = 0;
static char WraithHardwareLogPath[WRAITH_LOG_PATH_MAX];
static int WraithLoggedGPU = 0;
static int WraithLoggedNSMemory = 0;
static Class WraithSwizzledClasses[8];
static int WraithSwizzledClassCount = 0;

static void WraithHardwareLog(const char *fmt, ...)
{
    if (WraithHardwareLogPath[0] != '/') return;

    char ts[32];
    time_t now = time(NULL);
    struct tm tmv;
    gmtime_r(&now, &tmv);
    strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", &tmv);

    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    char line[768];
    int n = snprintf(line, sizeof(line), "%s pid=%d %s\n", ts, (int)getpid(), msg);
    if (n <= 0) return;
    if ((size_t)n >= sizeof(line)) n = (int)sizeof(line) - 1;

    int fd = open(WraithHardwareLogPath, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd >= 0) {
        ssize_t ignored = write(fd, line, (size_t)n);
        (void)ignored;
        close(fd);
    }
}

static NSString *WraithGPUName(id self, SEL _cmd)
{
    (void)self;
    (void)_cmd;
    if (__atomic_exchange_n(&WraithLoggedGPU, 1, __ATOMIC_RELAXED) == 0) {
        WraithHardwareLog("event=hit kind=gpuName value=%s", WraithGPUModelString.UTF8String);
    }
    return WraithGPUModelString;
}

static void WraithSwizzleDeviceClass(Class cls)
{
    if (!cls) return;
    for (int i = 0; i < WraithSwizzledClassCount; i++) {
        if (WraithSwizzledClasses[i] == cls) return;
    }
    Method method = class_getInstanceMethod(cls, @selector(name));
    if (method == NULL) return;
    method_setImplementation(method, (IMP)WraithGPUName);
    if (WraithSwizzledClassCount < 8) {
        WraithSwizzledClasses[WraithSwizzledClassCount++] = cls;
    }
}

static unsigned long long WraithPhysicalMemory(id self, SEL _cmd)
{
    (void)self;
    (void)_cmd;
    if (__atomic_exchange_n(&WraithLoggedNSMemory, 1, __ATOMIC_RELAXED) == 0) {
        WraithHardwareLog("event=hit kind=physicalMemory value=%llu", WraithRAMBytes);
    }
    return WraithRAMBytes;
}

void WraithHookGPUDevice(void *device)
{
    if (WraithGPUModelString.length == 0 || device == NULL) return;
    WraithSwizzleDeviceClass(object_getClass((__bridge id)device));
}

void WraithHookGPUDeviceList(void *devices)
{
    if (WraithGPUModelString.length == 0 || devices == NULL) return;
    NSArray *list = (__bridge NSArray *)devices;
    for (id device in list) {
        WraithHookGPUDevice((__bridge void *)device);
    }
}

static void WraithSwizzlePhysicalMemory(Class cls)
{
    if (cls == Nil) return;
    Method method = class_getInstanceMethod(cls, @selector(physicalMemory));
    if (method != NULL) {
        method_setImplementation(method, (IMP)WraithPhysicalMemory);
    }
}

__attribute__((constructor))
static void WraithInstallHardwareSpoof(void)
{
    const char *logPath = getenv("WRAITH_LOG");
    if (logPath != NULL && logPath[0] != '\0') {
        snprintf(WraithHardwareLogPath, sizeof(WraithHardwareLogPath), "%s", logPath);
    }

    const char *gpuEnvironment = getenv("WRAITH_GPU_MODEL");
    if (gpuEnvironment != NULL && gpuEnvironment[0] != '\0') {
        WraithGPUModelString = [NSString stringWithUTF8String:gpuEnvironment];
    }

    const char *ramEnvironment = getenv("WRAITH_RAM_BYTES");
    if (ramEnvironment != NULL && ramEnvironment[0] != '\0') {
        WraithRAMBytes = strtoull(ramEnvironment, NULL, 10);
    }

    if (WraithGPUModelString.length > 0) {
        @autoreleasepool {
            id<MTLDevice> defaultDevice = MTLCreateSystemDefaultDevice();
            if (defaultDevice != nil) {
                WraithSwizzleDeviceClass(object_getClass(defaultDevice));
            }
            NSArray<id<MTLDevice>> *devices = MTLCopyAllDevices();
            for (id<MTLDevice> device in devices) {
                WraithSwizzleDeviceClass(object_getClass(device));
            }
        }
    }

    if (WraithRAMBytes > 0) {
        WraithSwizzlePhysicalMemory([NSProcessInfo class]);
        WraithSwizzlePhysicalMemory(object_getClass([NSProcessInfo processInfo]));
    }
}
