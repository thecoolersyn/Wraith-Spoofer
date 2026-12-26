/* Roblox accounts on Windows: cookie validation, avatar download (WinHTTP). */
#pragma once

#include <string>
#include <vector>

#include "identity.h"

namespace wraith {
namespace accounts {

/* Accepts the raw value, ".ROBLOSECURITY=...", or a whole "Cookie:" header. */
std::string normalizeCookie(const std::string &raw);

struct Profile {
    long long id = 0;
    std::string username;
    std::string displayName;
};

bool fetchProfile(const std::string &cookie, Profile *out, std::string *error);
bool downloadAvatar(long long userId, std::string *pngBytes, std::string *error);
bool httpGetUrl(const std::string &url, const std::vector<std::pair<std::string, std::string>> &headers,
                int *statusOut, std::string *bodyOut, std::string *error);

}  // namespace accounts
}  // namespace wraith
