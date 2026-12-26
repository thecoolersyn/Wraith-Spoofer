#include "roblox.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#include "json.h"
#include "paths.h"
#include "registry_util.h"

namespace wraith {
namespace roblox {

static bool isRobloxImage(const wchar_t *name)
{
    return _wcsicmp(name, L"RobloxPlayerBeta.exe") == 0 || _wcsicmp(name, L"RobloxPlayerLauncher.exe") == 0 ||
           _wcsicmp(name, L"RobloxCrashHandler.exe") == 0;
}

std::vector<unsigned long> pids()
{
    std::vector<unsigned long> out;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (isRobloxImage(pe.szExeFile)) out.push_back(pe.th32ProcessID);
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return out;
}

bool isRunning() { return !pids().empty(); }

bool terminateAll(std::string *error)
{
    /* Ask every Roblox window to close first, then force what is left. */
    std::vector<unsigned long> list = pids();
    if (list.empty()) return true;
    for (unsigned long pid : list) {
        HANDLE p = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, (DWORD)pid);
        if (!p) continue;
        TerminateProcess(p, 0);
        WaitForSingleObject(p, 3000);
        CloseHandle(p);
    }
    for (int i = 0; i < 30; i++) {
        if (pids().empty()) return true;
        Sleep(100);
    }
    if (error) *error = "Couldn't close every Roblox process. Quit Roblox and try again.";
    return false;
}

static bool findNewestPlayer(std::wstring *exeOut)
{
    if (!exeOut) return false;
    std::wstring versions = paths::widen(paths::join(paths::robloxDir(), "Versions"));
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((versions + L"\\version-*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    std::wstring best;
    ULONGLONG bestTime = 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        std::wstring exe = versions + L"\\" + fd.cFileName + L"\\RobloxPlayerBeta.exe";
        if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        ULONGLONG t = ((ULONGLONG)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
        if (t >= bestTime) {
            bestTime = t;
            best = exe;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (best.empty()) return false;
    *exeOut = best;
    return true;
}

bool launch(std::string *error)
{
    /* Always force-close any running Roblox first so the launch starts clean
       instead of focusing a background/tray player. */
    if (isRunning() && !terminateAll(error)) return false;
    std::wstring exe;
    if (!findNewestPlayer(&exe)) {
        /* fall back to the roblox-player protocol handler */
        HINSTANCE rc = ShellExecuteW(nullptr, L"open", L"roblox://", nullptr, nullptr, SW_SHOWNORMAL);
        if ((INT_PTR)rc > 32) return true;
        if (error) *error = "Roblox isn't installed for this Windows user. Install Roblox Player first.";
        return false;
    }
    std::wstring workDir = exe.substr(0, exe.find_last_of(L'\\'));
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    std::wstring cmd = L"\"" + exe + L"\"";
    std::vector<wchar_t> mutableCmd(cmd.begin(), cmd.end());
    mutableCmd.push_back(0);
    if (!CreateProcessW(exe.c_str(), mutableCmd.data(), nullptr, nullptr, FALSE, 0, nullptr, workDir.c_str(), &si, &pi)) {
        if (error) *error = "Could not launch Roblox: error " + std::to_string(GetLastError());
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

/* ------------------------------------------------------------------ */
/* deleted so Revert (and the boot check) can put everything back.          */
/* ------------------------------------------------------------------ */

struct TraceItem {
    const char *backupName;
    const wchar_t *sourceRel; /* relative to an environment root, see rootKind */
    int rootKind;             /* 0 = %LOCALAPPDATA%, 1 = %TEMP%, 2 = %APPDATA%,
                                 3 = %SystemDrive%\Program Files (x86),
                                 4 = %ProgramData%\Microsoft\Windows\Start Menu\Programs */
};

static const TraceItem kTraceItems[] = {
    {"local-roblox", L"Roblox", 0},
    {"temp-roblox", L"Roblox", 1},
    {"bloxstrap-versions", L"Bloxstrap\\Versions", 0},
    {"fishstrap-versions", L"Fishstrap\\Versions", 0},
    {"roaming-roblox", L"Roblox", 2},
    {"roaming-bloxstrap", L"Bloxstrap", 2},
    {"roaming-fishstrap", L"Fishstrap", 2},
    {"pf-roblox-versions", L"Roblox\\Versions", 3},
    {"lnk-roblox-player", L"Roblox Player.lnk", 4},
    {"lnk-bloxstrap", L"Bloxstrap.lnk", 4},
    {"lnk-fishstrap", L"Fishstrap.lnk", 4},
};

static std::wstring envWide(const wchar_t *name)
{
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetEnvironmentVariableW(name, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    return n > 0 ? std::wstring(buf, n) : std::wstring();
}

static std::wstring widenUtf8(const std::string &utf8)
{
    if (utf8.empty()) return std::wstring();
    int need = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), nullptr, 0);
    std::wstring out((size_t)need, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &out[0], need);
    return out;
}

static std::string narrowUtf8(const std::wstring &wide)
{
    if (wide.empty()) return std::string();
    int need = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
    std::string out((size_t)need, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), &out[0], need, nullptr, nullptr);
    return out;
}

static std::wstring traceRoot(int kind)
{
    switch (kind) {
    case 0: return envWide(L"LOCALAPPDATA");
    case 1: return envWide(L"TEMP");
    case 2: return envWide(L"APPDATA");
    case 3: return envWide(L"ProgramFiles(x86)");
    case 4: return envWide(L"ProgramData") + L"\\Microsoft\\Windows\\Start Menu\\Programs";
    default: return std::wstring();
    }
}

static bool pathExistsW(const std::wstring &path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

static bool isDirW(const std::wstring &path)
{
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

/* MoveFileExW only moves inside one volume; copy + delete as a fallback. */
static bool movePathW(const std::wstring &from, const std::wstring &to, std::vector<std::string> *warnings)
{
    if (!pathExistsW(from)) return true;
    if (MoveFileExW(from.c_str(), to.c_str(), 0) != 0) return true;
    if (!isDirW(from)) {
        std::string data;
        if (paths::readFile(narrowUtf8(from), &data) && paths::writeFile(narrowUtf8(to), data)) {
            paths::removeFile(narrowUtf8(from));
            return true;
        }
    }
    if (warnings) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), " (error %lu)", (unsigned long)GetLastError());
        warnings->push_back("Could not move " + narrowUtf8(from) + buf);
    }
    return false;
}

static std::string backupDirFor(const std::string &name) { return paths::join(paths::backupsDir(), name); }

bool tracesBackupExists(const std::string &backupName)
{
    if (backupName.empty()) return false;
    return pathExistsW(widenUtf8(backupDirFor(backupName)));
}

/* ---- recursive registry tree export/import (values + subkeys) ---------- */

static const int kRegMaxDepth = 8;

static Json exportRegKeyRecursive(HKEY root, const std::wstring &subkey, int depth)
{
    Json node = Json::object();
    Json values = Json::object();
    Json children = Json::object();
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) return node;
    static const char kHex[] = "0123456789abcdef";
    for (DWORD i = 0; i < 1024; i++) {
        wchar_t name[512];
        DWORD nameLen = 512, type = 0, size = 0;
        if (RegEnumValueW(key, i, name, &nameLen, nullptr, &type, nullptr, &size) != ERROR_SUCCESS) break;
        if (size > 1024 * 1024) continue;
        std::wstring wname(name, nameLen);
        if (type == REG_SZ || type == REG_EXPAND_SZ) {
            std::wstring buf(size / sizeof(wchar_t) + 2, L'\0');
            DWORD sz = size;
            if (RegQueryValueExW(key, name, nullptr, &type, (LPBYTE)&buf[0], &sz) != ERROR_SUCCESS) continue;
            buf.resize(wcslen(buf.c_str()));
            values.set(narrowUtf8(wname), std::string(type == REG_EXPAND_SZ ? "expand:" : "sz:") + narrowUtf8(buf));
        } else if (type == REG_DWORD && size == 4) {
            DWORD dword = 0, sz = 4;
            if (RegQueryValueExW(key, name, nullptr, &type, (LPBYTE)&dword, &sz) != ERROR_SUCCESS) continue;
            values.set(narrowUtf8(wname), "dword:" + std::to_string(dword));
        } else if (type == REG_BINARY && size > 0) {
            std::string blob(size, '\0');
            DWORD sz = size;
            if (RegQueryValueExW(key, name, nullptr, &type, (LPBYTE)&blob[0], &sz) != ERROR_SUCCESS) continue;
            std::string hex;
            for (size_t k = 0; k < blob.size(); k++) {
                hex.push_back(kHex[(blob[k] >> 4) & 0xF]);
                hex.push_back(kHex[blob[k] & 0xF]);
            }
            values.set(narrowUtf8(wname), "hex:" + hex);
        }
    }
    if (depth < kRegMaxDepth) {
        for (DWORD i = 0; i < 512; i++) {
            wchar_t name[256];
            DWORD nameLen = 256;
            if (RegEnumKeyExW(key, i, name, &nameLen, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            std::wstring child = subkey + L"\\" + std::wstring(name, nameLen);
            children.set(narrowUtf8(std::wstring(name, nameLen)), exportRegKeyRecursive(root, child, depth + 1));
        }
    }
    RegCloseKey(key);
    node.set("values", values);
    node.set("keys", children);
    return node;
}

static void importRegKeyRecursive(HKEY root, const std::wstring &subkey, const Json &node)
{
    if (!node.isObject()) return;
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &key, nullptr) !=
        ERROR_SUCCESS) {
        return;
    }
    const Json &values = node.get("values");
    for (const std::string &name : values.keys()) {
        std::string value = values.getString(name);
        std::wstring wname = widenUtf8(name);
        if (value.rfind("sz:", 0) == 0 || value.rfind("expand:", 0) == 0) {
            bool expand = value.rfind("expand:", 0) == 0;
            std::wstring wide = widenUtf8(value.substr(expand ? 7 : 3));
            RegSetValueExW(key, wname.c_str(), 0, expand ? REG_EXPAND_SZ : REG_SZ, (const BYTE *)wide.c_str(),
                           (DWORD)((wide.size() + 1) * sizeof(wchar_t)));
        } else if (value.rfind("dword:", 0) == 0) {
            DWORD dword = (DWORD)strtoul(value.c_str() + 6, nullptr, 10);
            RegSetValueExW(key, wname.c_str(), 0, REG_DWORD, (const BYTE *)&dword, sizeof(dword));
        } else if (value.rfind("hex:", 0) == 0) {
            std::string blob;
            const std::string &hex = value.substr(4);
            for (size_t k = 0; k + 1 < hex.size(); k += 2) {
                unsigned int b = 0;
                std::sscanf(hex.c_str() + k, "%2x", &b);
                blob.push_back((char)b);
            }
            if (!blob.empty()) RegSetValueExW(key, wname.c_str(), 0, REG_BINARY, (const BYTE *)blob.data(), (DWORD)blob.size());
        }
    }
    const Json &children = node.get("keys");
    for (const std::string &child : children.keys()) {
        importRegKeyRecursive(root, subkey + L"\\" + widenUtf8(child), children.get(child));
    }
    RegCloseKey(key);
}

static const wchar_t *kRobloxRegTrees[] = {L"Software\\Roblox", L"Software\\Roblox Corporation"};

TracesResult backupAndClearTraces()
{
    TracesResult result;
    paths::ensureDirectories();
    char name[64];
    std::snprintf(name, sizeof(name), "traces-%lld", (long long)time(nullptr));
    result.backupName = name;
    std::string backupDir = backupDirFor(name);
    if (!paths::makeDir(backupDir)) {
        result.error = "Could not create " + backupDir + ".";
        return result;
    }

    for (const TraceItem &item : kTraceItems) {
        std::wstring root = traceRoot(item.rootKind);
        if (root.empty()) continue;
        std::wstring source = root + L"\\" + item.sourceRel;
        if (!pathExistsW(source)) continue;
        std::wstring target = widenUtf8(paths::join(backupDir, item.backupName));
        if (movePathW(source, target, &result.warnings)) {
            result.movedCount++;
        }
    }

    /* HKCU\Software\Roblox + HKCU\Software\Roblox Corporation trees. */
    Json trees = Json::object();
    for (const wchar_t *tree : kRobloxRegTrees) {
        Json exported = exportRegKeyRecursive(HKEY_CURRENT_USER, tree, 0);
        trees.set(narrowUtf8(tree), exported);
        RegDeleteTreeW(HKEY_CURRENT_USER, tree);
        result.movedCount++;
    }
    paths::writeFile(paths::join(backupDir, "registry.json"), trees.dump(2));

    result.ok = result.warnings.empty();
    if (!result.ok && result.error.empty() && result.movedCount == 0) {
        result.error = result.warnings.empty() ? "Nothing could be moved." : result.warnings.front();
    }
    return result;
}

TracesResult restoreTraces(const std::string &backupName)
{
    TracesResult result;
    result.backupName = backupName;
    std::string backupDir = backupDirFor(backupName);
    if (!pathExistsW(widenUtf8(backupDir))) {
        result.error = "No Roblox data backup named " + backupName + ".";
        return result;
    }
    for (const TraceItem &item : kTraceItems) {
        std::wstring root = traceRoot(item.rootKind);
        if (root.empty()) continue;
        std::wstring backupItem = widenUtf8(paths::join(backupDir, item.backupName));
        if (!pathExistsW(backupItem)) continue;
        std::wstring target = root + L"\\" + item.sourceRel;
        if (pathExistsW(target)) {
            std::wstring displaced = widenUtf8(paths::join(
                paths::backupsDir(), std::string("displaced-") + std::to_string((long long)time(nullptr)) + "-" + item.backupName));
            movePathW(target, displaced, &result.warnings);
        }
        if (movePathW(backupItem, target, &result.warnings)) result.movedCount++;
    }

    std::string regText;
    if (paths::readFile(paths::join(backupDir, "registry.json"), &regText) && !regText.empty()) {
        Json trees = Json::parse(regText);
        for (const wchar_t *tree : kRobloxRegTrees) {
            std::string key = narrowUtf8(tree);
            if (!trees.has(key)) continue;
            RegDeleteTreeW(HKEY_CURRENT_USER, tree);
            importRegKeyRecursive(HKEY_CURRENT_USER, tree, trees.get(key));
            result.movedCount++;
        }
    }
    result.ok = result.warnings.empty();
    return result;
}

}  // namespace roblox
}  // namespace wraith
