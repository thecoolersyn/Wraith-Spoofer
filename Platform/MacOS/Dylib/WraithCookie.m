// WraithCookie.m
//
// Optional account-session injection for WraithSpoofer.dylib. When
// WRAITH_COOKIE is present in the environment (set by the Accounts tab), this
// installs an in-memory NSHTTPCookieStorage preloaded with that account's
// .ROBLOSECURITY cookie and returns it from +[NSHTTPCookieStorage
// sharedHTTPCookieStorage]. Roblox then opens its normal home screen already
// signed in as that account, without a roblox-player:// join link.

#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#import <fcntl.h>
#import <stdio.h>
#import <stdlib.h>
#import <string.h>
#import <sys/time.h>
#import <time.h>
#import <unistd.h>

static NSHTTPCookieStorage *WraithInjectedCookieStorage = nil;
static IMP WraithOriginalSharedHTTPCookieStorage = NULL;

static void WraithCookieLog(const char *message)
{
    const char *logPath = getenv("WRAITH_LOG");
    if (logPath == NULL || logPath[0] != '/') return;

    char ts[32];
    time_t now = time(NULL);
    struct tm tmv;
    gmtime_r(&now, &tmv);
    strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", &tmv);

    char line[512];
    int n = snprintf(line, sizeof(line), "%s pid=%d %s\n", ts, (int)getpid(), message);
    if (n <= 0) return;
    if ((size_t)n >= sizeof(line)) n = (int)sizeof(line) - 1;

    int fd = open(logPath, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd >= 0) {
        ssize_t ignored = write(fd, line, (size_t)n);
        (void)ignored;
        close(fd);
    }
}

static NSHTTPCookieStorage *WraithSharedHTTPCookieStorage(id self, SEL _cmd)
{
    if (WraithInjectedCookieStorage != nil) {
        return WraithInjectedCookieStorage;
    }
    if (WraithOriginalSharedHTTPCookieStorage != NULL) {
        return ((NSHTTPCookieStorage *(*)(id, SEL))WraithOriginalSharedHTTPCookieStorage)(self, _cmd);
    }
    return nil;
}

__attribute__((constructor))
static void WraithInstallCookieInjection(void)
{
    const char *processName = getprogname();
    if (processName == NULL || strcmp(processName, "RobloxPlayer") != 0) {
        return;
    }

    const char *cookieEnvironment = getenv("WRAITH_COOKIE");
    if (cookieEnvironment == NULL || cookieEnvironment[0] == '\0') {
        return;
    }

    NSString *cookieValue = [NSString stringWithUTF8String:cookieEnvironment];
    if (cookieValue.length < 20) {
        return;
    }

    @autoreleasepool {
        NSURLSessionConfiguration *configuration = [NSURLSessionConfiguration ephemeralSessionConfiguration];
        NSHTTPCookieStorage *storage = configuration.HTTPCookieStorage;
        if (storage == nil) {
            return;
        }

        NSDictionary<NSHTTPCookiePropertyKey, id> *properties = @{
            NSHTTPCookieName: @".ROBLOSECURITY",
            NSHTTPCookieValue: cookieValue,
            NSHTTPCookieDomain: @".roblox.com",
            NSHTTPCookiePath: @"/",
            NSHTTPCookieSecure: @"TRUE",
            NSHTTPCookieDiscard: @"FALSE"
        };
        NSHTTPCookie *cookie = [NSHTTPCookie cookieWithProperties:properties];
        if (cookie == nil) {
            return;
        }

        storage.cookieAcceptPolicy = NSHTTPCookieAcceptPolicyAlways;
        [storage setCookie:cookie];

        NSURL *checkURL = [NSURL URLWithString:@"https://www.roblox.com/"];
        NSArray<NSHTTPCookie *> *matching = [storage cookiesForURL:checkURL];
        BOOL present = NO;
        for (NSHTTPCookie *candidate in matching) {
            if ([candidate.name isEqualToString:@".ROBLOSECURITY"] &&
                [candidate.value isEqualToString:cookieValue]) {
                present = YES;
                break;
            }
        }
        if (!present) {
            return;
        }

        Method method = class_getClassMethod([NSHTTPCookieStorage class], @selector(sharedHTTPCookieStorage));
        if (method == NULL) {
            return;
        }

        WraithInjectedCookieStorage = storage;
        WraithOriginalSharedHTTPCookieStorage = method_setImplementation(method, (IMP)WraithSharedHTTPCookieStorage);
        WraithCookieLog("event=hit kind=cookieStorage value=injected");
    }
}
