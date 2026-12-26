/* Wraith's hardware catalog: presets, identity generation and validation. */
#pragma once

#include <string>
#include <vector>

#include "identity.h"

namespace wraith {

struct CompanyPreset {
    std::string label;
    std::string company;
    std::vector<std::string> models;
};

struct SystemPreset {
    std::string manufacturer;
    std::vector<std::string> models;
};

namespace catalog {

const std::vector<CompanyPreset> &presets(HardwareKind kind);
const std::vector<SystemPreset> &systemPresets();
const CompanyPreset *presetFor(HardwareKind kind, const std::string &company);

/* "AMD" + "Ryzen 9 9950X" -> "AMD Ryzen 9 9950X" (never doubles the company). */
std::string brandString(const std::string &company, const std::string &model);

std::string componentSerial(HardwareKind kind);
std::string biosVersionFor(const std::string &manufacturer);
std::string isoNow();

Identity newIdentity();
Identity reroll(const Identity &identity);
Identity normalized(const Identity &identity);
std::string firstError(const Identity &identity, bool advanced = true, bool hasBattery = true);

}  // namespace catalog
}  // namespace wraith
