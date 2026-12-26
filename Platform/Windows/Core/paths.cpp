#include "paths.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>

#include <vector>

namespace wraith {
namespace paths {

std::wstring widen(const std::string &utf8)
{
    if (utf8.empty()) return std::wstring();
    int need = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), nullptr, 0);
    if (need <= 0) return std::wstring();
    std::wstring out((size_t)need, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &out[0], need);
    return out;
}

std::string narrow(const std::wstring &wide)
{
    if (wide.empty()) return std::string();
    int need = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
    if (need <= 0) return std::string();
    std::string out((size_t)need, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), &out[0], need, nullptr, nullptr);
    return out;
}

static std::wstring knownFolder(REFKNOWNFOLDERID id)
{
    PWSTR p = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) {
        out = p;
    }
    if (p) CoTaskMemFree(p);
    return out;
}

std::wstring programDataWide()
{
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetEnvironmentVariableW(L"ProgramData", buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    std::wstring base = n > 0 ? std::wstring(buf, n) : knownFolder(FOLDERID_ProgramData);
    if (base.empty()) base = L"C:\\ProgramData";
    if (!base.empty() && base.back() != L'\\') base.push_back(L'\\');
    return base + L"Wraith Spoofer";
}

std::string programData() { return narrow(programDataWide()); }

std::string join(const std::string &a, const std::string &b)
{
    if (a.empty()) return b;
    if (a.back() == '\\' || a.back() == '/') return a + b;
    return a + "\\" + b;
}

std::string stateFile() { return join(programData(), "state.json"); }
std::string accountsFile() { return join(programData(), "accounts.json"); }
std::string backupsDir() { return join(programData(), "Backups"); }
std::string avatarsDir() { return join(programData(), "Avatars"); }
std::string logFile() { return join(programData(), "wraith.log"); }

std::string exeDir()
{
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    if (n == 0) return std::string();
    std::wstring full(buf, n);
    size_t slash = full.find_last_of(L"\\/");
    if (slash != std::wstring::npos) full = full.substr(0, slash);
    return narrow(full);
}

std::string localAppData()
{
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    if (n > 0) return narrow(std::wstring(buf, n));
    return narrow(knownFolder(FOLDERID_LocalAppData));
}

std::string robloxDir() { return join(localAppData(), "Roblox"); }

std::string tempDir()
{
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetEnvironmentVariableW(L"TEMP", buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    if (n > 0) return narrow(std::wstring(buf, n));
    return narrow(knownFolder(FOLDERID_LocalAppData));
}

bool makeDir(const std::string &path)
{
    return CreateDirectoryW(widen(path).c_str(), nullptr) != 0 || GetLastError() == ERROR_ALREADY_EXISTS;
}

void ensureDirectories()
{
    makeDir(programData());
    makeDir(backupsDir());
    makeDir(avatarsDir());
}

bool readFile(const std::string &path, std::string *out)
{
    if (!out) return false;
    out->clear();
    HANDLE h = CreateFileW(widen(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(h, &size) || size.QuadPart < 0 || size.QuadPart > 64 * 1024 * 1024) {
        CloseHandle(h);
        return false;
    }
    out->resize((size_t)size.QuadPart);
    DWORD total = 0;
    while (total < out->size()) {
        DWORD got = 0;
        if (!ReadFile(h, &(*out)[0] + total, (DWORD)(out->size() - total), &got, nullptr) || got == 0) break;
        total += got;
    }
    out->resize(total);
    CloseHandle(h);
    return true;
}

bool writeFile(const std::string &path, const std::string &data)
{
    HANDLE h = CreateFileW(widen(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(h, data.data(), (DWORD)data.size(), &written, nullptr);
    CloseHandle(h);
    return ok && written == data.size();
}

bool fileExists(const std::string &path)
{
    DWORD attrs = GetFileAttributesW(widen(path).c_str());
    return attrs != INVALID_FILE_ATTRIBUTES;
}

bool removeFile(const std::string &path) { return DeleteFileW(widen(path).c_str()) != 0; }

bool removeDir(const std::string &path)
{
    std::wstring w = widen(path);
    return RemoveDirectoryW(w.c_str()) != 0;
}

std::string baseName(const std::string &path)
{
    size_t pos = path.find_last_of("\\/");
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

}  // namespace paths
}  // namespace wraith
