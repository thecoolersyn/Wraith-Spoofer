#include "real_phases.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <winternl.h>
#include <wbemidl.h>
#include <oleauto.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "../shared/wraith_logic.h"
#include "registry_util.h"

namespace wraith {
namespace realphases {

namespace {

std::wstring widen(const std::string &utf8)
{
    if (utf8.empty()) return std::wstring();
    int need = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), nullptr, 0);
    std::wstring out((size_t)need, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &out[0], need);
    return out;
}

/* --- "registry": Hyperion's SystemReg value --------------------------------- */
using NtQueryValueKeyFn = NTSTATUS(NTAPI *)(HANDLE, PUNICODE_STRING, ULONG, PVOID, ULONG, PULONG);
using NtDeleteValueKeyFn = NTSTATUS(NTAPI *)(HANDLE, PUNICODE_STRING);

constexpr ULONG kKeyValuePartialInformation = 2;
constexpr NTSTATUS kStatusBufferTooSmall = (NTSTATUS)0xC0000023L;

std::wstring currentUserSidString()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return std::wstring();
    DWORD needed = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
    if (!needed) {
        CloseHandle(token);
        return std::wstring();
    }
    std::vector<uint8_t> buf(needed);
    std::wstring result;
    if (GetTokenInformation(token, TokenUser, buf.data(), needed, &needed)) {
        TOKEN_USER *user = reinterpret_cast<TOKEN_USER *>(buf.data());
        LPWSTR sidString = nullptr;
        if (ConvertSidToStringSidW(user->User.Sid, &sidString) && sidString) {
            result = sidString;
            LocalFree(sidString);
        }
    }
    CloseHandle(token);
    return result;
}

bool runCommand(const wchar_t *cmdLine, DWORD *exitCode, DWORD timeoutMs = 30000)
{
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    std::wstring mutableCmd = cmdLine;
    if (!CreateProcessW(nullptr, &mutableCmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si,
                        &pi)) {
        return false;
    }
    const bool finished = WaitForSingleObject(pi.hProcess, timeoutMs) == WAIT_OBJECT_0;
    if (!finished) {
        /* A stuck net.exe/ipconfig.exe must never hang the spoof flow. */
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
    }
    if (exitCode) {
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        *exitCode = code;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return finished;
}

void randomizeEdid(size_t length, std::string *out)
{
    /* Keep the value the same size (128 bytes on a base block, more with
       extension blocks) so Windows does not see a truncated descriptor. */
    if (length < 16) length = 16;
    if (length > 4096) length = 4096;
    out->assign(length, '\0');
    wraith_random_bytes((uint8_t *)&(*out)[0], out->size());
}

}  // namespace

bool removeSystemRegValue(std::wstring *detail)
{
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return false;
    auto ntQueryValue = reinterpret_cast<NtQueryValueKeyFn>(GetProcAddress(ntdll, "NtQueryValueKey"));
    auto ntDeleteValue = reinterpret_cast<NtDeleteValueKeyFn>(GetProcAddress(ntdll, "NtDeleteValueKey"));
    if (!ntQueryValue || !ntDeleteValue) return false;

    std::wstring sid = currentUserSidString();
    if (sid.empty()) return false;

    std::wstring subkey = sid + L"\\SYSTEM\\CurrentControlSet\\Control";
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_USERS, subkey.c_str(), 0, KEY_ALL_ACCESS, &key) != ERROR_SUCCESS) {
        if (detail) *detail = L"SystemReg key not present for this user";
        return true; /* nothing to remove is not a failure */
    }

    const wchar_t kValueName[] = L"SystemReg";
    UNICODE_STRING valueName{};
    valueName.Buffer = const_cast<wchar_t *>(kValueName);
    valueName.Length = (USHORT)((ARRAYSIZE(kValueName) - 1) * sizeof(wchar_t));
    valueName.MaximumLength = (USHORT)(ARRAYSIZE(kValueName) * sizeof(wchar_t));

    ULONG needed = 0;
    NTSTATUS st = ntQueryValue(key, &valueName, kKeyValuePartialInformation, nullptr, 0, &needed);
    bool removed = false;
    if (st == kStatusBufferTooSmall || needed != 0) {
        std::vector<uint8_t> partial(needed);
        if (ntQueryValue(key, &valueName, kKeyValuePartialInformation, partial.data(), needed, &needed) == 0) {
            ntDeleteValue(key, &valueName);
            removed = true;
        }
    }
    RegCloseKey(key);
    if (detail) *detail = removed ? L"Hyperion SystemReg value removed" : L"SystemReg value not found";
    return true;
}

bool spoofMonitorEdid(std::vector<std::pair<std::string, std::string>> *originals, std::wstring *detail)
{
    const std::wstring displayEnum = L"SYSTEM\\CurrentControlSet\\Enum\\DISPLAY";
    int patched = 0;
    std::vector<std::wstring> monitors = reg::enumSubKeys(HKEY_LOCAL_MACHINE, displayEnum);
    for (const std::wstring &monitor : monitors) {
        std::wstring monitorPath = displayEnum + L"\\" + monitor;
        std::vector<std::wstring> instances = reg::enumSubKeys(HKEY_LOCAL_MACHINE, monitorPath);
        for (const std::wstring &instance : instances) {
            std::wstring base = monitorPath + L"\\" + instance;
            std::wstring paths[3] = {base + L"\\Device Parameters", base + L"\\Control\\Device Parameters",
                                     base + L"\\Monitor\\Device Parameters"};
            for (const std::wstring &path : paths) {
                std::string existing;
                if (reg::readBinary(HKEY_LOCAL_MACHINE, path, L"EDID", &existing) && existing.size() >= 16) {
                    if (originals) {
                        bool known = false;
                        for (const auto &entry : *originals) {
                            if (entry.first == std::string(path.begin(), path.end())) known = true;
                        }
                        if (!known) {
                            std::string utf8(2048, '\0');
                            int n = WideCharToMultiByte(CP_UTF8, 0, path.c_str(), (int)path.size(), &utf8[0],
                                                        (int)utf8.size(), nullptr, nullptr);
                            utf8.resize(n > 0 ? (size_t)n : 0);
                            originals->emplace_back(utf8, existing);
                        }
                    }
                    std::string fresh;
                    randomizeEdid(existing.size(), &fresh);
                    reg::writeBinary(HKEY_LOCAL_MACHINE, path, L"EDID", fresh);
                    patched++;
                }
            }
        }
    }
    if (detail) {
        wchar_t buf[64];
        swprintf(buf, 64, L"%d EDID value%s randomized", patched, patched == 1 ? L"" : L"s");
        *detail = buf;
    }
    return patched > 0;
}

bool restoreMonitorEdid(const std::vector<std::pair<std::string, std::string>> &originals)
{
    bool ok = true;
    for (const auto &entry : originals) {
        if (!reg::writeBinary(HKEY_LOCAL_MACHINE, widen(entry.first), L"EDID", entry.second)) ok = false;
    }
    return ok;
}

bool resetNtuserAcl(std::wstring *detail)
{
    wchar_t profile[MAX_PATH * 2];
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", profile, (DWORD)(sizeof(profile) / sizeof(profile[0])));
    std::wstring hivePath = (n > 0 ? std::wstring(profile, n) : std::wstring()) + L"\\NTUSER.DAT";
    if (GetFileAttributesW(hivePath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (detail) *detail = L"NTUSER.DAT not found";
        return false;
    }

    wchar_t userName[256];
    DWORD userNameLen = 256;
    if (!GetUserNameW(userName, &userNameLen)) return false;

    DWORD sidSize = 0, domainSize = 0;
    SID_NAME_USE use{};
    LookupAccountNameW(nullptr, userName, nullptr, &sidSize, nullptr, &domainSize, &use);
    if (!sidSize) return false;
    std::vector<uint8_t> sid(sidSize);
    std::wstring domain(domainSize, L'\0');
    if (!LookupAccountNameW(nullptr, userName, sid.data(), &sidSize, domainSize ? &domain[0] : nullptr, &domainSize,
                            &use)) {
        return false;
    }

    SetNamedSecurityInfoW(&hivePath[0], SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, sid.data(), nullptr, nullptr,
                          nullptr);

    std::vector<uint8_t> systemSid(std::max<DWORD>(SECURITY_MAX_SID_SIZE, 0x44));
    DWORD systemSidSize = (DWORD)systemSid.size();
    if (!CreateWellKnownSid(WinLocalSystemSid, nullptr, systemSid.data(), &systemSidSize)) return false;

    EXPLICIT_ACCESS_W entries[2]{};
    for (int i = 0; i < 2; i++) {
        entries[i].grfAccessPermissions = GENERIC_ALL;
        entries[i].grfAccessMode = SET_ACCESS;
        entries[i].grfInheritance = NO_INHERITANCE;
        entries[i].Trustee.TrusteeForm = TRUSTEE_IS_SID;
        entries[i].Trustee.TrusteeType = i == 0 ? TRUSTEE_IS_USER : TRUSTEE_IS_WELL_KNOWN_GROUP;
        entries[i].Trustee.ptstrName =
            reinterpret_cast<LPWSTR>(i == 0 ? static_cast<void *>(sid.data()) : static_cast<void *>(systemSid.data()));
    }
    PACL newAcl = nullptr;
    if (SetEntriesInAclW(2, entries, nullptr, &newAcl) != ERROR_SUCCESS || !newAcl) return false;
    DWORD rc = SetNamedSecurityInfoW(&hivePath[0], SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, newAcl,
                                     nullptr);
    LocalFree(newAcl);
    if (detail) *detail = L"NTUSER.DAT ownership + DACL reset";
    return rc == ERROR_SUCCESS;
}

/* --- "wmi": overwrite Win32_ComputerSystemProduct.UUID and RAM serial ------ */
bool wmiOverwriteProperty(const wchar_t *namespaceName, const wchar_t *wqlQuery, const wchar_t *property,
                          const std::wstring &newValue, std::wstring *detail)
{
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool didInit = SUCCEEDED(hr);
    if (hr == RPC_E_CHANGED_MODE) didInit = false;

    CoInitializeSecurity(nullptr, -1, nullptr, nullptr, RPC_C_AUTHN_LEVEL_DEFAULT, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr,
                         EOAC_NONE, nullptr);

    IWbemLocator *locator = nullptr;
    IWbemServices *services = nullptr;
    IEnumWbemClassObject *enumerator = nullptr;
    bool ok = false;

    hr = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator,
                          reinterpret_cast<void **>(&locator));
    if (SUCCEEDED(hr) && locator) {
        BSTR ns = SysAllocString(namespaceName);
        hr = locator->ConnectServer(ns, nullptr, nullptr, nullptr, 0, nullptr, nullptr, &services);
        SysFreeString(ns);
        if (SUCCEEDED(hr) && services) {
            CoSetProxyBlanket(services, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL,
                              RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
            BSTR wql = SysAllocString(L"WQL");
            BSTR query = SysAllocString(wqlQuery);
            hr = services->ExecQuery(wql, query, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr,
                                     &enumerator);
            SysFreeString(query);
            SysFreeString(wql);
            if (SUCCEEDED(hr) && enumerator) {
                bool any = false;
                /* Bounded waits: a stalled WMI provider must not freeze the
                   "Rewriting WMI serials" step forever. */
                const ULONGLONG deadline = GetTickCount64() + 3000;
                for (;;) {
                    if (GetTickCount64() >= deadline) break;
                    IWbemClassObject *object = nullptr;
                    ULONG returned = 0;
                    hr = enumerator->Next(1000, 1, &object, &returned);
                    if (hr == WBEM_S_TIMEDOUT) {
                        if (object) object->Release();
                        break;
                    }
                    if (FAILED(hr) || returned == 0 || !object) {
                        if (object) object->Release();
                        break;
                    }
                    VARIANT value;
                    VariantInit(&value);
                    value.vt = VT_BSTR;
                    value.bstrVal = SysAllocString(newValue.c_str());
                    if (SUCCEEDED(object->Put(property, 0, &value, 0))) any = true;
                    VariantClear(&value);
                    object->Release();
                }
                ok = any;
            }
        }
    }
    if (enumerator) enumerator->Release();
    if (services) services->Release();
    if (locator) locator->Release();
    if (didInit) CoUninitialize();
    if (!ok && detail) *detail = std::wstring(L"WMI query failed for ") + property;
    return ok;
}

bool spoofWmi(const Identity &identity, std::wstring *detail)
{
    std::wstring uuid = widen(identity.machineGuid);
    std::wstring ramSerial = widen(identity.ram.serial);
    bool uuidOk = wmiOverwriteProperty(L"ROOT\\CIMV2", L"SELECT * FROM Win32_ComputerSystemProduct", L"UUID", uuid, detail);
    bool serialOk =
        wmiOverwriteProperty(L"ROOT\\CIMV2", L"SELECT * FROM Win32_PhysicalMemory", L"SerialNumber", ramSerial, detail);
    if (detail && uuidOk && serialOk) *detail = L"WMI UUID and RAM serial rewritten";
    return uuidOk && serialOk;
}

bool spoofBatteryWmi(const std::string &serial, const std::string &company, const std::string &model,
                     bool includeModelCompany, std::wstring *detail)
{
    bool ok = wmiOverwriteProperty(L"ROOT\\WMI", L"SELECT * FROM BatteryStaticData", L"SerialNumber", widen(serial),
                                   detail);
    if (includeModelCompany) {
        bool companyOk = wmiOverwriteProperty(L"ROOT\\WMI", L"SELECT * FROM BatteryStaticData", L"ManufactureName",
                                              widen(company), detail);
        bool modelOk =
            wmiOverwriteProperty(L"ROOT\\WMI", L"SELECT * FROM BatteryStaticData", L"DeviceName", widen(model), detail);
        ok = ok && companyOk && modelOk;
    }
    return ok;
}

bool restartWmiService()
{
    /* Bound each service command so a stuck winmgmt cannot hang the flow;
       always attempt the start even if the stop timed out. */
    DWORD code = 1;
    (void)runCommand(L"net.exe stop winmgmt /y", &code, 10000);
    DWORD startCode = 1;
    bool ok = runCommand(L"net.exe start winmgmt", &startCode, 10000) && startCode == 0;
    return ok;
}

void refreshNetwork()
{
    DWORD code = 1;
    (void)runCommand(L"ipconfig.exe /renew", &code);
}

}  // namespace realphases
}  // namespace wraith
