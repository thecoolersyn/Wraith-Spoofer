/*
 * The user-mode phases of the Real 3.4.4 spoofer (reconstructed in
 * opiumwarefree/reconstructed/real-spoofer/src/phase_*.cpp), ported into
 * Wraith's Core:
 *   registry  — delete the Hyperion "SystemReg" value under the user's hive
 *   monitor   — randomize the cached monitor EDID (backed up for Revert)
 *   unban     — reset NTUSER.DAT ownership / DACL to user + SYSTEM
 *   wmi       — overwrite Win32_ComputerSystemProduct.UUID and
 *               Win32_PhysicalMemory.SerialNumber through WMI
 *   network   — renew DHCP / flush ARP after the MAC change
 * The values Wraith writes come from the Wraith identity (the values card),
 * not fresh randoms, so what the UI shows is what the machine reports.
 */
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "identity.h"

namespace wraith {
namespace realphases {

/* Real's "registry" phase: HKEY_USERS\<SID>\SYSTEM\CurrentControlSet\Control\SystemReg. */
bool removeSystemRegValue(std::wstring *detail);

/* Real's "monitor" phase: 128-byte EDID in Enum\DISPLAY\...\Device Parameters. */
bool spoofMonitorEdid(std::vector<std::pair<std::string, std::string>> *originals, std::wstring *detail);
bool restoreMonitorEdid(const std::vector<std::pair<std::string, std::string>> &originals);

/* Real's "unban" phase: NTUSER.DAT owner + DACL (user and LocalSystem). */
bool resetNtuserAcl(std::wstring *detail);

/* Real's "wmi" phase: PUT a new UUID / RAM serial through IWbemLocator. */
bool spoofWmi(const Identity &identity, std::wstring *detail);

/* Real's kernel phase tail: net stop winmgmt /y ; net start winmgmt so WMI
   re-reads the (spoofed or restored) SMBIOS table. */
bool restartWmiService();

/* Real's "mac" tail: renew DHCP after the adapter MAC change. */
void refreshNetwork();

}  // namespace realphases
}  // namespace wraith
