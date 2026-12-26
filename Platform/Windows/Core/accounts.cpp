#include "accounts.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>

#include <cstdio>
#include <cstring>

#include "json.h"
#include "paths.h"

namespace wraith {
namespace accounts {

static std::string trim(const std::string &s)
{
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) b++;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) e--;
    return s.substr(b, e - b);
}

std::string normalizeCookie(const std::string &raw)
{
    std::string s = trim(raw);
    const std::string prefix = ".ROBLOSECURITY=";
    if (s.size() > 7 && (s.rfind("Cookie:", 0) == 0 || s.rfind("cookie:", 0) == 0)) {
        s = trim(s.substr(7));
    }
    size_t pos = s.find(prefix);
    if (pos != std::string::npos) {
        s = s.substr(pos + prefix.size());
    }
    while (!s.empty() && (s.back() == ';' || s.back() == '"')) s.pop_back();
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);
    return s;
}

static bool httpRequest(const std::wstring &host, const std::wstring &path, bool secure,
                        const std::vector<std::pair<std::string, std::string>> &headers, int *statusOut,
                        std::string *bodyOut, std::string *error)
{
    if (statusOut) *statusOut = 0;
    if (bodyOut) bodyOut->clear();
    HINTERNET session = WinHttpOpen(L"WraithSpoofer/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        session = WinHttpOpen(L"WraithSpoofer/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!session) {
        if (error) *error = "WinHTTP could not be started (error " + std::to_string(GetLastError()) + ").";
        return false;
    }
    WinHttpSetTimeouts(session, 8000, 8000, 15000, 15000);
    HINTERNET connect = WinHttpConnect(session, host.c_str(), secure ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT, 0);
    if (!connect) {
        if (error) *error = "Could not connect to " + paths::narrow(host) + ".";
        WinHttpCloseHandle(session);
        return false;
    }
    HINTERNET request = WinHttpOpenRequest(connect, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0);
    if (!request) {
        if (error) *error = "Could not create the HTTP request.";
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return false;
    }
    for (const auto &h : headers) {
        std::wstring line = paths::widen(h.first + ": " + h.second);
        WinHttpAddRequestHeaders(request, line.c_str(), (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }
    bool ok = false;
    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, nullptr)) {
        if (error) *error = "The request failed (error " + std::to_string(GetLastError()) + ").";
    } else {
        DWORD status = 0, size = sizeof(status);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &size, WINHTTP_NO_HEADER_INDEX);
        if (statusOut) *statusOut = (int)status;
        std::string body;
        for (int guard = 0; guard < 4096; guard++) {
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(request, &available) || available == 0) break;
            std::string chunk(available, '\0');
            DWORD got = 0;
            if (!WinHttpReadData(request, &chunk[0], available, &got) || got == 0) break;
            if (body.size() + got > 8 * 1024 * 1024) break;
            body.append(chunk.data(), got);
        }
        if (bodyOut) *bodyOut = body;
        ok = true;
    }
    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return ok;
}

static bool crackUrl(const std::string &url, std::wstring *host, std::wstring *path, bool *secure)
{
    std::wstring wurl = paths::widen(url);
    URL_COMPONENTSW uc;
    ZeroMemory(&uc, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256];
    wchar_t pathBuf[2048];
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(wurl.c_str(), (DWORD)wurl.size(), 0, &uc)) return false;
    *host = std::wstring(hostBuf, uc.dwHostNameLength);
    *path = std::wstring(pathBuf, uc.dwUrlPathLength);
    *secure = uc.nScheme == INTERNET_SCHEME_HTTPS;
    return true;
}

bool httpGetUrl(const std::string &url, const std::vector<std::pair<std::string, std::string>> &headers,
                int *statusOut, std::string *bodyOut, std::string *error)
{
    std::wstring host, path;
    bool secure = true;
    if (!crackUrl(url, &host, &path, &secure)) {
        if (error) *error = "Bad URL: " + url;
        return false;
    }
    return httpRequest(host, path, secure, headers, statusOut, bodyOut, error);
}

bool fetchProfile(const std::string &cookie, Profile *out, std::string *error)
{
    if (error) error->clear();
    std::string body;
    int status = 0;
    std::vector<std::pair<std::string, std::string>> headers = {
        {"Cookie", ".ROBLOSECURITY=" + cookie},
        {"Accept", "application/json"},
        {"User-Agent", "WraithSpoofer/1.0"},
    };
    if (!httpRequest(L"users.roblox.com", L"/v1/users/authenticated", true, headers, &status, &body, error)) {
        return false;
    }
    if (status != 200) {
        if (error) {
            *error = status == 401 ? "Roblox rejected this cookie. It may be expired or from another account."
                                   : "Roblox returned HTTP " + std::to_string(status) + ".";
        }
        return false;
    }
    Json root = Json::parse(body);
    if (!root.isObject() || root.getInt("id", 0) <= 0) {
        if (error) *error = "Roblox sent an unexpected response.";
        return false;
    }
    out->id = root.getInt("id", 0);
    out->username = root.getString("name");
    out->displayName = root.getString("displayName", out->username);
    return true;
}

bool downloadAvatar(long long userId, std::string *pngBytes, std::string *error)
{
    char path[256];
    std::snprintf(path, sizeof(path), "/v1/users/avatar-headshot?userIds=%lld&size=150x150&format=Png&isCircular=false",
                  userId);
    std::string body;
    int status = 0;
    if (!httpRequest(L"thumbnails.roblox.com", paths::widen(path), true, {}, &status, &body, error)) return false;
    if (status != 200) {
        if (error) *error = "Thumbnail API returned HTTP " + std::to_string(status) + ".";
        return false;
    }
    Json root = Json::parse(body);
    const Json &data = root.getArray("data");
    if (data.size() == 0) {
        if (error) *error = "Roblox did not return an avatar URL.";
        return false;
    }
    std::string imageUrl = data.at(0).getString("imageUrl");
    if (imageUrl.empty()) {
        if (error) *error = "Roblox did not return an avatar URL.";
        return false;
    }
    std::string image;
    if (!httpGetUrl(imageUrl, {}, &status, &image, error) || status != 200) {
        if (error && error->empty()) *error = "Avatar download failed.";
        return false;
    }
    if (pngBytes) *pngBytes = image;
    return true;
}

}  // namespace accounts
}  // namespace wraith
