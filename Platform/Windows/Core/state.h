/* state.json / accounts.json persistence (same role as AppModel.saveState on macOS). */
#pragma once

#include <string>
#include <vector>

#include "identity.h"

namespace wraith {
namespace state {

/* Loads state.json; when missing or unreadable, returns defaults with a fresh draft identity. */
bool load(State *out);
bool save(const State &state);

bool loadAccounts(std::vector<RobloxAccount> *out);
bool saveAccounts(const std::vector<RobloxAccount> &accounts);

/* Identity <-> JSON for the UI process boundary. */
std::string encodeIdentity(const Identity &identity);
bool decodeIdentity(const std::string &json, Identity *out);

/* Boot session id: the moment Windows booted, in UTC seconds. A spoof is tied to
   the boot session, so a restart ends it (and the app restores the original values). */
std::string currentBootId();
bool bootChanged(const std::string &savedBootId);

}  // namespace state
}  // namespace wraith
