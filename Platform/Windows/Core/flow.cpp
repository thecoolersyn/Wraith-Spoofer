#include "flow.h"

#include <algorithm>
#include <cstring>

#include "../shared/wraith_logic.h"
#include "../shared/wraith_payload.h"
#include "byovd.h"
#include "catalog.h"
#include "paths.h"
#include "real_phases.h"
#include "registry_util.h"
#include "roblox.h"
#include "system_spoof.h"

namespace wraith {
namespace flow {

static std::string trimRight(const std::string &s)
{
    size_t e = s.size();
    while (e > 0 && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) e--;
    return s.substr(0, e);
}

static bool equalNoCase(const std::string &a, const std::string &b) { return _stricmp(a.c_str(), b.c_str()) == 0; }

/* SMBIOS strings keep the original slot length, so a spoofed value can come back
   truncated to the slot and space padded. A reported value matches when it is
   the prefix of the wanted value with the same length. */
static bool slotMatch(const std::string &reportedRaw, const std::string &wanted)
{
    std::string reported = trimRight(reportedRaw);
    if (reported.empty()) return false;
    if (equalNoCase(reported, wanted)) return true;
    if (wanted.size() >= reported.size() && _strnicmp(wanted.c_str(), reported.c_str(), reported.size()) == 0) {
        return true;
    }
    return false;
}

/* ---- payload config helpers ------------------------------------------- */

static std::vector<uint8_t> makePayloadConfig(const wraith_config &kc, uint64_t ntoskrnlBase, unsigned action)
{
    wraith_payload_config cfg;
    std::memset(&cfg, 0, sizeof(cfg));
    std::memcpy(cfg.magic, WRAITH_PAYLOAD_MAGIC_TEXT, 8);
    cfg.version = WRAITH_PAYLOAD_VERSION;
    cfg.action = action;
    cfg.targets = kc.targets;
    cfg.ntoskrnl_base = ntoskrnlBase;
    cfg.smbios = kc.smbios;
    cfg.disk = kc.disk;
    cfg.nic = kc.nic;
    std::vector<uint8_t> out(sizeof(cfg));
    std::memcpy(out.data(), &cfg, sizeof(cfg));
    return out;
}

static bool parsePayloadConfig(const std::vector<uint8_t> &bytes, wraith_payload_config *out)
{
    if (!out || bytes.size() < sizeof(wraith_payload_config)) return false;
    std::memcpy(out, bytes.data(), sizeof(wraith_payload_config));
    return true;
}

static byovd::MapResult sessionToMap(const KernelSession &k)
{
    byovd::MapResult m;
    m.ok = k.valid;
    byovd::parseHex64(k.entry, &m.entry);
    byovd::parseHex64(k.base, &m.payloadBase);
    byovd::parseHex64(k.pool, &m.pool);
    byovd::parseHex64(k.configAddr, &m.configAddr);
    m.configSize = k.configSize;
    return m;
}

static KernelSession mapToSession(const byovd::MapResult &m)
{
    KernelSession k;
    k.valid = true;
    k.entry = byovd::formatHex64(m.entry);
    k.base = byovd::formatHex64(m.payloadBase);
    k.pool = byovd::formatHex64(m.pool);
    k.configAddr = byovd::formatHex64(m.configAddr);
    k.configSize = m.configSize;
    return k;
}

/* Ask the resident payload (still mapped in pool memory) to restore the SMBIOS
   table and unhook, then release its pool. Requires one short iQVW64 session. */
static bool kernelRestoreResident(State *state, std::string *detail, std::string *error)
{
    if (detail) detail->clear();
    if (error) error->clear();
    if (!state->kernel.valid) return true;
    if (state::bootChanged(state->bootId)) {
        /* After a restart the pool image is gone (and its address belongs to
           someone else): never call the old entry point, the kernel is stock. */
        state->kernel = KernelSession();
        state->kernelApplied = 0;
        if (detail) *detail = "The kernel is stock again after the restart";
        return true;
    }

    byovd::VulnerableLoader loader;
    std::string err;
    if (!loader.open(byovd::defaultVulnerableDriverPath(), &err)) {
        if (error) *error = err;
        return false;
    }
    byovd::MapResult mapped = sessionToMap(state->kernel);
    wraith_config kc;
    std::memset(&kc, 0, sizeof(kc));
    kc.size = sizeof(kc);
    std::vector<uint8_t> cfg = makePayloadConfig(kc, loader.ntoskrnlBase(), WRAITH_PAYLOAD_ACTION_RESTORE);
    std::vector<uint8_t> cfgOut;
    int32_t status = 0;
    bool ok = loader.callEntry(mapped, cfg, &cfgOut, &status, &err);
    wraith_payload_config out;
    if (ok && (!parsePayloadConfig(cfgOut, &out) || out.stage < WRAITH_PAYLOAD_STAGE_RESTORED)) {
        /* Only free the image once the payload says it unhooked and drained. */
        ok = false;
        err = "the kernel payload answered but did not report a restore";
    }
    if (ok) {
        std::string freeErr;
        loader.freePool(mapped.pool, &freeErr);
    }
    loader.close();
    if (!ok) {
        /* Keep state->kernel: the payload is still resident and can be asked
           to restore again (or the next restart makes the kernel stock). */
        if (error) *error = err;
        return false;
    }
    state->kernel = KernelSession();
    state->kernelApplied = 0;
    if (detail) *detail = "Kernel payload restored and unhooked";
    return true;
}

static std::string bitNote(unsigned applied, unsigned bit, const std::string &value, const std::string &noteIfMissing)
{
    if (applied & bit) return value;
    return value + " · " + noteIfMissing;
}

/* ---------------------------------------------------------------------- */

bool probeKernel(byovd::ProbeReport *report, std::string *error)
{
    return byovd::VulnerableLoader::runProbe(byovd::defaultVulnerableDriverPath(), report, error);
}

std::string bootCheck(State *state)
{
    if (!state || !state->active) return std::string();
    if (!state::bootChanged(state->bootId)) return std::string();

    std::string message = "Your previous spoof ended after the restart.";
    bool restored = true;
    if (state->original.valid) {
        std::string ignored;
        restored = sysspoof::restoreRegistry(state->original, &ignored) && restored;
        restored = realphases::restoreMonitorEdid(state->original.edid) && restored;
        sysspoof::restartPhysicalAdapters();
        sysspoof::flushArp();
    }
    if (state->activeCleanedTraces && !state->tracesBackupName.empty()) {
        roblox::TracesResult r = roblox::restoreTraces(state->tracesBackupName);
        if (!r.ok) restored = false;
    }
    /* The mapped payload died with the restart: the kernel is stock again. */
    state->active = false;
    state->kernel = KernelSession();
    state->kernelApplied = 0;
    state->draft = catalog::reroll(state->draft);
    state->original = OriginalSnapshot();
    state->activeCleanedTraces = false;
    state->tracesBackupName.clear();
    state::save(*state);
    message += restored ? " Your original values are back." : " Some original values could not be restored.";
    return message;
}

FlowOutcome spoof(State *state, const RealMachineInfo &real, FlowLogger *log)
{
    FlowOutcome outcome;
    if (!state) return outcome;
    const bool wasActive = state->active;
    if (wasActive) {
        /* Spoofing again: fresh serials / UUID / MAC / hostname, keep the chosen companies and models. */
        state->draft = catalog::reroll(catalog::normalized(state->draft));
    }
    const Identity id = catalog::normalized(state->draft);
    const bool advanced = state->advancedHardwareEnabled;
    const bool hasBattery = real.hasBattery;
    const bool clean = state->cleanTraces;
    const bool deep = state->deepDisk;
    std::string error;

    Identity apply = id;
    if (!advanced) {
        if (!real.cpuManufacturer.empty()) apply.cpu.company = real.cpuManufacturer;
        if (!real.cpuName.empty()) apply.cpu.model = real.cpuName;
        if (!real.gpuName.empty()) apply.gpu.model = real.gpuName;
        if (!real.ramManufacturer.empty()) apply.ram.company = real.ramManufacturer;
        if (!real.ramPart.empty()) apply.ram.model = real.ramPart;
        if (real.ramGB > 0) apply.ramSizeGB = real.ramGB;
        if (!real.disks.empty() && !real.disks[0].model.empty()) apply.ssd.model = real.disks[0].model;
    }

    auto fail = [&](const std::string &message) {
        outcome.ok = false;
        outcome.error = message;
        /* Persist what was already changed (original snapshot, resident kernel
           session) so a failed apply can still be restored with Revert. */
        (void)state::save(*state);
        if (log) log->logFail(message);
        return outcome;
    };

    int total = 18 + (advanced ? 4 : 0) + (hasBattery ? 1 : 0) + (advanced && hasBattery ? 1 : 0) +
                (wasActive ? 1 : 0) + (clean ? 1 : 0);
    int completed = 0;
    auto step = [&]() {
        completed++;
        if (log) log->progress((double)completed / (double)total);
    };
    auto begin = [&](const char *text) {
        if (log) log->logBegin(text);
    };
    auto done = [&](const std::string &detail) {
        if (log) log->logDone(detail);
        step();
    };
    if (log) log->progress(0.02);

    /* 1 — close Roblox */
    begin("Closing Roblox processes…");
    if (!roblox::terminateAll(&error)) return fail(error);
    done("All Roblox processes closed");

    /* 2 — clear a previous spoof */
    if (wasActive) {
        begin("Clearing previous spoof…");
        std::string ignored, detail;
        if (state->kernel.valid) {
            std::string kerr;
            if (!kernelRestoreResident(state, &detail, &kerr)) {
                return fail("The previous kernel payload could not be restored: " + kerr +
                            ". Restart Windows before spoofing again.");
            }
            realphases::restartWmiService();
        }
        if (state->original.valid) {
            sysspoof::restoreRegistry(state->original, &ignored);
            realphases::restoreMonitorEdid(state->original.edid);
        }
        state->active = false;
        state->activeCleanedTraces = false;
        state->tracesBackupName.clear();
        state->kernelApplied = 0;
        state::save(*state);
        done("Old identity cleared");
    } else {
        state->original = OriginalSnapshot();
        sysspoof::captureOriginals(real, &state->original);
    }

    /* 3 — load the vulnerable driver (iQVW64.SYS, BYOVD) */
    begin("Loading vulnerable driver…");
    byovd::VulnerableLoader loader;
    if (!loader.open(byovd::defaultVulnerableDriverPath(), &error)) return fail(error);
    done("iQVW64.SYS loaded");
    {
        unsigned applied = 0, unsupported = 0, failed = 0;
        wraith_config kc = sysspoof::buildKernelConfig(apply, real, deep);

        /* 4 — Machine GUID (registry) */
        begin("Spoofing Machine GUID…");
        if (!sysspoof::writeMachineGuid(id.machineGuid, nullptr, &error)) {
            loader.close();
            return fail(error);
        }
        done(id.machineGuid);

        /* 5 — kernel payload: SMBIOS patch + disk hook + NIC hook */
        begin("Spoofing Serial Number…");
        {
            std::vector<uint8_t> image;
            bool realDriver = false;
            if (byovd::readWholeFile(byovd::defaultPayloadPath(), &image)) {
                realDriver = false;
            } else if (byovd::readWholeFile(byovd::defaultRealDriverPath(), &image)) {
                realDriver = true;
            } else {
                loader.close();
                return fail("WraithPayload.sys is missing next to the executable (build.ps1 builds it).");
            }
            byovd::MapResult mapped;
            std::vector<uint8_t> config;
            if (!realDriver) {
                config = makePayloadConfig(kc, loader.ntoskrnlBase(), WRAITH_PAYLOAD_ACTION_APPLY);
            }
            /* The payload stays resident so its hooks stay valid and a later
               Revert can call its entry again. The Hyperion fallback is a
               one-shot driver (no config, no restore). */
            if (!loader.mapPayload(image, config, !realDriver, &mapped, &error)) {
                loader.close();
                return fail(error);
            }
            if (realDriver) {
                applied = WRAITH_T_SMBIOS_ALL;
                if (mapped.driverStatus < 0) {
                    loader.close();
                    return fail("drivers\\HyperionSpoofer-Driver.sys returned an error status");
                }
            } else {
                wraith_payload_config out;
                if (mapped.driverStatus < 0 || !parsePayloadConfig(mapped.configOut, &out) ||
                    out.stage != WRAITH_PAYLOAD_STAGE_DONE) {
                    loader.freePool(mapped.pool, nullptr);
                    loader.close();
                    return fail("The kernel payload did not complete" +
                                (out.detail[0] ? std::string(": ") + out.detail : std::string(".")));
                }
                applied = out.applied;
                unsupported = out.unsupported;
                failed = out.failed;
                if (applied == 0) {
                    loader.freePool(mapped.pool, nullptr);
                    loader.close();
                    return fail(std::string("The kernel payload resolved no target on this Windows build") +
                                (out.detail[0] ? std::string(" (") + out.detail + ")" : std::string(".")));
                }
                state->kernel = mapToSession(mapped);
            }
        }
        loader.close();
        outcome.kernelApplied = applied;
        outcome.kernelUnsupported = unsupported;
        outcome.kernelFailed = failed;
        state->kernelApplied = applied;
        done(bitNote(applied, WRAITH_T_SMBIOS_SYSTEM, id.serialNumber, "SMBIOS type 1 unavailable on this build"));

        begin("Spoofing MAC Address…");
        if (!sysspoof::writeNicAddress(id.macAddress, real, &state->original.nicAddresses, &error)) {
            if (!(applied & WRAITH_T_NIC_HOOK)) return fail(error);
        }
        {
            std::string detail = id.macAddress;
            if (!real.primaryAdapter.empty()) detail += " · " + real.primaryAdapter;
            if (!(applied & WRAITH_T_NIC_HOOK)) detail += " · registry only";
            sysspoof::restartPhysicalAdapters();
            sysspoof::flushArp();
            realphases::refreshNetwork();
            done(detail);
        }

        /* 7 — hostname */
        begin("Spoofing Hostname…");
        if (!sysspoof::writeHostname(id.hostname, &error)) return fail(error);
        done(id.hostname);

        /* 8 — system model */
        begin("Spoofing System Model…");
        done(bitNote(applied, WRAITH_T_SMBIOS_SYSTEM, id.systemModel, "unsupported on this build"));

        if (advanced) {
            begin("Spoofing CPU Model…");
            if (!sysspoof::writeCpuName(catalog::brandString(id.cpu.company, id.cpu.model), &error)) return fail(error);
            done(catalog::brandString(id.cpu.company, id.cpu.model));
        }

        begin("Spoofing CPU Serial Number…");
        done(bitNote(applied, WRAITH_T_SMBIOS_CPU, id.cpu.serial, "unsupported on this build"));

        if (advanced) {
            begin("Spoofing GPU Model…");
            if (!sysspoof::writeGpuName(catalog::brandString(id.gpu.company, id.gpu.model), nullptr, &error)) {
                done(catalog::brandString(id.gpu.company, id.gpu.model) + " · no display adapter key");
            } else {
                done(catalog::brandString(id.gpu.company, id.gpu.model));
            }
        }

        begin("Spoofing GPU Serial Number…");
        done(id.gpu.serial);

        begin("Spoofing RAM Serial Number…");
        done(bitNote(applied, WRAITH_T_SMBIOS_RAM, id.ram.serial, "unsupported on this build"));
        if (advanced) {
            begin("Spoofing RAM Company…");
            std::string detail = id.ram.company + " · " + id.ram.model + " · " + std::to_string(id.ramSizeGB) + " GB";
            if (!(applied & WRAITH_T_SMBIOS_RAM)) detail += " · unsupported on this build";
            done(detail);
        }

        begin("Spoofing SSD Serial Number…");
        done(bitNote(applied, WRAITH_T_DISK_HOOK, id.ssd.serial, "unsupported on this build"));
        if (advanced) {
            begin("Spoofing SSD Company…");
            std::string detail = id.ssd.company + " · " + id.ssd.model;
            if (!(applied & WRAITH_T_DISK_HOOK)) detail += " · unsupported on this build";
            done(detail);
        }

        if (hasBattery) {
            begin("Spoofing Battery Serial Number…");
            done(id.battery.serial);
            if (advanced) {
                begin("Spoofing Battery Company…");
                done(id.battery.company + " · " + id.battery.model);
            }
        }

        /* 17/18 — board + BIOS */
        begin("Spoofing Board Serial Number…");
        done(bitNote(applied, WRAITH_T_SMBIOS_BOARD, id.boardSerial, "unsupported on this build"));
        begin("Spoofing BIOS Version…");
        {
            std::string detail = id.biosVersion + " · " + id.biosDate;
            if (!(applied & WRAITH_T_SMBIOS_BIOS)) detail += " · unsupported on this build";
            done(detail);
        }

        /* 19 — Win32_Processor.Name reads the registry value; both are set. */

        begin("Spoofing Monitor Identity…");
        {
            std::wstring wdetail;
            bool edidOk = realphases::spoofMonitorEdid(&state->original.edid, &wdetail);
            done(edidOk ? paths::narrow(wdetail) : std::string("no display EDID present"));
        }

        begin("Removing Hyperion registry marker…");
        {
            std::wstring wdetail;
            realphases::removeSystemRegValue(&wdetail);
            done(wdetail.empty() ? std::string("system registry id reset") : paths::narrow(wdetail));
        }

        begin("Resetting user hive ownership…");
        {
            std::wstring wdetail;
            if (realphases::resetNtuserAcl(&wdetail)) {
                done(paths::narrow(wdetail));
            } else {
                done("NTUSER.DAT ACL already clean");
            }
        }

        begin("Rewriting WMI serials…");
        {
            bool wmiRestarted = realphases::restartWmiService();
            std::wstring wdetail;
            bool wmiOk = realphases::spoofWmi(id, &wdetail);
            std::string detail = wmiOk ? "WMI UUID and RAM serial rewritten" : "WMI rewrite skipped";
            if (hasBattery) {
                std::wstring batteryDetail;
                bool batteryOk = realphases::spoofBatteryWmi(id.battery.serial, id.battery.company, id.battery.model,
                                                             advanced, &batteryDetail);
                detail += batteryOk ? " · battery rewritten" : " · battery rewrite skipped";
            }
            if (!wmiRestarted) detail += " · WMI service restart failed";
            done(detail);
        }
    }

        std::string backupName;
    if (clean) {
        begin("Cleaning Roblox traces…");
        roblox::TracesResult tr = roblox::backupAndClearTraces();
        if (!tr.ok && tr.movedCount == 0) {
            return fail(tr.error.empty() ? "Cleaning Roblox traces failed." : tr.error);
        }
        backupName = tr.backupName;
        std::string detail = std::to_string(tr.movedCount) + (tr.movedCount == 1 ? " item" : " items") + " moved to backup";
        if (!tr.warnings.empty()) detail += " (with warnings)";
        done(detail);
    }

    /* finalize */
    begin("Finalizing spoof profile…");
    state->active = true;
    state->activeIdentity = id;
    state->draft = id;
    state->bootId = state::currentBootId();
    state->activeCleanedTraces = clean;
    state->tracesBackupName = backupName;
    state::save(*state);
    done("Active until restart or Revert");
    if (log) log->progress(1.0);
    outcome.ok = true;
    return outcome;
}

FlowOutcome revert(State *state, FlowLogger *log)
{
    FlowOutcome outcome;
    if (!state) return outcome;
    std::string error;
    bool hasTraces = state->activeCleanedTraces && !state->tracesBackupName.empty();
    int total = 3 + (hasTraces ? 1 : 0);
    int completed = 0;
    auto step = [&]() {
        completed++;
        if (log) log->progress((double)completed / (double)total);
    };
    auto begin = [&](const char *text) {
        if (log) log->logBegin(text);
    };
    auto done = [&](const std::string &detail) {
        if (log) log->logDone(detail);
        step();
    };

    begin("Closing Roblox processes…");
    if (!roblox::terminateAll(&error)) {
        outcome.ok = false;
        outcome.error = error;
        if (log) log->logFail(error);
        return outcome;
    }
    done("All Roblox processes closed");

    begin("Restoring kernel values…");
    bool kernelOk = true;
    std::string kernelError;
    {
        std::string detail;
        if (state->kernel.valid) {
            std::string kerr;
            if (kernelRestoreResident(state, &detail, &kerr)) {
                realphases::restartWmiService();
                done(detail.empty() ? "Kernel payload restored and unhooked" : detail);
            } else {
                kernelOk = false;
                kernelError = kerr;
                done("Kernel payload could not be restored: " + kerr);
            }
        } else {
            done("No resident kernel payload (a restart restores kernel values)");
        }
    }

    if (hasTraces) {
        begin("Restoring Roblox data…");
        roblox::TracesResult tr = roblox::restoreTraces(state->tracesBackupName);
        done(tr.warnings.empty() ? "Pre-spoof data restored" : "Restored with warnings");
    }

    begin("Restoring real machine values…");
    {
        bool ok = true;
        if (state->original.valid) {
            std::string ignored;
            ok = sysspoof::restoreRegistry(state->original, &ignored) && ok;
            ok = realphases::restoreMonitorEdid(state->original.edid) && ok;
            sysspoof::restartPhysicalAdapters();
        }
        sysspoof::flushArp();
        realphases::refreshNetwork();
        /* If the kernel payload could not be asked to restore, keep the
           session so Revert can be retried and the app still shows the spoof
           as active until the next restart clears the kernel. */
        state->active = !kernelOk;
        if (kernelOk) {
            state->kernel = KernelSession();
            state->kernelApplied = 0;
        }
        state->draft = catalog::reroll(state->draft);
        state->original = OriginalSnapshot();
        state->activeCleanedTraces = false;
        state->tracesBackupName.clear();
        state::save(*state);
        done(ok ? "Original values are active" : "Original values restored with warnings");
    }
    if (log) log->progress(1.0);
    if (!kernelOk) {
        outcome.ok = false;
        outcome.error = "Kernel payload could not be restored: " + kernelError +
                        ". Revert again or restart Windows.";
        if (log) log->logFail(outcome.error);
        return outcome;
    }
    outcome.ok = true;
    return outcome;
}

void verify(const Identity &identity, const RealMachineInfo &real, std::vector<std::string> *lines, bool *allMatch,
            int *mismatchCount, bool advanced)
{
    const Identity id = catalog::normalized(identity);
    int mismatches = 0;
    auto check = [&](const char *label, bool ok, const std::string &actual, const std::string &expected) {
        if (!ok) mismatches++;
        if (lines) {
            std::string line = std::string(ok ? "OK   " : "DIFF ") + label + ": " +
                               (actual.empty() ? std::string("(not reported)") : actual);
            if (!ok) line += "   expected " + expected;
            lines->push_back(line);
        }
    };

    check("Machine GUID", equalNoCase(real.machineGuid, id.machineGuid), real.machineGuid, id.machineGuid);
    check("Hostname", equalNoCase(real.hostname, id.hostname), real.hostname, id.hostname);
    check("System Manufacturer", slotMatch(real.systemManufacturer, id.systemManufacturer), real.systemManufacturer,
          id.systemManufacturer);
    check("System Model", slotMatch(real.systemModel, id.systemModel), real.systemModel, id.systemModel);
    check("Serial Number", slotMatch(real.systemSerial, id.serialNumber), real.systemSerial, id.serialNumber);
    check("Board Serial", slotMatch(real.boardSerial, id.boardSerial), real.boardSerial, id.boardSerial);
    check("BIOS Version", slotMatch(real.biosVersion, id.biosVersion), real.biosVersion, id.biosVersion);
    if (advanced) {
        check("CPU Model", slotMatch(real.cpuName, id.cpu.model) ||
                               slotMatch(real.cpuName, catalog::brandString(id.cpu.company, id.cpu.model)),
              real.cpuName, id.cpu.model);
    }
    check("CPU Serial", equalNoCase(real.cpuId, id.cpu.serial), real.cpuId, id.cpu.serial);
    check("RAM Serial", slotMatch(real.ramSerial, id.ram.serial), real.ramSerial, id.ram.serial);
    if (advanced) {
        check("RAM Company", slotMatch(real.ramManufacturer, id.ram.company), real.ramManufacturer, id.ram.company);
        std::string gpuWanted = catalog::brandString(id.gpu.company, id.gpu.model);
        check("GPU Model", slotMatch(real.gpuName, gpuWanted) || slotMatch(real.gpuName, id.gpu.model), real.gpuName,
              gpuWanted);
    }
    {
        bool macOk = equalNoCase(real.primaryMac, id.macAddress);
        for (const auto &a : real.adapters) {
            if (equalNoCase(a.mac, id.macAddress)) macOk = true;
        }
        check("MAC Address", macOk, real.primaryMac, id.macAddress);
    }
    {
        bool diskOk = false;
        std::string actual;
        for (const auto &d : real.disks) {
            if (actual.empty()) actual = d.serial + " / " + d.model;
            if (slotMatch(d.serial, id.ssd.serial)) diskOk = true;
        }
        check("SSD Serial", diskOk, actual, id.ssd.serial);
    }
    if (allMatch) *allMatch = mismatches == 0;
    if (mismatchCount) *mismatchCount = mismatches;
}

}  // namespace flow
}  // namespace wraith
