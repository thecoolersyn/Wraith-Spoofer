/*
 * wraithctl — command line front end for the Wraith Spoofer engine.
 *
 * Uses the same Core as the app: BYOVD kernel loader (iQVW64.SYS + the
 * manual-mapped WraithPayload.sys), the Real 3.4.4 spoofer phases and the
 * Wraith identity. Used by the test scripts; handy for scripting.
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../Core/accounts.h"
#include "../Core/byovd.h"
#include "../Core/catalog.h"
#include "../Core/flow.h"
#include "../Core/machine_info.h"
#include "../Core/paths.h"
#include "../Core/registry_util.h"
#include "../Core/state.h"
#include "../Core/system_spoof.h"

using namespace wraith;

static void printIdentity(const Identity &id)
{
    auto line = [](const char *label, const std::string &value) {
        std::printf("  %-22s %s\n", label, value.c_str());
    };
    line("Machine GUID", id.machineGuid);
    line("Serial Number", id.serialNumber);
    line("MAC Address", id.macAddress);
    line("Hostname", id.hostname);
    line("System Manufacturer", id.systemManufacturer);
    line("System Model", id.systemModel);
    line("Board Serial", id.boardSerial);
    line("BIOS Version", id.biosVersion + " · " + id.biosDate);
    line("CPU Model", catalog::brandString(id.cpu.company, id.cpu.model));
    line("CPU Serial", id.cpu.serial);
    line("GPU Model", catalog::brandString(id.gpu.company, id.gpu.model));
    line("GPU Serial", id.gpu.serial);
    line("RAM Serial", id.ram.serial);
    line("RAM Company", id.ram.company + " · " + id.ram.model + " · " + std::to_string(id.ramSizeGB) + " GB");
    line("SSD Serial", id.ssd.serial);
    line("SSD Company", id.ssd.company + " · " + id.ssd.model);
}

class ConsoleLogger : public FlowLogger {
public:
    void logBegin(const std::string &text) override { std::printf("  ... %s\n", text.c_str()); }
    void logDone(const std::string &detail) override { std::printf("  ok  %s\n", detail.c_str()); }
    void logFail(const std::string &detail) override { std::printf("  !!  %s\n", detail.c_str()); }
    void progress(double) override {}
};

static bool isAdmin()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
    PSID admins = nullptr;
    BOOL member = FALSE;
    bool ok = false;
    if (AllocateAndInitializeSid(&ntAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                 &admins)) {
        if (CheckTokenMembership(token, admins, &member) && member) ok = true;
        FreeSid(admins);
    }
    CloseHandle(token);
    return ok;
}

static bool hvciEnabled()
{
    DWORD enabled = 0;
    return reg::readDword(HKEY_LOCAL_MACHINE,
                          L"SYSTEM\\CurrentControlSet\\Control\\DeviceGuard\\Scenarios\\HypervisorEnforcedCodeIntegrity",
                          L"Enabled", &enabled) &&
           enabled == 1;
}

static bool secureBootEnabled()
{
    DWORD enabled = 0;
    return reg::readDword(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State",
                          L"UEFISecureBootEnabled", &enabled) &&
           enabled == 1;
}

static const char *targetNames(unsigned bits, char *buf, size_t cap)
{
    static const struct {
        unsigned bit;
        const char *name;
    } kNames[] = {{WRAITH_T_SMBIOS_SYSTEM, "smbios"},
                  {WRAITH_T_DISK_HOOK, "disk"},
                  {WRAITH_T_DISK_PHYSICAL, "disk-deep"},
                  {WRAITH_T_NIC_HOOK, "nic"}};
    buf[0] = 0;
    for (const auto &n : kNames) {
        if ((bits & n.bit) == 0) continue;
        if (buf[0]) strncat(buf, ",", cap - strlen(buf) - 1);
        strncat(buf, n.name, cap - strlen(buf) - 1);
    }
    return buf[0] ? buf : "-";
}

static int cmdStatus()
{
    State state;
    state::load(&state);
    std::printf("Wraith Spoofer status\n");
    std::printf("  administrator        %s\n", isAdmin() ? "yes" : "no");
    std::printf("  memory integrity     %s\n", hvciEnabled() ? "on (may refuse iQVW64)" : "off");
    std::printf("  secure boot          %s\n", secureBootEnabled() ? "on" : "off");
    std::printf("  iQVW64.SYS           %s (%s)\n",
                paths::fileExists(byovd::defaultVulnerableDriverPath()) ? "present" : "missing",
                byovd::defaultVulnerableDriverPath().c_str());
    std::printf("  kernel payload       %s (%s)\n", paths::fileExists(byovd::defaultPayloadPath()) ? "present" : "missing",
                byovd::defaultPayloadPath().c_str());
    std::printf("  Real's own driver    %s (fallback)\n",
                paths::fileExists(byovd::defaultRealDriverPath()) ? "present" : "missing");
    std::printf("  spoof state          %s\n", state.active ? "ACTIVE" : "not spoofed");
    if (state.active) {
        char bits[64];
        std::printf("  kernel applied       %s (0x%08x)\n", targetNames(state.kernelApplied, bits, sizeof(bits)),
                    state.kernelApplied);
        std::printf("  kernel payload       %s\n", state.kernel.valid ? "resident (pool mapped)" : "not resident");
        if (state.kernel.valid) {
            std::printf("  payload base/entry   %s / %s\n", state.kernel.base.c_str(), state.kernel.entry.c_str());
        }
        std::printf("  boot id              %s (now %s)\n", state.bootId.c_str(), state::currentBootId().c_str());
    }
    return 0;
}

static int cmdProbe()
{
    std::printf("Probing the kernel path through the vulnerable driver (no writes)\n");
    std::printf("  iQVW64.SYS: %s\n", byovd::defaultVulnerableDriverPath().c_str());
    byovd::ProbeReport report;
    std::string error;
    bool ran = flow::probeKernel(&report, &error);
    if (!ran) {
        std::printf("  FAILED: %s\n", error.empty() ? "the vulnerable driver could not be loaded" : error.c_str());
        return 2;
    }
    std::printf("  vulnerable driver    loaded (\\\\.\\Nal)\n");
    std::printf("  ntoskrnl             %s\n", report.ntoskrnlFound ? "found" : "missing");
    std::printf("  SMBIOS patterns      %s\n", report.smbiosPatternFound ? "found" : "not found");
    if (report.smbiosPatternFound) {
        std::printf("  SMBIOS table         physical=0x%llx length=%u structures=%u\n", report.physical,
                    report.smbiosLength, report.smbiosStructures);
    }
    std::printf("  table validated      %s\n", report.tableValid ? "yes" : "no");
    std::printf("  notes                %s\n", report.notes.c_str());
    return report.tableValid ? 0 : 1;
}

static int cmdDump()
{
    RealMachineInfo real = machineinfo::probe();
    std::printf("Real machine as Windows reports it right now\n");
    std::printf("  machineGuid            %s\n", real.machineGuid.c_str());
    std::printf("  hostname               %s\n", real.hostname.c_str());
    std::printf("  system                 %s / %s\n", real.systemManufacturer.c_str(), real.systemModel.c_str());
    std::printf("  system serial          %s\n", real.systemSerial.c_str());
    std::printf("  system uuid            %s\n", real.systemUuid.c_str());
    std::printf("  board                  %s / %s / %s\n", real.boardManufacturer.c_str(), real.boardProduct.c_str(),
                real.boardSerial.c_str());
    std::printf("  bios                   %s / %s / %s\n", real.biosVendor.c_str(), real.biosVersion.c_str(),
                real.biosDate.c_str());
    std::printf("  cpu                    %s (%s) id=%s\n", real.cpuName.c_str(), real.cpuManufacturer.c_str(),
                real.cpuId.c_str());
    std::printf("  gpu                    %s\n", real.gpuName.c_str());
    std::printf("  ram                    %s / %s / %s · %d GB\n", real.ramManufacturer.c_str(), real.ramSerial.c_str(),
                real.ramPart.c_str(), real.ramGB);
    for (const auto &a : real.adapters) {
        std::printf("  adapter                %s · %s · %s%s%s\n", a.name.c_str(), a.mac.c_str(), a.description.c_str(),
                    a.physical ? " · physical" : "", a.connected ? " · up" : "");
    }
    for (const auto &d : real.disks) {
        std::printf("  disk %d                 %s · %s · %s\n", d.index, d.model.c_str(), d.serial.c_str(), d.size.c_str());
    }
    return 0;
}

static int cmdApply(bool random, bool deep, bool clean)
{
    State state;
    state::load(&state);
    {
        std::string boot = flow::bootCheck(&state);
        if (!boot.empty()) std::printf("%s\n", boot.c_str());
    }
    if (random || !state.draft.serialNumber.size()) {
        state.draft = catalog::newIdentity();
    }
    state.deepDisk = deep;
    state.cleanTraces = clean;
    std::string error = catalog::firstError(state.draft);
    if (!error.empty()) {
        std::printf("draft identity invalid: %s\n", error.c_str());
        return 1;
    }
    std::printf("Applying identity\n");
    printIdentity(state.draft);
    RealMachineInfo real = machineinfo::probe();
    ConsoleLogger log;
    FlowOutcome outcome = flow::spoof(&state, real, &log);
    if (!outcome.ok) {
        std::printf("apply failed: %s\n", outcome.error.c_str());
        return 1;
    }
    std::printf("Applied. kernel applied=0x%08x unsupported=0x%08x failed=0x%08x\n", outcome.kernelApplied,
                outcome.kernelUnsupported, outcome.kernelFailed);
    return 0;
}

static int cmdRevert()
{
    State state;
    state::load(&state);
    ConsoleLogger log;
    FlowOutcome outcome = flow::revert(&state, &log);
    if (!outcome.ok) {
        std::printf("revert failed: %s\n", outcome.error.c_str());
        return 1;
    }
    std::printf("Reverted.\n");
    return 0;
}

static int cmdVerify(bool json)
{
    State state;
    state::load(&state);
    {
        std::string boot = flow::bootCheck(&state);
        if (!boot.empty()) std::printf("%s\n", boot.c_str());
    }
    if (!state.active) {
        std::printf("No spoof is active in %s\n", paths::stateFile().c_str());
        return 3;
    }
    RealMachineInfo real = machineinfo::probe();
    std::vector<std::string> lines;
    bool allMatch = false;
    int mismatches = 0;
    flow::verify(state.activeIdentity, real, &lines, &allMatch, &mismatches);
    if (json) {
        std::printf("{\"active\": true, \"allMatch\": %s, \"mismatches\": %d}\n", allMatch ? "true" : "false", mismatches);
    } else {
        for (const auto &line : lines) std::printf("%s\n", line.c_str());
        std::printf("\n%s (%d mismatches)\n", allMatch ? "VERIFIED" : "MISMATCH", mismatches);
    }
    return allMatch ? 0 : 2;
}

static int cmdBootCheck()
{
    State state;
    state::load(&state);
    std::string message = flow::bootCheck(&state);
    if (message.empty()) {
        std::printf("Nothing to do.\n");
        return 0;
    }
    std::printf("%s\n", message.c_str());
    return 0;
}

static void usage()
{
    std::printf(
        "wraithctl — Wraith Spoofer command line\n"
        "\n"
        "  status                     environment, files and spoof state\n"
        "  probe                      BYOVD probe: resolve and validate the kernel SMBIOS path (writes nothing)\n"
        "  dump                       show the machine's real identifiers\n"
        "  apply [--random] [--deep] [--clean]\n"
        "                             apply a spoof (draft identity or a fresh random one)\n"
        "  revert                     restore the real values and unload the kernel payload\n"
        "  verify [--json]            compare the live machine with the active identity\n"
        "  bootcheck                  restore after a restart if a spoof was active\n"
        "  accounts <cookie>          validate a .ROBLOSECURITY cookie\n");
}

int main(int argc, char **argv)
{
    SetConsoleOutputCP(CP_UTF8);
    if (argc < 2) {
        usage();
        return 1;
    }
    std::string cmd = argv[1];
    if (cmd == "status") return cmdStatus();
    if (cmd == "probe") return cmdProbe();
    if (cmd == "dump") return cmdDump();
    if (cmd == "apply") {
        bool random = false, deep = false, clean = false;
        for (int i = 2; i < argc; i++) {
            std::string a = argv[i];
            if (a == "--random") random = true;
            else if (a == "--deep") deep = true;
            else if (a == "--clean") clean = true;
        }
        return cmdApply(random, deep, clean);
    }
    if (cmd == "revert") return cmdRevert();
    if (cmd == "verify") return cmdVerify(argc > 2 && std::string(argv[2]) == "--json");
    if (cmd == "bootcheck") return cmdBootCheck();
    if (cmd == "accounts") {
        if (argc < 3) {
            std::printf("usage: wraithctl accounts <cookie>\n");
            return 1;
        }
        std::string cookie = accounts::normalizeCookie(argv[2]);
        accounts::Profile profile;
        std::string error;
        if (!accounts::fetchProfile(cookie, &profile, &error)) {
            std::printf("invalid cookie: %s\n", error.c_str());
            return 1;
        }
        std::printf("account: %s (@%s) id=%lld\n", profile.displayName.c_str(), profile.username.c_str(), profile.id);
        return 0;
    }
    if (cmd == "--help" || cmd == "-h" || cmd == "help") {
        usage();
        return 0;
    }
    usage();
    return 1;
}
