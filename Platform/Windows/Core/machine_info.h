/* Reads the machine's real identifiers (registry, firmware table, adapters, disks). */
#pragma once

#include <string>
#include <vector>

#include "identity.h"

namespace wraith {

struct RealMachineInfo {
    std::string machineGuid;
    std::string hostname;
    std::string systemManufacturer;
    std::string systemModel;
    std::string systemSerial;
    std::string systemUuid;
    std::string boardManufacturer;
    std::string boardProduct;
    std::string boardSerial;
    std::string biosVendor;
    std::string biosVersion;
    std::string biosDate;
    std::string cpuName;
    std::string cpuManufacturer;
    std::string cpuId;
    std::string ramManufacturer;
    std::string ramSerial;
    std::string ramPart;
    std::string gpuName;
    std::string primaryMac;
    std::string primaryAdapter;
    std::string windowsBuild;
    int ramGB = 0;
    int smbiosSource = 0; /* 2 = firmware table, 1 = mssmbios registry cache, 0 = none */
    bool smbiosValid = false;
    std::vector<AdapterInfo> adapters;
    std::vector<DiskInfo> disks;
};

struct SmbiosBlob {
    std::string bytes;      /* whole blob as stored (firmware buffer or registry value) */
    size_t tableOffset = 0; /* where the SMBIOS structure table starts inside bytes    */
};

namespace machineinfo {

RealMachineInfo probe();

/* Raw SMBIOS table as the OS reports it: firmware table first, registry cache second. */
bool readSmbiosTable(SmbiosBlob *out, int *sourceOut);
bool readSmbiosRegistryCache(SmbiosBlob *out);
bool readSmbiosFirmwareTable(SmbiosBlob *out);

std::string systemBootId();
std::string windowsVersionString();
std::string lastBootTimeIso();

}  // namespace machineinfo
}  // namespace wraith
