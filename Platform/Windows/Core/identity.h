/* Wraith Spoofer for Windows — shared usermode data model. */
#pragma once

#include <string>
#include <vector>

namespace wraith {

struct HardwarePart {
    std::string company;
    std::string model;
    std::string serial;
};

/* Everything the spoofer can change about a machine's identity. */
struct Identity {
    std::string id;
    std::string createdAt;
    std::string machineGuid;
    std::string serialNumber;
    std::string macAddress;
    std::string hostname;
    std::string systemManufacturer;
    std::string systemModel;
    std::string boardSerial;
    std::string biosVersion;
    std::string biosDate;
    HardwarePart cpu;
    HardwarePart gpu;
    HardwarePart ram;
    HardwarePart ssd;
    HardwarePart battery;
    int ramSizeGB = 32;
};

enum class HardwareKind { Cpu, Gpu, Ram, Ssd, Battery };
inline const char *hardwareKindTitle(HardwareKind kind)
{
    switch (kind) {
    case HardwareKind::Cpu: return "CPU";
    case HardwareKind::Gpu: return "GPU";
    case HardwareKind::Ram: return "RAM";
    case HardwareKind::Ssd: return "SSD";
    case HardwareKind::Battery: return "Battery";
    }
    return "";
}

struct AdapterInfo {
    std::string name;
    std::string description;
    std::string mac;
    std::string guid;
    std::string registryKey; /* HKLM\SYSTEM\CurrentControlSet\Control\Class\{4d36e972-...}\NNNN */
    bool physical = true;
    bool connected = true;
};

struct DiskInfo {
    int index = 0;
    std::string model;
    std::string serial;
    std::string size;
};

/* What the machine looked like before the spoof was applied, so Revert can put
   it back. Saved inside state.json (binary blobs live in Backups\). */
struct OriginalSnapshot {
    bool valid = false;
    std::string machineGuid;
    std::string computerName;
    std::string activeComputerName;
    std::string tcpipHostname;
    std::string processorName;
    std::vector<std::pair<std::string, std::string>> gpuDriverDesc; /* reg key -> original value */

    struct NicSaved {
        std::string key;
        bool had = false;
        std::string value;
    };
    std::vector<NicSaved> nicAddresses;

    /* Original monitor EDID blobs: registry key path -> raw bytes. */
    std::vector<std::pair<std::string, std::string>> edid;
};

/* The manual-mapped kernel payload lives in pool memory while a spoof is
   active; these values let a later Revert (also from a new app start) call its
   entry again to restore and unhook, and free its pool. Stored as hex strings
   because JSON numbers cannot hold 64-bit kernel addresses. */
struct KernelSession {
    bool valid = false;
    std::string entry;
    std::string base;
    std::string pool;
    std::string configAddr;
    unsigned configSize = 0;
};

struct State {
    Identity draft;
    bool active = false;
    Identity activeIdentity;
    std::string bootId;
    bool activeCleanedTraces = false;
    std::string tracesBackupName;
    bool cleanTraces = false;
    bool deepDisk = false; /* opt-in storport deep mode */
    bool advancedHardwareEnabled = false;
    OriginalSnapshot original;
    KernelSession kernel;      /* resident payload while the spoof is active */
    unsigned kernelApplied = 0; /* WRAITH_T_* the payload reported as applied */
};

struct RobloxAccount {
    long long id = 0;
    std::string username;
    std::string displayName;
    std::string cookie;
    std::string avatarFile;
    std::string addedAt;
    std::string lastLaunchedAt;
};

}  // namespace wraith
