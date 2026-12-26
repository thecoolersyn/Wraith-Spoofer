/* Small RAII-free helpers around the Win32 registry API (UTF-8 in, UTF-8 out). */
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>
#include <vector>

#include "paths.h"

namespace wraith {
namespace reg {

inline bool readStringHive(HKEY root, const std::wstring &subkey, const wchar_t *value, std::string *out)
{
    if (out) out->clear();
    if (!out) return false;
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) return false;
    DWORD type = 0, size = 0;
    LONG rc = RegQueryValueExW(key, value, nullptr, &type, nullptr, &size);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || size == 0 || size > 1024 * 1024) {
        RegCloseKey(key);
        return false;
    }
    std::wstring buf(size / sizeof(wchar_t) + 1, L'\0');
    rc = RegQueryValueExW(key, value, nullptr, &type, (LPBYTE)&buf[0], &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS) return false;
    buf.resize(wcslen(buf.c_str()));
    *out = paths::narrow(buf);
    return true;
}

inline bool readString(HKEY root, const std::wstring &subkey, const wchar_t *value, std::string *out)
{
    return readStringHive(root, subkey, value, out);
}

inline bool readBinary(HKEY root, const std::wstring &subkey, const wchar_t *value, std::string *out)
{
    if (out) out->clear();
    if (!out) return false;
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) return false;
    DWORD type = 0, size = 0;
    LONG rc = RegQueryValueExW(key, value, nullptr, &type, nullptr, &size);
    if (rc != ERROR_SUCCESS || type != REG_BINARY || size == 0 || size > 8 * 1024 * 1024) {
        RegCloseKey(key);
        return false;
    }
    out->resize(size);
    rc = RegQueryValueExW(key, value, nullptr, &type, (LPBYTE)&(*out)[0], &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS) {
        out->clear();
        return false;
    }
    out->resize(size);
    return true;
}

inline bool readDword(HKEY root, const std::wstring &subkey, const wchar_t *value, DWORD *out)
{
    HKEY key = nullptr;
    DWORD type = 0, data = 0, size = sizeof(data);
    if (!out) return false;
    if (RegOpenKeyExW(root, subkey.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) return false;
    LONG rc = RegQueryValueExW(key, value, nullptr, &type, (LPBYTE)&data, &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS || type != REG_DWORD) return false;
    *out = data;
    return true;
}

inline bool keyExists(HKEY root, const std::wstring &subkey)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) return false;
    RegCloseKey(key);
    return true;
}

inline bool valueExists(HKEY root, const std::wstring &subkey, const wchar_t *value)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) return false;
    LONG rc = RegQueryValueExW(key, value, nullptr, nullptr, nullptr, nullptr);
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

inline bool writeString(HKEY root, const std::wstring &subkey, const wchar_t *value, const std::string &data)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, nullptr, &key, nullptr) !=
        ERROR_SUCCESS) {
        return false;
    }
    std::wstring wide = paths::widen(data);
    LONG rc = RegSetValueExW(key, value, 0, REG_SZ, (const BYTE *)wide.c_str(),
                             (DWORD)((wide.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

inline bool writeBinary(HKEY root, const std::wstring &subkey, const wchar_t *value, const std::string &data)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, nullptr, &key, nullptr) !=
        ERROR_SUCCESS) {
        return false;
    }
    LONG rc = RegSetValueExW(key, value, 0, REG_BINARY, (const BYTE *)data.data(), (DWORD)data.size());
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

inline bool deleteValue(HKEY root, const std::wstring &subkey, const wchar_t *value)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey.c_str(), 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) return false;
    LONG rc = RegDeleteValueW(key, value);
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

inline std::vector<std::wstring> enumSubKeys(HKEY root, const std::wstring &subkey)
{
    std::vector<std::wstring> out;
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey.c_str(), 0, KEY_ENUMERATE_SUB_KEYS | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) return out;
    for (DWORD i = 0; i < 512; i++) {
        wchar_t name[256];
        DWORD len = (DWORD)(sizeof(name) / sizeof(name[0]));
        if (RegEnumKeyExW(key, i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        out.emplace_back(name, len);
    }
    RegCloseKey(key);
    return out;
}

inline bool deleteTree(HKEY root, const std::wstring &subkey)
{
    return RegDeleteTreeW(root, subkey.c_str()) == ERROR_SUCCESS;
}

}  // namespace reg
}  // namespace wraith
