#include "machine_info.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <setupapi.h>
#include <windows.h>
#include <winioctl.h>

#include <cstdio>
#include <cstring>
#include <vector>

#include "../shared/wraith_logic.h"
#include "paths.h"
#include "registry_util.h"

namespace wraith {
namespace machineinfo {

static uint32_t rd32(const std::string &s, size_t off)
{
    if (off + 4 > s.size()) return 0;
    return (uint32_t)(unsigned char)s[off] | ((uint32_t)(unsigned char)s[off + 1] << 8) |
           ((uint32_t)(unsigned char)s[off + 2] << 16) | ((uint32_t)(unsigned char)s[off + 3] << 24);
}

bool readSmbiosFirmwareTable(SmbiosBlob *out)
{
    if (!out) return false;
    UINT size = GetSystemFirmwareTable('RSMB', 0, nullptr, 0);
    if (size < 8 + 0x30 || size > 1024 * 1024) return false;
    std::string buf(size, '\0');
    UINT got = GetSystemFirmwareTable('RSMB', 0, &buf[0], size);
    if (got < 8 + 0x30) return false;
    buf.resize(got);
    uint32_t tableLen = rd32(buf, 4);
    if (tableLen < 0x30 || 8 + (size_t)tableLen > buf.size()) return false;
    if (!wraith_smbios_validate((const uint8_t *)buf.data() + 8, tableLen, nullptr, 0)) return false;
    out->bytes = buf;
    out->tableOffset = 8;
    return true;
}

bool readSmbiosRegistryCache(SmbiosBlob *out)
{
    if (!out) return false;
    std::string blob;
    if (!reg::readBinary(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\mssmbios\\Data", L"SMBiosData",
                         &blob)) {
        return false;
    }
    if (blob.size() > 8 + 0x30) {
        uint32_t tableLen = rd32(blob, 4);
        if (tableLen >= 0x30 && 8 + (size_t)tableLen <= blob.size() &&
            wraith_smbios_validate((const uint8_t *)blob.data() + 8, tableLen, nullptr, 0)) {
            out->bytes = blob;
            out->tableOffset = 8;
            return true;
        }
    }
    if (blob.size() > 0x30 &&
        wraith_smbios_validate((const uint8_t *)blob.data(), blob.size(), nullptr, 0)) {
        out->bytes = blob;
        out->tableOffset = 0;
        return true;
    }
    return false;
}

bool readSmbiosTable(SmbiosBlob *out, int *sourceOut)
{
    if (sourceOut) *sourceOut = 0;
    if (readSmbiosFirmwareTable(out)) {
        if (sourceOut) *sourceOut = 2;
        return true;
    }
    if (readSmbiosRegistryCache(out)) {
        if (sourceOut) *sourceOut = 1;
        return true;
    }
    return false;
}

static size_t smbiosTableLength(const SmbiosBlob &blob)
{
    if (blob.tableOffset == 8) {
        uint32_t declared = rd32(blob.bytes, 4);
        if (declared > 0 && blob.tableOffset + declared <= blob.bytes.size()) return declared;
    }
    return blob.bytes.size() - blob.tableOffset;
}

static std::string uuidFromBytes(const uint8_t guid[16])
{
    char hex[33];
    wraith_bytes_to_hex(guid, 16, hex);
    std::string s;
    for (int i = 0; i < 32; i++) {
        if (i == 8 || i == 12 || i == 16 || i == 20) s.push_back('-');
        s.push_back(hex[i]);
    }
    return s;
}

static std::string readSmbString(const uint8_t *table, size_t len, uint8_t type, size_t off)
{
    char buf[96];
    if (!wraith_smbios_read_string(table, len, type, off, buf, sizeof(buf))) return std::string();
    std::string s = buf;
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
}

static bool isVirtualAdapter(const std::string &desc)
{
    static const char *keywords[] = {"Virtual", "Hyper-V", "VMware", "VirtualBox", "Loopback", "TAP-", "TAP ", "VPN",
                                     "Bluetooth", "WAN Miniport", "Pseudo", "Kernel Debug", "Npcap", "Wintun",
                                     "OpenVPN", "ZeroTier", "Tailscale", "Meta", "Microsoft KM-TEST"};
    for (const char *k : keywords) {
        if (desc.find(k) != std::string::npos) return true;
    }
    return false;
}

static std::vector<AdapterInfo> enumerateAdapters()
{
    std::vector<AdapterInfo> out;
    ULONG size = 16000;
    std::vector<unsigned char> buffer;
    PIP_ADAPTER_ADDRESSES addrs = nullptr;
    for (int attempt = 0; attempt < 3; attempt++) {
        buffer.assign(size, 0);
        addrs = (PIP_ADAPTER_ADDRESSES)buffer.data();
        ULONG rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                                      GAA_FLAG_SKIP_DNS_SERVER,
                                        nullptr, addrs, &size);
        if (rc == ERROR_SUCCESS) break;
        if (rc != ERROR_BUFFER_OVERFLOW) return out;
        addrs = nullptr;
    }
    if (!addrs) return out;

    /* Map "NetCfgInstanceId" -> class registry key once. */
    const std::wstring nicClass = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e972-e325-11ce-bfc1-08002be10318}";
    std::vector<std::pair<std::string, std::string>> guidToKey;
    for (const auto &sub : reg::enumSubKeys(HKEY_LOCAL_MACHINE, nicClass)) {
        std::string id;
        if (reg::readString(HKEY_LOCAL_MACHINE, nicClass + L"\\" + sub, L"NetCfgInstanceId", &id)) {
            guidToKey.emplace_back(id, paths::narrow(nicClass) + "\\" + paths::narrow(sub));
        }
    }

    for (PIP_ADAPTER_ADDRESSES a = addrs; a; a = a->Next) {
        AdapterInfo info;
        info.name = a->FriendlyName ? paths::narrow(a->FriendlyName) : std::string();
        info.description = a->Description ? paths::narrow(a->Description) : std::string();
        info.connected = a->OperStatus == IfOperStatusUp;
        if (a->PhysicalAddressLength == 6) {
            char mac[20];
            wraith_format_mac(a->PhysicalAddress, mac);
            info.mac = mac;
        }
        info.guid = a->AdapterName ? a->AdapterName : "";
        info.physical = !isVirtualAdapter(info.description) && !info.mac.empty() && info.mac != "00:00:00:00:00:00" &&
                        (a->IfType == IF_TYPE_ETHERNET_CSMACD || a->IfType == IF_TYPE_IEEE80211);
        for (const auto &kv : guidToKey) {
            if (_stricmp(kv.first.c_str(), info.guid.c_str()) == 0) {
                info.registryKey = kv.second;
                break;
            }
        }
        if (!info.mac.empty()) out.push_back(info);
    }
    /* physical, connected adapters first */
    for (size_t i = 0; i < out.size(); i++) {
        for (size_t j = i + 1; j < out.size(); j++) {
            int si = (out[i].physical ? 2 : 0) + (out[i].connected ? 1 : 0);
            int sj = (out[j].physical ? 2 : 0) + (out[j].connected ? 1 : 0);
            if (sj > si) std::swap(out[i], out[j]);
        }
    }
    return out;
}

static std::vector<DiskInfo> enumerateDisks()
{
    std::vector<DiskInfo> disks;
    for (int i = 0; i < 16; i++) {
        wchar_t path[64];
        swprintf(path, 64, L"\\\\.\\PhysicalDrive%d", i);
        HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        DiskInfo info;
        info.index = i;
        {
            std::vector<unsigned char> query(sizeof(STORAGE_PROPERTY_QUERY) + 1024, 0);
            PSTORAGE_PROPERTY_QUERY q = (PSTORAGE_PROPERTY_QUERY)query.data();
            q->PropertyId = StorageDeviceProperty;
            q->QueryType = PropertyStandardQuery;
            DWORD returned = 0;
            if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, q, sizeof(STORAGE_PROPERTY_QUERY), query.data(),
                                (DWORD)query.size(), &returned, nullptr) &&
                returned >= sizeof(STORAGE_DEVICE_DESCRIPTOR)) {
                PSTORAGE_DEVICE_DESCRIPTOR d = (PSTORAGE_DEVICE_DESCRIPTOR)query.data();
                if (d->SerialNumberOffset && d->SerialNumberOffset < returned) {
                    info.serial = (const char *)query.data() + d->SerialNumberOffset;
                    while (!info.serial.empty() && info.serial.back() == ' ') info.serial.pop_back();
                }
                if (d->ProductIdOffset && d->ProductIdOffset < returned) {
                    info.model = (const char *)query.data() + d->ProductIdOffset;
                    while (!info.model.empty() && info.model.back() == ' ') info.model.pop_back();
                }
            }
        }
        {
            unsigned char geom[sizeof(DISK_GEOMETRY_EX) + 32];
            DWORD returned = 0;
            if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, geom, sizeof(geom), &returned,
                                nullptr) &&
                returned >= sizeof(DISK_GEOMETRY_EX)) {
                DISK_GEOMETRY_EX *g = (DISK_GEOMETRY_EX *)geom;
                double gb = (double)g->DiskSize.QuadPart / (1024.0 * 1024.0 * 1024.0);
                char buf[32];
                if (gb >= 1000.0) std::snprintf(buf, sizeof(buf), "%.1f TB", gb / 1024.0);
                else std::snprintf(buf, sizeof(buf), "%.0f GB", gb);
                info.size = buf;
            }
        }
        CloseHandle(h);
        disks.push_back(info);
    }
    return disks;
}

std::string windowsVersionString()
{
    typedef LONG(WINAPI * RtlGetVersionFn)(OSVERSIONINFOW *);
    OSVERSIONINFOW vi;
    ZeroMemory(&vi, sizeof(vi));
    vi.dwOSVersionInfoSize = sizeof(vi);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    RtlGetVersionFn fn = ntdll ? (RtlGetVersionFn)GetProcAddress(ntdll, "RtlGetVersion") : nullptr;
    if (fn && fn(&vi) == 0) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "Windows %lu.%lu.%lu", vi.dwMajorVersion, vi.dwMinorVersion, vi.dwBuildNumber);
        return buf;
    }
    return "Windows";
}

static std::string buildString()
{
    std::string v = windowsVersionString();
    size_t dot = v.find_last_of('.');
    return dot == std::string::npos ? std::string() : v.substr(dot + 1);
}

std::string systemBootId()
{
    ULONGLONG up = GetTickCount64();
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULONGLONG now = ((ULONGLONG)ft.dwHighDateTime << 32 | ft.dwLowDateTime) / 10000000ULL; /* seconds since 1601 */
    ULONGLONG boot = now > up / 1000ULL ? now - up / 1000ULL : 0;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%llu", (unsigned long long)boot);
    return buf;
}

std::string lastBootTimeIso()
{
    std::string boot = systemBootId();
    unsigned long long secs = strtoull(boot.c_str(), nullptr, 10);
    if (secs < 11644473600ULL) return std::string();
    unsigned long long epoch = secs - 11644473600ULL;
    time_t t = (time_t)epoch;
    struct tm g;
    gmtime_s(&g, &t);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ", g.tm_year + 1900, g.tm_mon + 1, g.tm_mday, g.tm_hour,
                  g.tm_min, g.tm_sec);
    return buf;
}

static bool detectBattery()
{
    SYSTEM_POWER_STATUS sp;
    ZeroMemory(&sp, sizeof(sp));
    if (GetSystemPowerStatus(&sp) && sp.BatteryFlag != 128 && sp.BatteryFlag != 255 && sp.BatteryFlag != 0) return true;
    static const GUID kBatteryClass = {0x72631e54,
                                       0x78a4,
                                       0x11d0,
                                       {0xbc, 0xf7, 0x00, 0xaa, 0x00, 0xb7, 0xb3, 0x2a}};
    HDEVINFO devs = SetupDiGetClassDevsW(&kBatteryClass, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devs == INVALID_HANDLE_VALUE) return false;
    SP_DEVICE_INTERFACE_DATA iface;
    iface.cbSize = sizeof(iface);
    bool found = SetupDiEnumDeviceInterfaces(devs, nullptr, &kBatteryClass, 0, &iface) != FALSE;
    SetupDiDestroyDeviceInfoList(devs);
    return found;
}

RealMachineInfo probe()
{
    RealMachineInfo info;
    char tmp[128];

    info.hasBattery = detectBattery();

    reg::readString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid", &info.machineGuid);

    {
        wchar_t name[256];
        DWORD n = 256;
        if (GetComputerNameExW(ComputerNamePhysicalDnsHostname, name, &n)) {
            info.hostname = paths::narrow(std::wstring(name, n));
        }
    }

    info.windowsBuild = buildString();

    {
        SmbiosBlob blob;
        int source = 0;
        if (readSmbiosTable(&blob, &source)) {
            size_t len = smbiosTableLength(blob);
            const uint8_t *t = (const uint8_t *)blob.bytes.data() + blob.tableOffset;
            info.smbiosSource = source;
            info.smbiosValid = true;
            info.systemManufacturer = readSmbString(t, len, 1, 0x04);
            info.systemModel = readSmbString(t, len, 1, 0x05);
            info.systemSerial = readSmbString(t, len, 1, 0x07);
            uint8_t uuid[16];
            if (wraith_smbios_read_bytes(t, len, 1, 0x08, uuid, 16)) {
                uint8_t guid[16];
                wraith_uuid_from_smbios(uuid, guid);
                info.systemUuid = uuidFromBytes(guid);
            }
            info.boardManufacturer = readSmbString(t, len, 2, 0x04);
            info.boardProduct = readSmbString(t, len, 2, 0x05);
            info.boardSerial = readSmbString(t, len, 2, 0x07);
            info.biosVendor = readSmbString(t, len, 0, 0x04);
            info.biosVersion = readSmbString(t, len, 0, 0x05);
            info.biosDate = readSmbString(t, len, 0, 0x08);
            info.cpuManufacturer = readSmbString(t, len, 4, 0x07);
            info.cpuName = readSmbString(t, len, 4, 0x10);
            uint8_t cpuId[8];
            if (wraith_smbios_read_bytes(t, len, 4, 0x08, cpuId, 8)) {
                wraith_bytes_to_hex(cpuId, 8, tmp);
                info.cpuId = tmp;
            }
            info.ramManufacturer = readSmbString(t, len, 17, 0x17);
            info.ramSerial = readSmbString(t, len, 17, 0x18);
            info.ramPart = readSmbString(t, len, 17, 0x1A);
        }
    }

    if (info.cpuName.empty()) {
        std::string regName;
        if (reg::readString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                            L"ProcessorNameString", &regName)) {
            info.cpuName = regName;
        }
    }

    {
        const std::wstring displayClass =
            L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}";
        for (const auto &sub : reg::enumSubKeys(HKEY_LOCAL_MACHINE, displayClass)) {
            std::string desc;
            if (reg::readString(HKEY_LOCAL_MACHINE, displayClass + L"\\" + sub, L"DriverDesc", &desc) &&
                info.gpuName.empty()) {
                info.gpuName = desc;
            }
        }
    }

    {
        MEMORYSTATUSEX ms;
        ms.dwLength = sizeof(ms);
        if (GlobalMemoryStatusEx(&ms)) {
            info.ramGB = (int)(ms.ullTotalPhys / (1024ull * 1024ull * 1024ull));
        }
    }

    info.adapters = enumerateAdapters();
    for (const auto &a : info.adapters) {
        if (a.physical && a.connected && !a.mac.empty()) {
            info.primaryMac = a.mac;
            info.primaryAdapter = a.name.empty() ? a.description : a.name;
            break;
        }
    }
    if (info.primaryMac.empty() && !info.adapters.empty()) {
        info.primaryMac = info.adapters.front().mac;
        info.primaryAdapter = info.adapters.front().name;
    }

    info.disks = enumerateDisks();
    return info;
}

}  // namespace machineinfo
}  // namespace wraith
