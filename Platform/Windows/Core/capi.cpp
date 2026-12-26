#include "capi.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../shared/wraith_logic.h"
#include "accounts.h"
#include "byovd.h"
#include "catalog.h"
#include "flow.h"
#include "json.h"
#include "machine_info.h"
#include "paths.h"
#include "registry_util.h"
#include "roblox.h"
#include "state.h"

namespace {

using namespace wraith;

/* Field indices for wapi_reroll_field (same order as the identity form). */
enum Field {
    FIELD_MACHINE_GUID = 0,
    FIELD_SERIAL,
    FIELD_MAC,
    FIELD_HOSTNAME,
    FIELD_SYS_MANUFACTURER,
    FIELD_SYS_MODEL,
    FIELD_BOARD_SERIAL,
    FIELD_BIOS_VERSION,
    FIELD_BIOS_DATE,
    FIELD_CPU_COMPANY,
    FIELD_CPU_MODEL,
    FIELD_CPU_SERIAL,
    FIELD_GPU_COMPANY,
    FIELD_GPU_MODEL,
    FIELD_GPU_SERIAL,
    FIELD_RAM_COMPANY,
    FIELD_RAM_MODEL,
    FIELD_RAM_SIZE,
    FIELD_RAM_SERIAL,
    FIELD_SSD_COMPANY,
    FIELD_SSD_MODEL,
    FIELD_SSD_SERIAL,
    FIELD_BATTERY_COMPANY,
    FIELD_BATTERY_MODEL,
    FIELD_BATTERY_SERIAL,
    FIELD_COUNT
};

struct Backend {
    std::mutex mutex;
    State state;
    RealMachineInfo real;
    std::vector<RobloxAccount> accounts;
    bool initialized = false;
    bool busy = false;
    std::string startupMessage;
};

Backend g_backend;
std::mutex g_cbMutex;
wapi_event_cb g_cb = nullptr;
void *g_cbUser = nullptr;

char *dupString(const std::string &s)
{
    char *p = (char *)std::malloc(s.size() + 1);
    if (!p) return nullptr;
    std::memcpy(p, s.data(), s.size());
    p[s.size()] = 0;
    return p;
}

void emitEvent(int kind, const std::string &text, double value)
{
    wapi_event_cb cb = nullptr;
    void *user = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_cbMutex);
        cb = g_cb;
        user = g_cbUser;
    }
    if (cb) cb(kind, text.c_str(), value, user);
}

Json accountMeta(const RobloxAccount &a)
{
    Json e = Json::object();
    e.set("id", (long long)a.id);
    e.set("username", a.username);
    e.set("displayName", a.displayName);
    e.set("avatarFile", a.avatarFile);
    e.set("addedAt", a.addedAt);
    e.set("lastLaunchedAt", a.lastLaunchedAt);
    return e;
}

std::string snapshotLocked()
{
    const Identity &editable = g_backend.state.active ? g_backend.state.activeIdentity : g_backend.state.draft;
    Json root = Json::object();
    root.set("identity", Json::parse(state::encodeIdentity(editable)));
    root.set("draft", Json::parse(state::encodeIdentity(g_backend.state.draft)));
    root.set("active", g_backend.state.active);
    root.set("advanced", g_backend.state.advancedHardwareEnabled);
    root.set("cleanTraces", g_backend.state.cleanTraces);
    root.set("deepDisk", g_backend.state.deepDisk);
    root.set("kernelValid", g_backend.state.kernel.valid);
    root.set("kernelApplied", (long long)g_backend.state.kernelApplied);
    root.set("hasBattery", g_backend.real.hasBattery);
    root.set("primaryAdapter", g_backend.real.primaryAdapter);
    root.set("dataFolder", paths::programData());
    root.set("avatarsDir", paths::avatarsDir());
    root.set("bootMessage", g_backend.startupMessage);
    g_backend.startupMessage.clear();

    Json env = Json::object();
    DWORD enabled = 0;
    DWORD sb = 0;
    env.set("hvci", reg::readDword(HKEY_LOCAL_MACHINE,
                                   L"SYSTEM\\CurrentControlSet\\Control\\DeviceGuard\\Scenarios\\HypervisorEnforcedCodeIntegrity",
                                   L"Enabled", &enabled) &&
                        enabled == 1);
    env.set("secureBoot", reg::readDword(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State",
                                         L"UEFISecureBootEnabled", &sb) &&
                              sb == 1);
    env.set("vulnerableDriver", paths::fileExists(byovd::defaultVulnerableDriverPath()));
    env.set("payload", paths::fileExists(byovd::defaultPayloadPath()));
    env.set("realDriver", paths::fileExists(byovd::defaultRealDriverPath()));
    root.set("env", env);

    Json accounts = Json::array();
    for (const auto &a : g_backend.accounts) accounts.push(accountMeta(a));
    root.set("accounts", accounts);
    return root.dump();
}

HardwarePart *partForKind(Identity &id, int kind)
{
    switch (kind) {
    case 0: return &id.cpu;
    case 1: return &id.gpu;
    case 2: return &id.ram;
    case 3: return &id.ssd;
    default: return &id.battery;
    }
}

int startFlow(int kind)
{
    State localState;
    RealMachineInfo localReal;
    {
        std::lock_guard<std::mutex> lock(g_backend.mutex);
        if (g_backend.busy) return 1;
        g_backend.busy = true;
        localState = g_backend.state;
        localReal = g_backend.real;
    }
    std::thread([kind, localState, localReal]() mutable {
        struct Logger : FlowLogger {
            void logBegin(const std::string &t) override { emitEvent(0, t, 0); }
            void logDone(const std::string &t) override { emitEvent(1, t, 0); }
            void logFail(const std::string &t) override { emitEvent(2, t, 0); }
            void progress(double v) override { emitEvent(3, "", v); }
        } logger;
        FlowOutcome outcome =
            kind == 0 ? flow::spoof(&localState, localReal, &logger) : flow::revert(&localState, &logger);
        {
            std::lock_guard<std::mutex> lock(g_backend.mutex);
            g_backend.state = localState;
            g_backend.busy = false;
        }
        emitEvent(outcome.ok ? 4 : 5, outcome.error, 0);
    }).detach();
    return 0;
}

}  // namespace

extern "C" {

void wapi_set_event_callback(wapi_event_cb cb, void *user)
{
    std::lock_guard<std::mutex> lock(g_cbMutex);
    g_cb = cb;
    g_cbUser = user;
}

void wapi_free(void *ptr) { std::free(ptr); }

int wapi_init(void)
{
    std::lock_guard<std::mutex> lock(g_backend.mutex);
    if (g_backend.initialized) return 0;
    paths::ensureDirectories();
    state::load(&g_backend.state);
    state::loadAccounts(&g_backend.accounts);
    g_backend.real = machineinfo::probe();
    std::string message = flow::bootCheck(&g_backend.state);
    if (!message.empty()) g_backend.startupMessage = message;
    g_backend.initialized = true;
    return 1;
}

char *wapi_snapshot(void)
{
    std::lock_guard<std::mutex> lock(g_backend.mutex);
    return dupString(snapshotLocked());
}

char *wapi_set_flag(const char *name, int value)
{
    if (!name) return dupString("");
    std::lock_guard<std::mutex> lock(g_backend.mutex);
    std::string key = name;
    if (key == "cleanTraces") {
        g_backend.state.cleanTraces = value != 0;
    } else if (key == "deepDisk") {
        g_backend.state.deepDisk = value != 0;
    }
    state::save(g_backend.state);
    return dupString("");
}

int wapi_field_count(void) { return FIELD_COUNT; }

char *wapi_validate_identity(const char *identity_json, int advanced, int has_battery)
{
    Identity id;
    if (!identity_json || !state::decodeIdentity(identity_json, &id)) {
        return dupString("Invalid identity data.");
    }
    return dupString(catalog::firstError(catalog::normalized(id), advanced != 0, has_battery != 0));
}

char *wapi_save_customization(const char *identity_json, int advanced)
{
    Identity id;
    if (!identity_json || !state::decodeIdentity(identity_json, &id)) {
        return dupString("Invalid identity data.");
    }
    std::lock_guard<std::mutex> lock(g_backend.mutex);
    Identity normalized = catalog::normalized(id);
    std::string err = catalog::firstError(normalized, advanced != 0, g_backend.real.hasBattery);
    if (!err.empty()) return dupString(err);
    normalized.id = g_backend.state.draft.id;
    normalized.createdAt = g_backend.state.draft.createdAt;
    g_backend.state.draft = normalized;
    g_backend.state.advancedHardwareEnabled = advanced != 0;
    state::save(g_backend.state);
    return dupString("");
}

char *wapi_reroll_field(const char *identity_json, int field)
{
    Identity id;
    if (!identity_json || !state::decodeIdentity(identity_json, &id)) return dupString("{}");
    char buf[128];
    switch (field) {
    case FIELD_MACHINE_GUID:
        wraith_gen_uuid(buf);
        id.machineGuid = buf;
        break;
    case FIELD_MAC:
        wraith_gen_mac(buf);
        id.macAddress = buf;
        break;
    case FIELD_HOSTNAME:
        wraith_gen_hostname("DESKTOP", buf, sizeof(buf));
        id.hostname = buf;
        break;
    case FIELD_CPU_SERIAL:
        wraith_gen_processor_id(buf);
        id.cpu.serial = buf;
        break;
    case FIELD_BIOS_VERSION:
        id.biosVersion = catalog::biosVersionFor(id.systemManufacturer);
        break;
    case FIELD_BIOS_DATE:
        wraith_gen_bios_date(buf);
        id.biosDate = buf;
        break;
    case FIELD_SERIAL:
        wraith_gen_serial(buf, sizeof(buf));
        id.serialNumber = buf;
        break;
    case FIELD_BOARD_SERIAL:
        wraith_gen_serial(buf, sizeof(buf));
        id.boardSerial = buf;
        break;
    case FIELD_GPU_SERIAL:
        wraith_gen_serial(buf, sizeof(buf));
        id.gpu.serial = buf;
        break;
    case FIELD_RAM_SERIAL:
        wraith_gen_serial(buf, sizeof(buf));
        id.ram.serial = buf;
        break;
    case FIELD_SSD_SERIAL:
        wraith_gen_serial(buf, sizeof(buf));
        id.ssd.serial = buf;
        break;
    case FIELD_BATTERY_SERIAL:
        wraith_gen_serial(buf, sizeof(buf));
        id.battery.serial = buf;
        break;
    default:
        break;
    }
    return dupString(state::encodeIdentity(id));
}

char *wapi_apply_preset(const char *identity_json, int kind, int index)
{
    Identity id;
    if (!identity_json || !state::decodeIdentity(identity_json, &id)) return dupString("{}");
    if (kind < 0 || kind > 4) return dupString(state::encodeIdentity(id));
    HardwareKind hk = kind == 0   ? HardwareKind::Cpu
                      : kind == 1 ? HardwareKind::Gpu
                      : kind == 2 ? HardwareKind::Ram
                      : kind == 3 ? HardwareKind::Ssd
                                  : HardwareKind::Battery;
    const auto &presets = catalog::presets(hk);
    if (index < 0 || index >= (int)presets.size()) return dupString(state::encodeIdentity(id));
    const CompanyPreset &p = presets[index];
    HardwarePart &part = *partForKind(id, kind);
    part.company = p.company;
    if (!p.models.empty()) {
        uint8_t r[4] = {};
        wraith_random_bytes(r, sizeof(r));
        uint32_t v = (uint32_t)r[0] | ((uint32_t)r[1] << 8) | ((uint32_t)r[2] << 16) | ((uint32_t)r[3] << 24);
        part.model = p.models[v % p.models.size()];
    }
    return dupString(state::encodeIdentity(id));
}

char *wapi_randomize_identity(const char *identity_json)
{
    Identity id;
    if (!identity_json || !state::decodeIdentity(identity_json, &id)) return dupString("{}");
    return dupString(state::encodeIdentity(catalog::reroll(catalog::normalized(id))));
}

char *wapi_presets(void)
{
    Json out = Json::array();
    const HardwareKind kinds[5] = {HardwareKind::Cpu, HardwareKind::Gpu, HardwareKind::Ram, HardwareKind::Ssd,
                                   HardwareKind::Battery};
    for (int k = 0; k < 5; k++) {
        Json list = Json::array();
        for (const auto &p : catalog::presets(kinds[k])) {
            Json e = Json::object();
            e.set("label", p.label);
            e.set("company", p.company);
            Json models = Json::array();
            for (const auto &m : p.models) models.push(Json(m));
            e.set("models", models);
            list.push(e);
        }
        out.push(list);
    }
    return dupString(out.dump());
}

int wapi_start_spoof(void) { return startFlow(0); }
int wapi_start_revert(void) { return startFlow(1); }

char *wapi_boot_check(void)
{
    std::lock_guard<std::mutex> lock(g_backend.mutex);
    return dupString(flow::bootCheck(&g_backend.state));
}

char *wapi_probe(void)
{
    byovd::ProbeReport report;
    std::string error;
    bool ran = flow::probeKernel(&report, &error);
    std::string text;
    auto line = [&](const std::string &s) { text += (text.empty() ? "" : "\n") + s; };
    Json root = Json::object();
    bool ok = false;
    if (!ran) {
        text = error.empty() ? "the vulnerable driver could not be loaded" : error;
    } else {
        ok = report.tableValid;
        line("vulnerable driver: loaded (\\\\.\\Nal)");
        line(std::string("ntoskrnl: ") + (report.ntoskrnlFound ? "found" : "missing"));
        line(std::string("SMBIOS patterns: ") + (report.smbiosPatternFound ? "found" : "not found"));
        if (report.smbiosPatternFound) {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "SMBIOS table: physical=0x%llX length=%u structures=%u",
                          (unsigned long long)report.physical, report.smbiosLength, report.smbiosStructures);
            line(buf);
        }
        line(std::string("table validated: ") + (report.tableValid ? "yes" : "no"));
        line(report.notes);
    }
    root.set("ran", ran);
    root.set("ok", ok);
    root.set("text", text);
    return dupString(root.dump());
}

char *wapi_import_account(const char *cookie_raw)
{
    Json root = Json::object();
    std::string cookie = accounts::normalizeCookie(cookie_raw ? cookie_raw : "");
    if (cookie.empty()) {
        root.set("ok", false);
        root.set("error", "That doesn't look like a valid .ROBLOSECURITY cookie.");
        return dupString(root.dump());
    }
    accounts::Profile profile;
    std::string error;
    if (!accounts::fetchProfile(cookie, &profile, &error)) {
        root.set("ok", false);
        root.set("error", error);
        return dupString(root.dump());
    }
    RobloxAccount acc;
    acc.id = profile.id;
    acc.username = profile.username;
    acc.displayName = profile.displayName;
    acc.cookie = cookie;
    acc.addedAt = catalog::isoNow();
    std::string png;
    if (accounts::downloadAvatar(profile.id, &png, nullptr) && !png.empty()) {
        paths::ensureDirectories();
        std::string file = std::to_string(profile.id) + ".png";
        if (paths::writeFile(paths::join(paths::avatarsDir(), file), png)) acc.avatarFile = file;
    }
    std::lock_guard<std::mutex> lock(g_backend.mutex);
    bool updated = false;
    RobloxAccount saved = acc;
    for (RobloxAccount &a : g_backend.accounts) {
        if (a.id == acc.id) {
            RobloxAccount merged = acc;
            if (!a.addedAt.empty()) merged.addedAt = a.addedAt;
            merged.lastLaunchedAt = a.lastLaunchedAt;
            a = merged;
            saved = a;
            updated = true;
        }
    }
    if (!updated) g_backend.accounts.push_back(acc);
    state::saveAccounts(g_backend.accounts);
    root.set("ok", true);
    root.set("error", "");
    root.set("account", accountMeta(saved));
    return dupString(root.dump());
}

void wapi_remove_account(long long id)
{
    std::lock_guard<std::mutex> lock(g_backend.mutex);
    for (size_t i = 0; i < g_backend.accounts.size(); i++) {
        if (g_backend.accounts[i].id == id) {
            if (!g_backend.accounts[i].avatarFile.empty()) {
                paths::removeFile(paths::join(paths::avatarsDir(), g_backend.accounts[i].avatarFile));
            }
            g_backend.accounts.erase(g_backend.accounts.begin() + (long long)i);
            break;
        }
    }
    state::saveAccounts(g_backend.accounts);
}

char *wapi_launch_roblox(long long account_id)
{
    Json root = Json::object();
    std::string error;
    if (!roblox::launch(&error)) {
        root.set("ok", false);
        root.set("error", error);
        return dupString(root.dump());
    }
    {
        std::lock_guard<std::mutex> lock(g_backend.mutex);
        for (RobloxAccount &a : g_backend.accounts) {
            if (account_id > 0 && a.id == account_id) a.lastLaunchedAt = catalog::isoNow();
        }
        state::saveAccounts(g_backend.accounts);
    }
    root.set("ok", true);
    root.set("error", "");
    return dupString(root.dump());
}

void wapi_open_data_folder(void)
{
    ShellExecuteW(nullptr, L"open", paths::widen(paths::programData()).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

}  // extern "C"
