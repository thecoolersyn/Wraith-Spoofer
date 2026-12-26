/* Wraith Spoofer for Windows — GUI application model. */
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <mutex>
#include <string>
#include <vector>

#include "../Core/accounts.h"
#include "../Core/byovd.h"
#include "../Core/catalog.h"
#include "../Core/flow.h"
#include "../Core/machine_info.h"
#include "../Core/state.h"

namespace wraith {

const UINT WM_APP_FLOW = WM_APP + 1;
const UINT WM_APP_WORKER = WM_APP + 2;

struct FlowLogItem {
    std::wstring text;
    std::wstring detail;
    int state = 0; /* 0 running, 1 done, 2 failed */
};

struct FlowState {
    int kind = 0;  /* 0 spoof, 1 revert */
    int phase = 0; /* 0 running, 1 success, 2 failed */
    double progress = 0;
    std::vector<FlowLogItem> logs;
    std::wstring title;
    std::wstring error;
};

struct Banner {
    bool active = false;
    int kind = 0; /* 0 info, 1 success, 2 error */
    std::wstring text;
    unsigned long long expires = 0;
};

struct FlowEvent {
    int type = 0; /* 0 begin, 1 done, 2 fail, 3 progress */
    std::wstring text;
    double value = 0;
};

struct WorkerResult {
    int kind = 0;
    /* 10 = spoof flow, 11 = revert flow, 20 = probe, 21 = driver op, 30 = account import */
    bool ok = false;
    std::wstring error;
    std::wstring message;
    std::vector<std::wstring> lines;
    State state;
    bool hasState = false;
    byovd::ProbeReport probe{};
    bool hasProbe = false;
    RobloxAccount account;
    bool hasAccount = false;
};

std::wstring toW(const std::string &s);
std::string toA(const std::wstring &s);

/* What the Settings sheet shows about the machine and the bundled files. */
struct EnvironmentInfo {
    bool hvci = false;
    bool secureBoot = false;
    bool vulnerableDriver = false; /* drivers\iQVW64.SYS present   */
    bool payload = false;          /* WraithPayload.sys present     */
    bool realDriver = false;       /* drivers\HyperionSpoofer-Driver.sys present */
};

/* Editable fields of the Customize Value dialog (order matches the UI). */
enum CustomField {
    CF_MACHINE_GUID = 0,
    CF_SERIAL,
    CF_MAC,
    CF_HOSTNAME,
    CF_SYS_MANUFACTURER,
    CF_SYS_MODEL,
    CF_BOARD_SERIAL,
    CF_BIOS_VERSION,
    CF_BIOS_DATE,
    CF_CPU_COMPANY,
    CF_CPU_MODEL,
    CF_CPU_SERIAL,
    CF_GPU_COMPANY,
    CF_GPU_MODEL,
    CF_GPU_SERIAL,
    CF_RAM_COMPANY,
    CF_RAM_MODEL,
    CF_RAM_SIZE,
    CF_RAM_SERIAL,
    CF_SSD_COMPANY,
    CF_SSD_MODEL,
    CF_SSD_SERIAL,
    CF_BATTERY_COMPANY,
    CF_BATTERY_MODEL,
    CF_BATTERY_SERIAL,
    CF_COUNT
};

std::wstring fieldValue(const Identity &id, int field);
void setFieldValue(Identity &id, int field, const std::wstring &value);
bool fieldRerollable(int field);

class AppModel {
public:
    State state;
    RealMachineInfo realInfo;
    std::vector<RobloxAccount> accounts;
    EnvironmentInfo envInfo;
    byovd::ProbeReport probeReport{};
    bool hasProbeReport = false;
    std::wstring probeSummary;

    int tab = 0; /* 0 spoof, 1 accounts */
    bool acknowledged = false;
    int dialog = 0; /* 0 none, 1 customize, 2 settings, 3 cookie import */
    bool showReSpoofConfirm = false;
    FlowState flow;
    bool hasFlow = false;
    Banner banner;
    bool isLaunching = false;
    bool busy = false;
    bool accountBusy = false;
    std::wstring accountMessage;
    Identity editIdentity;
    bool editAdvancedEnabled = false;
    int editingField = -1; /* index into the customize field list */
    std::wstring editBuffer;
    std::wstring statusLine;
    HWND hwnd = nullptr;
    bool dirty = true;

    void init(HWND window);
    void tick();
    void refreshEnvironment();

    /* user actions */
    void beginSpoof();
    void beginRevert();
    void dismissFlow();
    void launchRoblox(const RobloxAccount *account);
    void removeAccount(long long id);
    void openCustomize();
    void closeCustomize(bool save);
    void randomizeEdit();
    void setBanner(int kind, const std::wstring &text);
    void dismissBanner();
    void refreshMachineInfo();
    void syncEditBufferToIdentity();

    /* worker entry points */
    void startFlow(int kind);
    void startProbe();
    void startBootCheck();
    void startImportAccount(const std::string &cookieRaw);

    const Identity &editableIdentity() const;
    bool hasActive() const { return state.active; }

private:
    HWND hwnd_ = nullptr;
    std::mutex flowMutex_;
    std::vector<FlowEvent> flowEvents_;
    std::mutex workerMutex_;
    std::vector<WorkerResult> workerResults_;
    void pushFlowEvent(const FlowEvent &ev);
    void handleWorkerResult(WorkerResult &r);
};

}  // namespace wraith
