/* Roblox on Windows: process control, launch, and trace backup/restore. */
#pragma once

#include <string>
#include <vector>

namespace wraith {
namespace roblox {

bool isRunning();
std::vector<unsigned long> pids();
bool terminateAll(std::string *error);
bool launch(std::string *error);

struct TracesResult {
    bool ok = false;
    int movedCount = 0;
    std::string backupName;
    std::vector<std::string> warnings;
    std::string error;
};

TracesResult backupAndClearTraces();
TracesResult restoreTraces(const std::string &backupName);
bool tracesBackupExists(const std::string &backupName);

}  // namespace roblox
}  // namespace wraith
