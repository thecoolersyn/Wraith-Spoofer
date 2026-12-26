#pragma once

#include <string>
#include <utility>
#include <vector>

#include "identity.h"

namespace wraith {
namespace realphases {

bool removeSystemRegValue(std::wstring *detail);

bool spoofMonitorEdid(std::vector<std::pair<std::string, std::string>> *originals, std::wstring *detail);
bool restoreMonitorEdid(const std::vector<std::pair<std::string, std::string>> &originals);

bool resetNtuserAcl(std::wstring *detail);

bool spoofWmi(const Identity &identity, std::wstring *detail);
bool spoofBatteryWmi(const std::string &serial, const std::string &company, const std::string &model,
                     bool includeModelCompany, std::wstring *detail);

bool restartWmiService();

void refreshNetwork();

}  // namespace realphases
}  // namespace wraith
