#include "system_spoof.h"

#include <winsock2.h>
#include <windows.h>
#include <setupapi.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#include "../shared/wraith_logic.h"
#include "catalog.h"
#include "paths.h"
#include "registry_util.h"

namespace wraith {
namespace sysspoof {

static const wchar_t *kCryptoKey = L"SOFTWARE\\Microsoft\\Cryptography";
static const wchar_t *kComputerNameKey = L"SYSTEM\\CurrentControlSet\\Control\\ComputerName\\ComputerName";
static const wchar_t *kActiveComputerNameKey = L"SYSTEM\\CurrentControlSet\\Control\\ComputerName\\ActiveComputerName";
static const wchar_t *kTcpipKey = L"SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters";
static const wchar_t *kCpuKey = L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";
static const wchar_t *kDisplayClass = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}";

static std::string makeSmbiosCpuManufacturer(const std::string &company)
{
    if (_stricmp(company.c_str(), "AMD") == 0) return "Advanced Micro Devices, Inc.";
    if (_stricmp(company.c_str(), "Intel") == 0) return "Intel(R) Corporation";
    return company;
}

wraith_config buildKernelConfig(const Identity &id, const RealMachineInfo &real, bool deepDisk)
{
    wraith_config cfg;
    std::memset(&cfg, 0, sizeof(cfg));
    cfg.size = sizeof(wraith_config);
    cfg.targets = WRAITH_T_SMBIOS_ALL | WRAITH_T_DISK_HOOK | WRAITH_T_NIC_HOOK | (deepDisk ? WRAITH_T_DISK_PHYSICAL : 0);

    std::snprintf(cfg.smbios.system_manufacturer, sizeof(cfg.smbios.system_manufacturer), "%s", id.systemManufacturer.c_str());
    std::snprintf(cfg.smbios.system_product, sizeof(cfg.smbios.system_product), "%s", id.systemModel.c_str());
    std::snprintf(cfg.smbios.system_serial, sizeof(cfg.smbios.system_serial), "%s", id.serialNumber.c_str());
    std::snprintf(cfg.smbios.board_serial, sizeof(cfg.smbios.board_serial), "%s", id.boardSerial.c_str());
    std::snprintf(cfg.smbios.bios_version, sizeof(cfg.smbios.bios_version), "%s", id.biosVersion.c_str());
    std::snprintf(cfg.smbios.bios_date, sizeof(cfg.smbios.bios_date), "%s", id.biosDate.c_str());
    std::string cpuMaker = makeSmbiosCpuManufacturer(id.cpu.company);
    std::snprintf(cfg.smbios.cpu_manufacturer, sizeof(cfg.smbios.cpu_manufacturer), "%s", cpuMaker.c_str());
    std::snprintf(cfg.smbios.cpu_version, sizeof(cfg.smbios.cpu_version), "%s", id.cpu.model.c_str());
    std::snprintf(cfg.smbios.ram_manufacturer, sizeof(cfg.smbios.ram_manufacturer), "%s", id.ram.company.c_str());
    std::snprintf(cfg.smbios.ram_serial, sizeof(cfg.smbios.ram_serial), "%s", id.ram.serial.c_str());
    std::snprintf(cfg.smbios.ram_part_number, sizeof(cfg.smbios.ram_part_number), "%s", id.ram.model.c_str());
    cfg.smbios.flags = WRAITH_T_SMBIOS_ALL;

    {
        uint8_t guid[16];
        if (wraith_parse_uuid(id.machineGuid.c_str(), guid)) {
            wraith_uuid_to_smbios(guid, cfg.smbios.system_uuid);
        }
        uint8_t cpuId[8];
        if (wraith_hex_to_bytes(id.cpu.serial.c_str(), cpuId, sizeof(cpuId)) == 8) {
            std::memcpy(cfg.smbios.cpu_processor_id, cpuId, 8);
        }
    }

    std::snprintf(cfg.disk.serial, sizeof(cfg.disk.serial), "%s", id.ssd.serial.c_str());
    std::snprintf(cfg.disk.product, sizeof(cfg.disk.product), "%s", id.ssd.model.c_str());
    cfg.disk.flags = WRAITH_T_DISK_HOOK | (deepDisk ? WRAITH_T_DISK_PHYSICAL : 0);

    {
        uint8_t mac[6];
        if (wraith_parse_mac(id.macAddress.c_str(), mac)) {
            std::memcpy(cfg.nic.permanent, mac, 6);
            std::memcpy(cfg.nic.current, mac, 6);
        }
    }
    cfg.nic.flags = WRAITH_T_NIC_HOOK;
    (void)real;
    return cfg;
}

bool writeMachineGuid(const std::string &guid, std::string *oldValue, std::string *error)
{
    std::string old;
    reg::readString(HKEY_LOCAL_MACHINE, kCryptoKey, L"MachineGuid", &old);
    if (oldValue) *oldValue = old;
    if (!reg::writeString(HKEY_LOCAL_MACHINE, kCryptoKey, L"MachineGuid", guid)) {
        if (error) *error = "Could not write MachineGuid (administrator rights required).";
        return false;
    }
    return true;
}

bool writeHostname(const std::string &name, std::string *error)
{
    std::wstring wide = paths::widen(name);
    SetComputerNameExW(ComputerNamePhysicalDnsHostname, wide.c_str());
    SetComputerNameExW(ComputerNameNetBIOS, wide.c_str());
    bool ok = reg::writeString(HKEY_LOCAL_MACHINE, kComputerNameKey, L"ComputerName", name);
    reg::writeString(HKEY_LOCAL_MACHINE, kActiveComputerNameKey, L"ComputerName", name);
    reg::writeString(HKEY_LOCAL_MACHINE, kTcpipKey, L"Hostname", name);
    reg::writeString(HKEY_LOCAL_MACHINE, kTcpipKey, L"NV Hostname", name);
    if (!ok && error) *error = "Could not write the computer name (administrator rights required).";
    return ok;
}

bool writeCpuName(const std::string &name, std::string *error)
{
    if (!reg::writeString(HKEY_LOCAL_MACHINE, kCpuKey, L"ProcessorNameString", name)) {
        if (error) *error = "Could not write the processor name.";
        return false;
    }
    return true;
}

bool writeGpuName(const std::string &name, std::vector<std::pair<std::string, std::string>> *originals,
                  std::string *error)
{
    bool patched = false;
    for (const auto &sub : reg::enumSubKeys(HKEY_LOCAL_MACHINE, kDisplayClass)) {
        std::wstring key = std::wstring(kDisplayClass) + L"\\" + sub;
        std::string desc;
        if (!reg::readString(HKEY_LOCAL_MACHINE, key, L"DriverDesc", &desc)) continue;
        if (desc.find("Basic Display") != std::string::npos || desc.find("Basic Render") != std::string::npos) {
            continue;
        }
        if (originals) {
            originals->emplace_back(paths::narrow(key), desc);
        }
        if (reg::writeString(HKEY_LOCAL_MACHINE, key, L"DriverDesc", name)) {
            patched = true;
            break; /* only the primary display adapter gets the new name */
        }
    }
    if (!patched) {
        if (error) *error = "No display adapter registry key was found to rename.";
        return false;
    }
    return true;
}

bool writeNicAddress(const std::string &mac, const RealMachineInfo &real,
                     std::vector<OriginalSnapshot::NicSaved> *originals, std::string *error)
{
    static const wchar_t kNetClassKey[] =
        L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E972-E325-11CE-BFC1-08002BE10318}";
    uint8_t bytes[6];
    if (!wraith_parse_mac(mac.c_str(), bytes)) {
        if (error) *error = "The MAC address is not valid.";
        return false;
    }
    char hex[13];
    wraith_bytes_to_hex(bytes, 6, hex);
    std::string value = hex;

    /* Real 3.4.4 "spoofMac": every adapter class key that has a NetCfgInstanceId
       gets a new NetworkAddress, read back to verify the write. */
    bool patched = false;
    for (const auto &sub : reg::enumSubKeys(HKEY_LOCAL_MACHINE, kNetClassKey)) {
        std::wstring keyPath = std::wstring(kNetClassKey) + L"\\" + sub;
        std::string netCfgId, driverDesc;
        if (!reg::readString(HKEY_LOCAL_MACHINE, keyPath, L"NetCfgInstanceId", &netCfgId) || netCfgId.empty()) {
            continue;
        }
        reg::readString(HKEY_LOCAL_MACHINE, keyPath, L"DriverDesc", &driverDesc);
        std::string savedKey;
        {
            char utf8[1024];
            int n = WideCharToMultiByte(CP_UTF8, 0, keyPath.c_str(), (int)keyPath.size(), utf8, sizeof(utf8) - 1,
                                        nullptr, nullptr);
            if (n > 0) savedKey.assign(utf8, (size_t)n);
        }
        if (originals && !savedKey.empty()) {
            bool known = false;
            for (const auto &entry : *originals) {
                if (entry.key == savedKey) {
                    known = true;
                    break;
                }
            }
            if (!known) {
                OriginalSnapshot::NicSaved saved;
                saved.key = savedKey;
                std::string old;
                if (reg::readString(HKEY_LOCAL_MACHINE, keyPath, L"NetworkAddress", &old)) {
                    saved.had = true;
                    saved.value = old;
                }
                originals->push_back(saved);
            }
        }
        if (reg::writeString(HKEY_LOCAL_MACHINE, keyPath, L"NetworkAddress", value)) {
            std::string readback;
            if (reg::readString(HKEY_LOCAL_MACHINE, keyPath, L"NetworkAddress", &readback) && readback == value) {
                patched = true;
            }
        }
    }
    if (!patched) {
        if (error) *error = "No network adapter registry key accepted the MAC address.";
        return false;
    }
    (void)real;
    return true;
}

bool captureOriginals(const RealMachineInfo &real, OriginalSnapshot *snapshot)
{
    if (!snapshot) return false;
    snapshot->valid = true;
    snapshot->machineGuid = real.machineGuid;
    reg::readString(HKEY_LOCAL_MACHINE, kComputerNameKey, L"ComputerName", &snapshot->computerName);
    reg::readString(HKEY_LOCAL_MACHINE, kActiveComputerNameKey, L"ComputerName", &snapshot->activeComputerName);
    reg::readString(HKEY_LOCAL_MACHINE, kTcpipKey, L"Hostname", &snapshot->tcpipHostname);
    reg::readString(HKEY_LOCAL_MACHINE, kCpuKey, L"ProcessorNameString", &snapshot->processorName);
    snapshot->edid.clear();
    snapshot->gpuDriverDesc.clear();
    for (const auto &sub : reg::enumSubKeys(HKEY_LOCAL_MACHINE, kDisplayClass)) {
        std::wstring key = std::wstring(kDisplayClass) + L"\\" + sub;
        std::string desc;
        if (reg::readString(HKEY_LOCAL_MACHINE, key, L"DriverDesc", &desc)) {
            if (desc.find("Basic Display") != std::string::npos || desc.find("Basic Render") != std::string::npos) continue;
            snapshot->gpuDriverDesc.emplace_back(paths::narrow(key), desc);
        }
    }
    (void)real; /* adapters are enumerated from the class key again at apply time */
    return true;
}

bool restoreRegistry(const OriginalSnapshot &snapshot, std::string *error)
{
    if (!snapshot.valid) return true;
    bool ok = true;
    if (!snapshot.machineGuid.empty()) {
        ok = reg::writeString(HKEY_LOCAL_MACHINE, kCryptoKey, L"MachineGuid", snapshot.machineGuid) && ok;
    }
    if (!snapshot.computerName.empty()) {
        std::wstring wide = paths::widen(snapshot.computerName);
        SetComputerNameExW(ComputerNamePhysicalDnsHostname, wide.c_str());
        SetComputerNameExW(ComputerNameNetBIOS, wide.c_str());
        reg::writeString(HKEY_LOCAL_MACHINE, kComputerNameKey, L"ComputerName", snapshot.computerName);
        reg::writeString(HKEY_LOCAL_MACHINE, kActiveComputerNameKey, L"ComputerName", snapshot.activeComputerName.empty()
                                                                                          ? snapshot.computerName
                                                                                          : snapshot.activeComputerName);
        if (!snapshot.tcpipHostname.empty()) {
            reg::writeString(HKEY_LOCAL_MACHINE, kTcpipKey, L"Hostname", snapshot.tcpipHostname);
            reg::writeString(HKEY_LOCAL_MACHINE, kTcpipKey, L"NV Hostname", snapshot.tcpipHostname);
        }
    }
    if (!snapshot.processorName.empty()) {
        reg::writeString(HKEY_LOCAL_MACHINE, kCpuKey, L"ProcessorNameString", snapshot.processorName);
    }
    for (const auto &gpu : snapshot.gpuDriverDesc) {
        reg::writeString(HKEY_LOCAL_MACHINE, paths::widen(gpu.first), L"DriverDesc", gpu.second);
    }
    for (const auto &nic : snapshot.nicAddresses) {
        std::wstring key = paths::widen(nic.key);
        if (nic.had) {
            reg::writeString(HKEY_LOCAL_MACHINE, key, L"NetworkAddress", nic.value);
        } else {
            reg::deleteValue(HKEY_LOCAL_MACHINE, key, L"NetworkAddress");
        }
    }
    if (!ok && error) *error = "Some registry values could not be restored (administrator rights required).";
    return ok;
}

bool restartAdapter(const std::string &netCfgInstanceId)
{
    static const GUID kNetClass = {0x4d36e972,
                                   0xe325,
                                   0x11ce,
                                   {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
    if (netCfgInstanceId.empty()) return false;
    HDEVINFO devs = SetupDiGetClassDevsW(&kNetClass, nullptr, nullptr, DIGCF_PRESENT);
    if (devs == INVALID_HANDLE_VALUE) return false;
    bool restarted = false;
    SP_DEVINFO_DATA data;
    data.cbSize = sizeof(data);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(devs, i, &data); i++) {
        HKEY key = SetupDiOpenDevRegKey(devs, &data, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
        if (!key) continue;
        wchar_t id[128];
        DWORD type = 0, size = sizeof(id);
        LONG rc = RegQueryValueExW(key, L"NetCfgInstanceId", nullptr, &type, (LPBYTE)id, &size);
        RegCloseKey(key);
        if (rc != ERROR_SUCCESS) continue;
        if (_wcsicmp(id, paths::widen(netCfgInstanceId).c_str()) != 0) continue;

        SP_PROPCHANGE_PARAMS params;
        ZeroMemory(&params, sizeof(params));
        params.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
        params.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
        params.StateChange = DICS_PROPCHANGE;
        params.Scope = DICS_FLAG_GLOBAL;
        params.HwProfile = 0;
        if (SetupDiSetClassInstallParamsW(devs, &data, &params.ClassInstallHeader, sizeof(params)) &&
            SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, devs, &data)) {
            restarted = true;
        }
        break;
    }
    SetupDiDestroyDeviceInfoList(devs);
    return restarted;
}

void restartPhysicalAdapters()
{
    RealMachineInfo real = machineinfo::probe();
    for (const auto &adapter : real.adapters) {
        if (adapter.physical && !adapter.guid.empty()) {
            restartAdapter(adapter.guid);
        }
    }
}

void flushArp()
{
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    wchar_t cmd[] = L"arp.exe -d *";
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    if (CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

}  // namespace sysspoof
}  // namespace wraith
