#include "state.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dpapi.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "catalog.h"
#include "json.h"
#include "machine_info.h"
#include "paths.h"

namespace wraith {
namespace state {

static Json partToJson(const HardwarePart &p)
{
    Json o = Json::object();
    o.set("company", p.company);
    o.set("model", p.model);
    o.set("serial", p.serial);
    return o;
}

static HardwarePart partFromJson(const Json &j, const HardwarePart &fallback)
{
    HardwarePart p;
    p.company = j.getString("company", fallback.company);
    p.model = j.getString("model", fallback.model);
    p.serial = j.getString("serial", fallback.serial);
    return p;
}

static Json identityToJson(const Identity &id)
{
    Json o = Json::object();
    o.set("id", id.id);
    o.set("createdAt", id.createdAt);
    o.set("machineGuid", id.machineGuid);
    o.set("serialNumber", id.serialNumber);
    o.set("macAddress", id.macAddress);
    o.set("hostname", id.hostname);
    o.set("systemManufacturer", id.systemManufacturer);
    o.set("systemModel", id.systemModel);
    o.set("boardSerial", id.boardSerial);
    o.set("biosVersion", id.biosVersion);
    o.set("biosDate", id.biosDate);
    Json hw = Json::object();
    hw.set("cpu", partToJson(id.cpu));
    hw.set("gpu", partToJson(id.gpu));
    hw.set("ram", partToJson(id.ram));
    hw.set("ssd", partToJson(id.ssd));
    hw.set("battery", partToJson(id.battery));
    hw.set("ramSizeGB", id.ramSizeGB);
    o.set("hardware", hw);
    return o;
}

static Identity identityFromJson(const Json &o, const Identity &fallback)
{
    Identity id = fallback;
    id.id = o.getString("id", id.id);
    id.createdAt = o.getString("createdAt", id.createdAt);
    id.machineGuid = o.getString("machineGuid", id.machineGuid);
    id.serialNumber = o.getString("serialNumber", id.serialNumber);
    id.macAddress = o.getString("macAddress", id.macAddress);
    id.hostname = o.getString("hostname", id.hostname);
    id.systemManufacturer = o.getString("systemManufacturer", id.systemManufacturer);
    id.systemModel = o.getString("systemModel", id.systemModel);
    id.boardSerial = o.getString("boardSerial", id.boardSerial);
    id.biosVersion = o.getString("biosVersion", id.biosVersion);
    id.biosDate = o.getString("biosDate", id.biosDate);
    const Json &hw = o.get("hardware");
    if (hw.isObject()) {
        id.cpu = partFromJson(hw.get("cpu"), id.cpu);
        id.gpu = partFromJson(hw.get("gpu"), id.gpu);
        id.ram = partFromJson(hw.get("ram"), id.ram);
        id.ssd = partFromJson(hw.get("ssd"), id.ssd);
        id.battery = partFromJson(hw.get("battery"), id.battery);
        long long sz = hw.getInt("ramSizeGB", id.ramSizeGB);
        if (sz >= 8 && sz <= 256) id.ramSizeGB = (int)sz;
    }
    return id;
}

static Json snapshotToJson(const OriginalSnapshot &s)
{
    Json o = Json::object();
    o.set("valid", s.valid);
    o.set("machineGuid", s.machineGuid);
    o.set("computerName", s.computerName);
    o.set("activeComputerName", s.activeComputerName);
    o.set("tcpipHostname", s.tcpipHostname);
    o.set("processorName", s.processorName);
    Json edids = Json::array();
    for (const auto &e : s.edid) {
        Json entry = Json::object();
        entry.set("key", e.first);
        char hex[512];
        std::string blob;
        size_t n = e.second.size() < 128 ? e.second.size() : 128;
        static const char kHex[] = "0123456789abcdef";
        for (size_t i = 0; i < n; i++) {
            blob.push_back(kHex[(e.second[i] >> 4) & 0xF]);
            blob.push_back(kHex[e.second[i] & 0xF]);
        }
        (void)hex;
        entry.set("hex", blob);
        edids.push(entry);
    }
    o.set("edid", edids);
    Json gpus = Json::array();
    for (const auto &g : s.gpuDriverDesc) {
        Json e = Json::object();
        e.set("key", g.first);
        e.set("value", g.second);
        gpus.push(e);
    }
    o.set("gpuDriverDesc", gpus);
    Json nics = Json::array();
    for (const auto &n : s.nicAddresses) {
        Json e = Json::object();
        e.set("key", n.key);
        e.set("had", n.had);
        e.set("value", n.value);
        nics.push(e);
    }
    o.set("nicAddresses", nics);
    return o;
}

static OriginalSnapshot snapshotFromJson(const Json &o)
{
    OriginalSnapshot s;
    if (!o.isObject()) return s;
    s.valid = o.getBool("valid", false);
    s.machineGuid = o.getString("machineGuid");
    s.computerName = o.getString("computerName");
    s.activeComputerName = o.getString("activeComputerName");
    s.tcpipHostname = o.getString("tcpipHostname");
    s.processorName = o.getString("processorName");
    {
        const Json &edids = o.getArray("edid");
        static const char kHex[] = "0123456789abcdef";
        for (size_t i = 0; i < edids.size(); i++) {
            const Json &e = edids.at(i);
            std::string path = e.getString("key");
            std::string blob = e.getString("hex");
            if (path.empty() || blob.size() % 2 != 0) continue;
            std::string bytes;
            for (size_t k = 0; k + 1 < blob.size(); k += 2) {
                int hi = -1, lo = -1;
                for (int d = 0; d < 16; d++) {
                    if (blob[k] == kHex[d]) hi = d;
                    if (blob[k + 1] == kHex[d]) lo = d;
                }
                if (hi < 0 || lo < 0) {
                    bytes.clear();
                    break;
                }
                bytes.push_back((char)((hi << 4) | lo));
            }
            if (!bytes.empty()) s.edid.emplace_back(path, bytes);
        }
    }
    const Json &gpus = o.getArray("gpuDriverDesc");
    for (size_t i = 0; i < gpus.size(); i++) {
        const Json &e = gpus.at(i);
        s.gpuDriverDesc.emplace_back(e.getString("key"), e.getString("value"));
    }
    const Json &nics = o.getArray("nicAddresses");
    for (size_t i = 0; i < nics.size(); i++) {
        const Json &e = nics.at(i);
        OriginalSnapshot::NicSaved n;
        n.key = e.getString("key");
        n.had = e.getBool("had", false);
        n.value = e.getString("value");
        s.nicAddresses.push_back(n);
    }
    return s;
}

bool load(State *out)
{
    if (!out) return false;
    Identity fresh = catalog::newIdentity();
    *out = State();
    out->draft = fresh;

    std::string text;
    if (!paths::readFile(paths::stateFile(), &text) || text.empty()) return false;
    Json root = Json::parse(text);
    if (!root.isObject()) return false;

    out->active = root.getBool("active", false);
    out->bootId = root.getString("bootId");
    out->cleanTraces = root.getBool("cleanTraces", false);
    out->deepDisk = root.getBool("deepDisk", false);
    out->advancedHardwareEnabled = root.getBool("advancedHardwareEnabled", false);
    out->activeCleanedTraces = root.getBool("activeCleanedTraces", false);
    out->tracesBackupName = root.getString("tracesBackupName");
    if (root.has("draftIdentity")) out->draft = identityFromJson(root.get("draftIdentity"), fresh);
    if (root.has("activeSpoof")) {
        const Json &a = root.get("activeSpoof");
        if (a.isObject()) {
            out->activeIdentity = identityFromJson(a.get("identity"), out->draft);
        }
    } else {
        out->activeIdentity = out->draft;
    }
    if (root.has("original")) out->original = snapshotFromJson(root.get("original"));
    out->kernelApplied = (unsigned)root.getInt("kernelApplied", 0);
    if (root.has("kernel")) {
        const Json &k = root.get("kernel");
        if (k.isObject()) {
            out->kernel.valid = k.getBool("valid", false);
            out->kernel.entry = k.getString("entry");
            out->kernel.base = k.getString("base");
            out->kernel.pool = k.getString("pool");
            out->kernel.configAddr = k.getString("configAddr");
            out->kernel.configSize = (unsigned)k.getInt("configSize", 0);
        }
    }
    return true;
}

bool save(const State &s)
{
    paths::ensureDirectories();
    Json root = Json::object();
    root.set("active", s.active);
    root.set("bootId", s.bootId);
    root.set("cleanTraces", s.cleanTraces);
    root.set("deepDisk", s.deepDisk);
    root.set("advancedHardwareEnabled", s.advancedHardwareEnabled);
    root.set("activeCleanedTraces", s.activeCleanedTraces);
    root.set("tracesBackupName", s.tracesBackupName);
    root.set("draftIdentity", identityToJson(s.draft));
    if (s.active) {
        Json a = Json::object();
        a.set("identity", identityToJson(s.activeIdentity));
        root.set("activeSpoof", a);
    }
    root.set("original", snapshotToJson(s.original));
    root.set("kernelApplied", (long long)s.kernelApplied);
    if (s.kernel.valid) {
        Json k = Json::object();
        k.set("valid", true);
        k.set("entry", s.kernel.entry);
        k.set("base", s.kernel.base);
        k.set("pool", s.kernel.pool);
        k.set("configAddr", s.kernel.configAddr);
        k.set("configSize", (long long)s.kernel.configSize);
        root.set("kernel", k);
    }
    return paths::writeFile(paths::stateFile(), root.dump(2) + "\n");
}

static std::string base64Encode(const unsigned char *data, size_t len)
{
    static const char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t)data[i] << 16;
        if (i + 1 < len) v |= (uint32_t)data[i + 1] << 8;
        if (i + 2 < len) v |= (uint32_t)data[i + 2];
        out.push_back(kTable[(v >> 18) & 63]);
        out.push_back(kTable[(v >> 12) & 63]);
        out.push_back(i + 1 < len ? kTable[(v >> 6) & 63] : '=');
        out.push_back(i + 2 < len ? kTable[v & 63] : '=');
    }
    return out;
}

static int base64Value(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static std::string base64Decode(const std::string &text)
{
    std::string out;
    out.reserve((text.size() / 4) * 3);
    uint32_t acc = 0;
    int bits = 0;
    for (char c : text) {
        if (c == '=') continue;
        int v = base64Value(c);
        if (v < 0) return std::string();
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back((char)((acc >> bits) & 0xFF));
        }
    }
    return out;
}

/* Cookies are encrypted at rest with DPAPI (current Windows user). */
static std::string protectCookie(const std::string &cookie)
{
    if (cookie.empty()) return std::string();
    DATA_BLOB in{};
    in.pbData = (BYTE *)cookie.data();
    in.cbData = (DWORD)cookie.size();
    DATA_BLOB out{};
    if (!CryptProtectData(&in, L"Wraith Spoofer account", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                          &out)) {
        return std::string();
    }
    std::string encoded = base64Encode(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return encoded;
}

static std::string unprotectCookie(const std::string &encoded)
{
    if (encoded.empty()) return std::string();
    std::string raw = base64Decode(encoded);
    if (raw.empty()) return std::string();
    DATA_BLOB in{};
    in.pbData = (BYTE *)raw.data();
    in.cbData = (DWORD)raw.size();
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        return std::string();
    }
    std::string cookie((const char *)out.pbData, out.cbData);
    LocalFree(out.pbData);
    return cookie;
}

bool loadAccounts(std::vector<RobloxAccount> *out)
{
    if (!out) return false;
    out->clear();
    std::string text;
    if (!paths::readFile(paths::accountsFile(), &text) || text.empty()) return false;
    Json root = Json::parse(text);
    if (!root.isArray()) return false;
    bool migrated = false;
    for (size_t i = 0; i < root.size(); i++) {
        const Json &e = root.at(i);
        RobloxAccount a;
        a.id = e.getInt("id", 0);
        a.username = e.getString("username");
        a.displayName = e.getString("displayName");
        a.avatarFile = e.getString("avatarFile");
        a.addedAt = e.getString("addedAt");
        a.lastLaunchedAt = e.getString("lastLaunchedAt");
        std::string encrypted = e.getString("cookieEnc");
        std::string plain = e.getString("cookie");
        if (!encrypted.empty()) {
            a.cookie = unprotectCookie(encrypted);
            if (a.cookie.empty() && !plain.empty()) a.cookie = plain;
        } else if (!plain.empty()) {
            a.cookie = plain;
            migrated = true;
        }
        if (a.id > 0) out->push_back(a);
    }
    if (migrated) saveAccounts(*out);
    return true;
}

bool saveAccounts(const std::vector<RobloxAccount> &accounts)
{
    paths::ensureDirectories();
    Json arr = Json::array();
    for (const auto &a : accounts) {
        Json e = Json::object();
        e.set("id", (long long)a.id);
        e.set("username", a.username);
        e.set("displayName", a.displayName);
        std::string encrypted = protectCookie(a.cookie);
        if (!encrypted.empty()) {
            e.set("cookieEnc", encrypted);
        } else if (!a.cookie.empty()) {
            e.set("cookie", a.cookie);
        }
        e.set("avatarFile", a.avatarFile);
        e.set("addedAt", a.addedAt);
        e.set("lastLaunchedAt", a.lastLaunchedAt);
        arr.push(e);
    }
    return paths::writeFile(paths::accountsFile(), arr.dump(2) + "\n");
}

std::string encodeIdentity(const Identity &identity) { return identityToJson(identity).dump(); }

bool decodeIdentity(const std::string &json, Identity *out)
{
    if (!out) return false;
    Json root = Json::parse(json);
    if (!root.isObject()) return false;
    *out = identityFromJson(root, catalog::newIdentity());
    return true;
}

std::string currentBootId() { return machineinfo::systemBootId(); }

bool bootChanged(const std::string &savedBootId)
{
    if (savedBootId.empty()) return false;
    long long saved = std::strtoll(savedBootId.c_str(), nullptr, 10);
    long long now = std::strtoll(currentBootId().c_str(), nullptr, 10);
    if (saved <= 0 || now <= 0) return false;
    long long diff = saved - now;
    if (diff < 0) diff = -diff;
    return diff > 10; /* a restart changes the boot moment, clock skew stays inside 10 s */
}

}  // namespace state
}  // namespace wraith
