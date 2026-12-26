#include "app.h"

#include <thread>

#include "../Core/byovd.h"
#include "../Core/paths.h"
#include "../Core/registry_util.h"
#include "../Core/roblox.h"
#include "ui.h"

namespace wraith {

std::wstring toW(const std::string &s) { return ui::widen(s); }
std::string toA(const std::wstring &s) { return ui::narrow(s); }

std::wstring fieldValue(const Identity &id, int field)
{
    switch (field) {
    case CF_MACHINE_GUID: return toW(id.machineGuid);
    case CF_SERIAL: return toW(id.serialNumber);
    case CF_MAC: return toW(id.macAddress);
    case CF_HOSTNAME: return toW(id.hostname);
    case CF_SYS_MANUFACTURER: return toW(id.systemManufacturer);
    case CF_SYS_MODEL: return toW(id.systemModel);
    case CF_BOARD_SERIAL: return toW(id.boardSerial);
    case CF_BIOS_VERSION: return toW(id.biosVersion);
    case CF_BIOS_DATE: return toW(id.biosDate);
    case CF_CPU_COMPANY: return toW(id.cpu.company);
    case CF_CPU_MODEL: return toW(id.cpu.model);
    case CF_CPU_SERIAL: return toW(id.cpu.serial);
    case CF_GPU_COMPANY: return toW(id.gpu.company);
    case CF_GPU_MODEL: return toW(id.gpu.model);
    case CF_GPU_SERIAL: return toW(id.gpu.serial);
    case CF_RAM_COMPANY: return toW(id.ram.company);
    case CF_RAM_MODEL: return toW(id.ram.model);
    case CF_RAM_SIZE: return std::to_wstring(id.ramSizeGB);
    case CF_RAM_SERIAL: return toW(id.ram.serial);
    case CF_SSD_COMPANY: return toW(id.ssd.company);
    case CF_SSD_MODEL: return toW(id.ssd.model);
    case CF_SSD_SERIAL: return toW(id.ssd.serial);
    case CF_BATTERY_COMPANY: return toW(id.battery.company);
    case CF_BATTERY_MODEL: return toW(id.battery.model);
    case CF_BATTERY_SERIAL: return toW(id.battery.serial);
    default: return L"";
    }
}

static HardwarePart *partFor(Identity &id, int field)
{
    if (field >= CF_CPU_COMPANY && field <= CF_CPU_SERIAL) return &id.cpu;
    if (field >= CF_GPU_COMPANY && field <= CF_GPU_SERIAL) return &id.gpu;
    if (field >= CF_RAM_COMPANY && field <= CF_RAM_SERIAL) return &id.ram;
    if (field >= CF_SSD_COMPANY && field <= CF_SSD_SERIAL) return &id.ssd;
    if (field >= CF_BATTERY_COMPANY && field <= CF_BATTERY_SERIAL) return &id.battery;
    return nullptr;
}

void setFieldValue(Identity &id, int field, const std::wstring &value)
{
    std::string v = toA(value);
    switch (field) {
    case CF_MACHINE_GUID: id.machineGuid = v; return;
    case CF_SERIAL: id.serialNumber = v; return;
    case CF_MAC: id.macAddress = v; return;
    case CF_HOSTNAME: id.hostname = v; return;
    case CF_SYS_MANUFACTURER: id.systemManufacturer = v; return;
    case CF_SYS_MODEL: id.systemModel = v; return;
    case CF_BOARD_SERIAL: id.boardSerial = v; return;
    case CF_BIOS_VERSION: id.biosVersion = v; return;
    case CF_BIOS_DATE: id.biosDate = v; return;
    case CF_RAM_SIZE: {
        int n = _wtoi(value.c_str());
        if (n > 0) id.ramSizeGB = n;
        return;
    }
    default: break;
    }
    HardwarePart *part = partFor(id, field);
    if (!part) return;
    int offset = 0;
    if (field >= CF_CPU_COMPANY && field <= CF_CPU_SERIAL) offset = field - CF_CPU_COMPANY;
    else if (field >= CF_GPU_COMPANY && field <= CF_GPU_SERIAL) offset = field - CF_GPU_COMPANY;
    else if (field >= CF_RAM_COMPANY && field <= CF_RAM_SERIAL) offset = field - CF_RAM_COMPANY;
    else if (field >= CF_SSD_COMPANY && field <= CF_SSD_SERIAL) offset = field - CF_SSD_COMPANY;
    else if (field >= CF_BATTERY_COMPANY && field <= CF_BATTERY_SERIAL) offset = field - CF_BATTERY_COMPANY;
    if (offset == 0) part->company = v;
    else if (offset == 1) part->model = v;
    else if (offset == 2) part->serial = v;
}

bool fieldRerollable(int field)
{
    switch (field) {
    case CF_MACHINE_GUID:
    case CF_SERIAL:
    case CF_MAC:
    case CF_HOSTNAME:
    case CF_BOARD_SERIAL:
    case CF_BIOS_VERSION:
    case CF_BIOS_DATE:
    case CF_CPU_SERIAL:
    case CF_GPU_SERIAL:
    case CF_RAM_SERIAL:
    case CF_SSD_SERIAL:
    case CF_BATTERY_SERIAL:
        return true;
    default:
        return false;
    }
}

/* ------------------------------------------------------------------ */

const Identity &AppModel::editableIdentity() const
{
    return state.active ? state.activeIdentity : state.draft;
}

void AppModel::init(HWND window)
{
    hwnd_ = window;
    hwnd = window;
    paths::ensureDirectories();
    state::load(&state);
    state::loadAccounts(&accounts);
    realInfo = machineinfo::probe();
    refreshEnvironment();
    {
        std::string message = flow::bootCheck(&state);
        if (!message.empty()) setBanner(0, toW(message));
    }
    dirty = true;
}

void AppModel::refreshEnvironment()
{
    envInfo = EnvironmentInfo();
    DWORD enabled = 0;
    envInfo.hvci = reg::readDword(HKEY_LOCAL_MACHINE,
                                  L"SYSTEM\\CurrentControlSet\\Control\\DeviceGuard\\Scenarios\\HypervisorEnforcedCodeIntegrity",
                                  L"Enabled", &enabled) &&
                   enabled == 1;
    DWORD secure = 0;
    envInfo.secureBoot = reg::readDword(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State",
                                        L"UEFISecureBootEnabled", &secure) &&
                        secure == 1;
    envInfo.vulnerableDriver = paths::fileExists(byovd::defaultVulnerableDriverPath());
    envInfo.payload = paths::fileExists(byovd::defaultPayloadPath());
    envInfo.realDriver = paths::fileExists(byovd::defaultRealDriverPath());
}

void AppModel::refreshMachineInfo() { realInfo = machineinfo::probe(); }

void AppModel::setBanner(int kind, const std::wstring &text)
{
    banner.active = true;
    banner.kind = kind;
    banner.text = text;
    banner.expires = GetTickCount64() + (kind == 2 ? 12000 : 6000);
    dirty = true;
}

void AppModel::dismissBanner()
{
    banner.active = false;
    dirty = true;
}

void AppModel::pushFlowEvent(const FlowEvent &ev)
{
    {
        std::lock_guard<std::mutex> lock(flowMutex_);
        flowEvents_.push_back(ev);
    }
    if (hwnd_) PostMessage(hwnd_, WM_APP_FLOW, 0, 0);
}

void AppModel::tick()
{
    std::vector<FlowEvent> events;
    {
        std::lock_guard<std::mutex> lock(flowMutex_);
        events.swap(flowEvents_);
    }
    for (const FlowEvent &ev : events) {
        if (ev.type == 0) {
            FlowLogItem item;
            item.text = ev.text;
            item.state = 0;
            flow.logs.push_back(item);
        } else if (ev.type == 1) {
            if (!flow.logs.empty()) {
                flow.logs.back().state = 1;
                flow.logs.back().detail = ev.text;
            }
        } else if (ev.type == 2) {
            if (!flow.logs.empty()) {
                flow.logs.back().state = 2;
                flow.logs.back().detail = ev.text;
            }
        } else if (ev.type == 3) {
            flow.progress = ev.value;
        }
        dirty = true;
    }

    std::vector<WorkerResult> results;
    {
        std::lock_guard<std::mutex> lock(workerMutex_);
        results.swap(workerResults_);
    }
    for (WorkerResult &r : results) {
        handleWorkerResult(r);
    }

    if (banner.active && GetTickCount64() > banner.expires) {
        banner.active = false;
        dirty = true;
    }

}

void AppModel::handleWorkerResult(WorkerResult &r)
{
    if (r.kind == 10 || r.kind == 11) {
        busy = false;
        if (r.hasState) state = r.state;
        flow.phase = r.ok ? 1 : 2;
        if (!r.ok) {
            flow.error = r.error;
            if (!flow.logs.empty() && flow.logs.back().state == 0) {
                flow.logs.back().state = 2;
                flow.logs.back().detail = r.error;
            }
        } else {
            flow.progress = 1.0;
            if (flow.kind == 0) acknowledged = false;
        }
        refreshEnvironment();
        if (r.kind == 11) {
            if (r.ok) {
                hasFlow = false;
                setBanner(1, L"Spoof reverted. Your real machine values are back.");
            } else {
                setBanner(2, r.error);
            }
        }
        dirty = true;
    } else if (r.kind == 20 || (r.kind == 21 && r.hasProbe)) {
        if (r.hasProbe) {
            probeReport = r.probe;
            hasProbeReport = true;
        }
        probeSummary = r.message;
    } else if (r.kind == 21) {
        refreshEnvironment();
        if (!r.message.empty()) setBanner(r.ok ? 1 : 2, r.message);
        dirty = true;
    } else if (r.kind == 30) {
        accountBusy = false;
        if (r.ok && r.hasAccount) {
            bool updated = false;
            for (RobloxAccount &a : accounts) {
                if (a.id == r.account.id) {
                    RobloxAccount merged = r.account;
                    if (!a.addedAt.empty()) merged.addedAt = a.addedAt;
                    merged.lastLaunchedAt = a.lastLaunchedAt;
                    a = merged;
                    updated = true;
                }
            }
            if (!updated) accounts.push_back(r.account);
            state::saveAccounts(accounts);
            accountMessage.clear();
            dialog = 0;
            setBanner(1, L"Roblox account added: " + toW(r.account.displayName) + L" (@" + toW(r.account.username) + L")");
        } else {
            accountMessage = r.error;
        }
        dirty = true;
    }
}

void AppModel::beginSpoof()
{
    if (busy) return;
    std::string err = catalog::firstError(state.draft, state.advancedHardwareEnabled, realInfo.hasBattery);
    if (!err.empty()) {
        hasFlow = true;
        flow = FlowState();
        flow.kind = 0;
        flow.phase = 2;
        flow.title = L"Spoofing this PC";
        flow.error = toW("A spoofable value is invalid. Open Customize Value and fix it: " + err);
        dirty = true;
        return;
    }
    startFlow(0);
}

void AppModel::beginRevert()
{
    if (busy || !state.active) return;
    startFlow(1);
}

void AppModel::dismissFlow()
{
    if (!hasFlow) return;
    if (flow.phase == 1 && flow.kind == 0) {
        hasFlow = false;
    } else if (flow.phase == 2) {
        hasFlow = false;
    }
    dirty = true;
}

void AppModel::startFlow(int kind)
{
    busy = true;
    hasFlow = true;
    acknowledged = false;
    flow = FlowState();
    flow.kind = kind;
    flow.phase = 0;
    flow.progress = 0.02;
    flow.title = kind == 0 ? L"Spoofing this PC" : L"Reverting changes";
    State localState = state;
    RealMachineInfo localReal = realInfo;
    HWND wnd = hwnd_;
    std::thread([this, wnd, kind, localState, localReal]() mutable {
        struct Logger : FlowLogger {
            AppModel *model = nullptr;
            void logBegin(const std::string &t) override { model->pushFlowEvent({0, toW(t), 0}); }
            void logDone(const std::string &t) override { model->pushFlowEvent({1, toW(t), 0}); }
            void logFail(const std::string &t) override { model->pushFlowEvent({2, toW(t), 0}); }
            void progress(double v) override { model->pushFlowEvent({3, L"", v}); }
        } logger;
        logger.model = this;
        FlowOutcome outcome = kind == 0 ? flow::spoof(&localState, localReal, &logger) : flow::revert(&localState, &logger);
        WorkerResult res;
        res.kind = 10 + kind;
        res.ok = outcome.ok;
        res.error = toW(outcome.error);
        res.state = localState;
        res.hasState = true;
        {
            std::lock_guard<std::mutex> lock(workerMutex_);
            workerResults_.push_back(res);
        }
        if (wnd) PostMessage(wnd, WM_APP_WORKER, 0, 0);
    }).detach();
    dirty = true;
}

void AppModel::startProbe()
{
    probeSummary = L"Probing the kernel path through the vulnerable driver…";
    HWND wnd = hwnd_;
    std::thread([this, wnd]() {
        WorkerResult res;
        res.kind = 20;
        byovd::ProbeReport report;
        std::string error;
        bool ran = flow::probeKernel(&report, &error);
        std::wstring summary;
        auto line = [&](const std::wstring &s) { summary += (summary.empty() ? L"" : L"\n") + s; };
        if (!ran) {
            res.error = toW(error.empty() ? "the vulnerable driver could not be loaded" : error);
            summary = res.error;
        } else {
            res.ok = report.tableValid;
            res.hasProbe = true;
            res.probe = report;
            line(L"vulnerable driver: loaded (\\.\\Nal)");
            line(std::wstring(L"ntoskrnl: ") + (report.ntoskrnlFound ? L"found" : L"missing"));
            line(std::wstring(L"SMBIOS patterns: ") + (report.smbiosPatternFound ? L"found" : L"not found"));
            if (report.smbiosPatternFound) {
                wchar_t buf[128];
                swprintf(buf, 128, L"SMBIOS table: physical=0x%llX length=%u structures=%u", report.physical,
                         report.smbiosLength, report.smbiosStructures);
                line(buf);
            }
            line(std::wstring(L"table validated: ") + (report.tableValid ? L"yes" : L"no"));
            line(toW(report.notes));
        }
        res.message = summary;
        {
            std::lock_guard<std::mutex> lock(workerMutex_);
            workerResults_.push_back(res);
        }
        if (wnd) PostMessage(wnd, WM_APP_WORKER, 0, 0);
    }).detach();
    dirty = true;
}

void AppModel::startBootCheck()
{
    HWND wnd = hwnd_;
    std::thread([this, wnd]() {
        WorkerResult res;
        res.kind = 21;
        std::string message = flow::bootCheck(&state);
        res.ok = true;
        res.message = message.empty() ? L"Nothing to restore." : toW(message);
        {
            std::lock_guard<std::mutex> lock(workerMutex_);
            workerResults_.push_back(res);
        }
        if (wnd) PostMessage(wnd, WM_APP_WORKER, 0, 0);
    }).detach();
    dirty = true;
}

void AppModel::startImportAccount(const std::string &cookieRaw)
{
    if (accountBusy) return;
    accountBusy = true;
    accountMessage = L"Checking the cookie with Roblox…";
    HWND wnd = hwnd_;
    std::thread([this, wnd, cookieRaw]() {
        WorkerResult res;
        res.kind = 30;
        std::string cookie = accounts::normalizeCookie(cookieRaw);
        std::string error;
        accounts::Profile profile;
        if (cookie.empty()) {
            res.error = L"That doesn't look like a valid .ROBLOSECURITY cookie.";
        } else if (!accounts::fetchProfile(cookie, &profile, &error)) {
            res.error = toW(error);
        } else {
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
            res.ok = true;
            res.hasAccount = true;
            res.account = acc;
        }
        {
            std::lock_guard<std::mutex> lock(workerMutex_);
            workerResults_.push_back(res);
        }
        if (wnd) PostMessage(wnd, WM_APP_WORKER, 0, 0);
    }).detach();
    dirty = true;
}

void AppModel::launchRoblox(const RobloxAccount *account)
{
    if (isLaunching) return;
    std::string error;
    if (!roblox::launch(&error)) {
        setBanner(2, toW(error));
        return;
    }
    std::wstring who = account ? toW(account->displayName) : L"Roblox";
    for (RobloxAccount &a : accounts) {
        if (account && a.id == account->id) a.lastLaunchedAt = catalog::isoNow();
    }
    if (account) state::saveAccounts(accounts);
    if (state.active) {
        setBanner(1, L"Roblox opened as " + who + L" — home screen with your spoofed identity.");
    } else {
        setBanner(0, L"Roblox opened as " + who + L". Start a spoof first to launch with a new identity.");
    }
    if (hasFlow && flow.phase == 1 && flow.kind == 0) hasFlow = false;
    dirty = true;
}

void AppModel::removeAccount(long long id)
{
    for (size_t i = 0; i < accounts.size(); i++) {
        if (accounts[i].id == id) {
            if (!accounts[i].avatarFile.empty()) {
                paths::removeFile(paths::join(paths::avatarsDir(), accounts[i].avatarFile));
            }
            accounts.erase(accounts.begin() + (long)i);
            break;
        }
    }
    state::saveAccounts(accounts);
    dirty = true;
}

void AppModel::openCustomize()
{
    editIdentity = catalog::normalized(state.draft);
    editAdvancedEnabled = state.advancedHardwareEnabled;
    editingField = -1;
    editBuffer.clear();
    dialog = 1;
    dirty = true;
}

void AppModel::syncEditBufferToIdentity()
{
    if (editingField >= 0 && editingField < CF_COUNT) {
        setFieldValue(editIdentity, editingField, editBuffer);
    }
}

void AppModel::closeCustomize(bool save)
{
    syncEditBufferToIdentity();
    editingField = -1;
    editBuffer.clear();
    if (!save) {
        dialog = 0;
        dirty = true;
        return;
    }
    Identity normalized = catalog::normalized(editIdentity);
    std::string err = catalog::firstError(normalized, editAdvancedEnabled, realInfo.hasBattery);
    if (!err.empty()) {
        setBanner(2, toW(err));
        dirty = true;
        return;
    }
    normalized.id = state.draft.id;
    normalized.createdAt = state.draft.createdAt;
    state.draft = normalized;
    state.advancedHardwareEnabled = editAdvancedEnabled;
    state::save(state);
    dialog = 0;
    if (state.active) {
        setBanner(1, L"Values saved — spoof again to apply them. The active spoof keeps its current values.");
    } else {
        setBanner(1, L"Values saved.");
    }
}

void AppModel::randomizeEdit()
{
    editingField = -1;
    editBuffer.clear();
    editIdentity = catalog::reroll(catalog::normalized(editIdentity));
    dirty = true;
}

}  // namespace wraith
