#include "catalog.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "../shared/wraith_logic.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>

extern "C" void wraith_random_bytes(uint8_t *out, size_t len)
{
    if (BCryptGenRandom(nullptr, out, (ULONG)len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0) return;
    /* fall back to the process seed, never leave buffers zeroed */
    for (size_t i = 0; i < len; i++) {
        out[i] = (uint8_t)(rand() & 0xFF);
    }
}

namespace wraith {
namespace catalog {

static const std::vector<CompanyPreset> kCpuPresets = {
    {"AMD", "AMD", {"AMD Ryzen 5 7600X", "AMD Ryzen 7 7800X3D", "AMD Ryzen 7 9700X", "AMD Ryzen 9 7950X", "AMD Ryzen 9 9950X", "AMD Ryzen 9 9950X3D"}},
    {"Intel", "Intel", {"Intel(R) Core(TM) i5-14600K", "Intel(R) Core(TM) i7-14700K", "Intel(R) Core(TM) i9-14900K", "Intel(R) Core(TM) Ultra 7 265K", "Intel(R) Core(TM) Ultra 9 285K", "Intel(R) Xeon(R) W-3245"}},
};

static const std::vector<CompanyPreset> kGpuPresets = {
    {"NVIDIA", "NVIDIA", {"NVIDIA GeForce RTX 5090", "NVIDIA GeForce RTX 5080", "NVIDIA GeForce RTX 5070 Ti", "NVIDIA GeForce RTX 4090", "NVIDIA GeForce RTX 4080 SUPER", "NVIDIA GeForce RTX 4070 Ti", "NVIDIA RTX 6000 Ada Generation"}},
    {"AMD", "AMD", {"AMD Radeon RX 7900 XTX", "AMD Radeon RX 7900 XT", "AMD Radeon RX 7800 XT", "AMD Radeon RX 9070 XT", "AMD Radeon Pro W7900"}},
    {"Intel", "Intel", {"Intel(R) Arc(TM) A770 Graphics", "Intel(R) Arc(TM) B580 Graphics", "Intel(R) Iris(TM) Xe Graphics"}},
};

static const std::vector<CompanyPreset> kRamPresets = {
    {"Samsung", "Samsung", {"DDR5-5600 16GB", "DDR5-5600 32GB", "DDR5-6000 32GB"}},
    {"Micron", "Micron", {"DDR5-4800 16GB", "DDR5-5200 32GB", "DDR5-5600 32GB"}},
    {"SK hynix", "SK hynix", {"DDR5-5600 16GB", "DDR5-5600 32GB", "DDR5-6400 32GB"}},
    {"Corsair", "Corsair", {"Vengeance DDR5-6000 32GB", "Vengeance DDR5-6400 32GB", "Dominator Titanium DDR5-6600 32GB"}},
    {"Kingston", "Kingston", {"FURY Beast DDR5-6000 32GB", "FURY Renegade DDR5-6400 32GB"}},
    {"Crucial", "Crucial", {"Pro DDR5-5600 32GB", "Pro DDR5-6000 32GB"}},
    {"G.Skill", "G.Skill", {"Trident Z5 RGB DDR5-6400 32GB", "Ripjaws S5 DDR5-6000 32GB"}},
};

static const std::vector<CompanyPreset> kSsdPresets = {
    {"Samsung", "Samsung", {"Samsung SSD 990 PRO 2TB", "Samsung SSD 990 PRO 4TB", "Samsung SSD 990 EVO Plus 1TB", "Samsung SSD 9100 PRO 2TB"}},
    {"Western Digital", "Western Digital", {"WD_BLACK SN850X 2TB", "WD_BLACK SN7100 1TB", "WD Blue SN5000 4TB"}},
    {"Crucial", "Crucial", {"Crucial T705 2TB", "Crucial P5 Plus 1TB", "Crucial T500 2TB"}},
    {"Kingston", "Kingston", {"Kingston FURY Renegade 2TB", "Kingston KC3000 1TB"}},
    {"SK hynix", "SK hynix", {"SK hynix Platinum P41 2TB", "SK hynix Gold P31 1TB"}},
    {"Seagate", "Seagate", {"FireCuda 540 2TB", "BarraCuda Q5 1TB"}},
};

static const std::vector<CompanyPreset> kBatteryPresets = {
    {"Simplo", "Simplo", {"Simplo Li-ion Battery"}},
    {"Dynapack", "Dynapack", {"Dynapack Li-ion Battery"}},
    {"Sunwoda", "Sunwoda", {"Sunwoda Li-ion Battery"}},
    {"Desay", "Desay", {"Desay Li-ion Battery"}},
    {"LG", "LG", {"LG Li-ion Battery"}},
    {"Panasonic", "Panasonic", {"Panasonic Li-ion Battery"}},
    {"Samsung", "Samsung", {"Samsung Li-ion Battery"}},
    {"BYD", "BYD", {"BYD Li-ion Battery"}},
};

static const std::vector<SystemPreset> kSystemPresets = {
    {"ASUSTeK COMPUTER INC.", {"ROG STRIX B650E-F GAMING WIFI", "TUF GAMING B650-PLUS WIFI", "PRIME Z790-P WIFI", "ROG STRIX Z790-A GAMING WIFI II", "ProArt X670E-CREATOR WIFI"}},
    {"Micro-Star International Co., Ltd.", {"MAG B650 TOMAHAWK WIFI (MS-7E26)", "MPG Z790 CARBON WIFI (MS-7D89)", "PRO B760M-A WIFI (MS-7D99)", "MEG X670E ACE (MS-7D69)"}},
    {"Gigabyte Technology Co., Ltd.", {"B650 AORUS ELITE AX", "Z790 AORUS MASTER", "B760M DS3H AX", "X670E AORUS MASTER"}},
    {"ASRock", {"B650M Pro RS WiFi", "Z790 Steel Legend WiFi", "X670E Taichi"}},
    {"Dell Inc.", {"OptiPlex 7010", "XPS 8960", "Precision 3680 Tower"}},
    {"HP", {"OMEN by HP 45L Gaming Desktop GT22-1xxx", "HP EliteDesk 800 G9 SFF"}},
    {"Lenovo", {"Legion Tower 7i Gen 8", "ThinkCentre M90t Gen 4"}},
};

static const std::vector<std::string> kRamSizes = {"16", "32", "32", "64"};

const std::vector<CompanyPreset> &presets(HardwareKind kind)
{
    switch (kind) {
    case HardwareKind::Cpu: return kCpuPresets;
    case HardwareKind::Gpu: return kGpuPresets;
    case HardwareKind::Ram: return kRamPresets;
    case HardwareKind::Ssd: return kSsdPresets;
    case HardwareKind::Battery: return kBatteryPresets;
    }
    return kCpuPresets;
}

const std::vector<SystemPreset> &systemPresets() { return kSystemPresets; }

const CompanyPreset *presetFor(HardwareKind kind, const std::string &company)
{
    for (const auto &p : presets(kind)) {
        if (!_stricmp(p.company.c_str(), company.c_str())) return &p;
    }
    return nullptr;
}

std::string brandString(const std::string &company, const std::string &model)
{
    std::string c = company, m = model;
    while (!c.empty() && c.front() == ' ') c.erase(c.begin());
    while (!c.empty() && c.back() == ' ') c.pop_back();
    while (!m.empty() && m.front() == ' ') m.erase(m.begin());
    while (!m.empty() && m.back() == ' ') m.pop_back();
    if (m.empty()) return c;
    if (c.empty()) return m;
    if (m.size() >= c.size()) {
        std::string prefix = m.substr(0, c.size());
        if (!_stricmp(prefix.c_str(), c.c_str())) return m;
    }
    return c + " " + m;
}

static uint32_t nextRand()
{
    uint8_t b[4];
    wraith_random_bytes(b, 4);
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

std::string componentSerial(HardwareKind kind)
{
    char buf[32];
    if (kind == HardwareKind::Cpu) {
        if (!wraith_gen_processor_id(buf)) return "";
        return buf;
    }
    if (!wraith_gen_serial(buf, 16)) return "";
    return buf;
}

std::string biosVersionFor(const std::string &manufacturer)
{
    uint32_t r = nextRand();
    char buf[32];
    if (manufacturer.find("ASUSTeK") != std::string::npos) {
        std::snprintf(buf, sizeof(buf), "%u%03u", 2 + (r % 2), r % 1000);
        return buf;
    }
    if (manufacturer.find("Micro-Star") != std::string::npos) {
        std::snprintf(buf, sizeof(buf), "1.%c%u", (char)('A' + (r % 6)), r % 10);
        return buf;
    }
    if (manufacturer.find("Gigabyte") != std::string::npos) {
        std::snprintf(buf, sizeof(buf), "F%u%u", 1 + (r % 6), r % 10);
        return buf;
    }
    if (manufacturer.find("ASRock") != std::string::npos) {
        std::snprintf(buf, sizeof(buf), "%u.%02u", 1 + (r % 4), r % 50);
        return buf;
    }
    if (manufacturer.find("Dell") != std::string::npos) {
        std::snprintf(buf, sizeof(buf), "1.%u.%u", 5 + (r % 15), r % 10);
        return buf;
    }
    if (manufacturer.find("HP") != std::string::npos) {
        std::snprintf(buf, sizeof(buf), "U%u%u", 40 + (r % 20), r % 10);
        return buf;
    }
    if (manufacturer.find("Lenovo") != std::string::npos) {
        std::snprintf(buf, sizeof(buf), "M1%c%c%u", (char)('A' + (r % 26)), (char)('A' + ((r >> 4) % 26)), r % 10);
        return buf;
    }
    std::snprintf(buf, sizeof(buf), "%u%03u", 2 + (r % 3), r % 1000);
    return buf;
}

std::string isoNow()
{
    SYSTEMTIME st;
    GetSystemTime(&st);
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%04u-%02u-%02uT%02u:%02u:%02uZ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
                  st.wSecond);
    return buf;
}

static std::string genUuid()
{
    char buf[40];
    wraith_gen_uuid(buf);
    return buf;
}

static std::string genMac()
{
    char buf[20];
    wraith_gen_mac(buf);
    return buf;
}

static std::string genSerial()
{
    char buf[20];
    wraith_gen_serial(buf, sizeof(buf));
    return buf;
}

static std::string genHostname()
{
    char buf[64];
    wraith_gen_hostname("DESKTOP", buf, sizeof(buf));
    return buf;
}

static std::string genBiosDate()
{
    char buf[20];
    wraith_gen_bios_date(buf);
    return buf;
}

static void fillPart(HardwarePart *part, HardwareKind kind, const CompanyPreset &preset)
{
    part->company = preset.company;
    part->model = preset.models.empty() ? std::string() : preset.models[nextRand() % preset.models.size()];
    part->serial = componentSerial(kind);
}

Identity newIdentity()
{
    Identity id;
    id.id = genUuid();
    id.createdAt = isoNow();
    id.machineGuid = genUuid();
    id.serialNumber = genSerial();
    id.macAddress = genMac();
    id.hostname = genHostname();

    const SystemPreset &sys = kSystemPresets[nextRand() % kSystemPresets.size()];
    id.systemManufacturer = sys.manufacturer;
    id.systemModel = sys.models[nextRand() % sys.models.size()];
    id.boardSerial = genSerial();
    id.biosVersion = biosVersionFor(sys.manufacturer);
    id.biosDate = genBiosDate();

    fillPart(&id.cpu, HardwareKind::Cpu, kCpuPresets[nextRand() % kCpuPresets.size()]);
    fillPart(&id.gpu, HardwareKind::Gpu, kGpuPresets[nextRand() % kGpuPresets.size()]);
    {
        const CompanyPreset &ram = kRamPresets[nextRand() % kRamPresets.size()];
        fillPart(&id.ram, HardwareKind::Ram, ram);
        /* keep the model's size suffix and the RAM size field consistent */
        id.ramSizeGB = atoi(kRamSizes[nextRand() % kRamSizes.size()].c_str());
        std::string sizeSuffix = std::to_string(id.ramSizeGB) + "GB";
        size_t pos = id.ram.model.rfind("GB");
        if (pos != std::string::npos) {
            id.ram.model = id.ram.model.substr(0, pos) + sizeSuffix;
        }
    }
    fillPart(&id.ssd, HardwareKind::Ssd, kSsdPresets[nextRand() % kSsdPresets.size()]);
    fillPart(&id.battery, HardwareKind::Battery, kBatteryPresets[nextRand() % kBatteryPresets.size()]);
    return id;
}

Identity reroll(const Identity &identity)
{
    Identity out = identity;
    out.id = genUuid();
    out.createdAt = isoNow();
    out.machineGuid = genUuid();
    out.serialNumber = genSerial();
    out.macAddress = genMac();
    out.hostname = genHostname();
    out.boardSerial = genSerial();
    out.biosVersion = biosVersionFor(out.systemManufacturer);
    out.biosDate = genBiosDate();
    out.cpu.serial = componentSerial(HardwareKind::Cpu);
    out.gpu.serial = componentSerial(HardwareKind::Gpu);
    out.ram.serial = componentSerial(HardwareKind::Ram);
    out.ssd.serial = componentSerial(HardwareKind::Ssd);
    out.battery.serial = componentSerial(HardwareKind::Battery);
    return out;
}

static std::string trim(const std::string &s)
{
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) b++;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) e--;
    return s.substr(b, e - b);
}

static std::string trimLower(const std::string &s)
{
    std::string t = trim(s);
    for (char &c : t) {
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    }
    return t;
}

Identity normalized(const Identity &identity)
{
    Identity out = identity;
    out.id = trim(out.id);
    out.serialNumber = trim(out.serialNumber);
    out.machineGuid = trim(out.machineGuid);
    out.macAddress = trimLower(out.macAddress);
    out.hostname = trim(out.hostname);
    out.systemManufacturer = trim(out.systemManufacturer);
    out.systemModel = trim(out.systemModel);
    out.boardSerial = trim(out.boardSerial);
    out.biosVersion = trim(out.biosVersion);
    out.biosDate = trim(out.biosDate);
    out.cpu.company = trim(out.cpu.company);
    out.cpu.model = trim(out.cpu.model);
    out.cpu.serial = trim(out.cpu.serial);
    out.gpu.company = trim(out.gpu.company);
    out.gpu.model = trim(out.gpu.model);
    out.gpu.serial = trim(out.gpu.serial);
    out.ram.company = trim(out.ram.company);
    out.ram.model = trim(out.ram.model);
    out.ram.serial = trim(out.ram.serial);
    out.ssd.company = trim(out.ssd.company);
    out.ssd.model = trim(out.ssd.model);
    out.ssd.serial = trim(out.ssd.serial);
    out.battery.company = trim(out.battery.company);
    out.battery.model = trim(out.battery.model);
    out.battery.serial = trim(out.battery.serial);
    return out;
}

static bool validProcessorId(const std::string &v)
{
    if (v.size() != 16) return false;
    for (char c : v) {
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

static bool validBiosVersion(const std::string &v)
{
    if (v.empty() || v.size() > 16) return false;
    for (char c : v) {
        if (c <= 0x20 || c > 0x7E) return false;
    }
    return true;
}

std::string firstError(const Identity &identity, bool advanced, bool hasBattery)
{
    Identity v = normalized(identity);
    if (!wraith_valid_uuid(v.machineGuid.c_str())) {
        return "Machine GUID must be a UUID like 9F3C2B7A-5D41-4E86-B0A2-7C1D5E9F4A63.";
    }
    if (!wraith_valid_serial(v.serialNumber.c_str())) return "Serial Number must be 4-32 letters or numbers.";
    if (v.macAddress.size() != 17 || !wraith_valid_mac(v.macAddress.c_str())) {
        return "MAC Address must be 6 hex pairs, like 3a:7f:22:19:c4:8b.";
    }
    if (!wraith_valid_hostname(v.hostname.c_str())) {
        return "Hostname can only use letters, numbers and dashes (max 63 characters).";
    }
    if (!wraith_valid_company(v.systemManufacturer.c_str())) {
        return "System Manufacturer can't be empty (max 47 characters).";
    }
    if (!wraith_valid_model(v.systemModel.c_str())) return "System Model can't be empty (max 63 characters).";
    if (!wraith_valid_serial(v.boardSerial.c_str())) return "Board Serial Number must be 4-32 letters or numbers.";
    if (!validBiosVersion(v.biosVersion)) return "BIOS Version must be 1-16 characters without spaces.";
    if (!wraith_valid_bios_date(v.biosDate.c_str())) return "BIOS Date must look like MM/DD/YYYY.";
    if (!validProcessorId(v.cpu.serial)) return "CPU Serial Number must be the 16 hex character Processor ID.";
    for (HardwareKind kind : {HardwareKind::Cpu, HardwareKind::Gpu, HardwareKind::Ram, HardwareKind::Ssd, HardwareKind::Battery}) {
        if (kind == HardwareKind::Battery && !hasBattery) continue;
        const HardwarePart &part = kind == HardwareKind::Cpu ? v.cpu
                                 : kind == HardwareKind::Gpu ? v.gpu
                                 : kind == HardwareKind::Ram ? v.ram
                                 : kind == HardwareKind::Ssd ? v.ssd
                                                             : v.battery;
        const char *title = hardwareKindTitle(kind);
        if (!wraith_valid_serial(part.serial.c_str())) {
            return std::string(title) + " Serial Number can't be empty or contain spaces (max 32 characters).";
        }
        if (advanced) {
            if (!wraith_valid_company(part.company.c_str())) {
                return std::string(title) + " Company can't be empty (max 47 characters).";
            }
            if (!wraith_valid_model(part.model.c_str())) {
                return std::string(title) + " Model can't be empty (max 63 characters).";
            }
        }
    }
    if (advanced && (v.ramSizeGB < 8 || v.ramSizeGB > 256)) return "RAM Size must be between 8 and 256 GB.";
    return "";
}

}  // namespace catalog
}  // namespace wraith
