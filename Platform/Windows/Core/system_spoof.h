/* Usermode half of the spoof: registry identity, SMBIOS registry cache, adapter restart. */
#pragma once

#include <string>
#include <vector>

#include "../shared/wraith_abi.h"
#include "identity.h"
#include "machine_info.h"

namespace wraith {
namespace sysspoof {

wraith_config buildKernelConfig(const Identity &id, const RealMachineInfo &real, bool deepDisk);

bool writeMachineGuid(const std::string &guid, std::string *oldValue, std::string *error);
bool writeHostname(const std::string &name, std::string *error);
bool writeCpuName(const std::string &name, std::string *error);
bool writeGpuName(const std::string &name, std::vector<std::pair<std::string, std::string>> *originals, std::string *error);
bool writeNicAddress(const std::string &mac, const RealMachineInfo &real,
                     std::vector<OriginalSnapshot::NicSaved> *originals, std::string *error);

bool captureOriginals(const RealMachineInfo &real, OriginalSnapshot *snapshot);
bool restoreRegistry(const OriginalSnapshot &snapshot, std::string *error);

bool restartAdapter(const std::string &netCfgInstanceId);
void restartPhysicalAdapters();
void flushArp();

}  // namespace sysspoof
}  // namespace wraith
