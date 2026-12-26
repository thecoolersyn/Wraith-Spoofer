/*
 * BYOVD kernel loader — port of the Real 3.4.4 spoofer kernel phase
 * (opiumwarefree/reconstructed/real-spoofer/src/phase_kernel.cpp).
 *
 * iQVW64.SYS (Intel's vulnerable Network Adapter Diagnostic driver, device
 * \\.\Nal, IOCTL 0x80862007) gives us a kernel memory read/write primitive.
 * With it this loader:
 *   - writes iQVW64 to %TEMP%, loads it with NtLoadDriver under a random
 *     service name, opens \\.\Nal;
 *   - hides the driver's LDR BaseDllName and removes it from the kernel
 *     driver cache (PiDDBCacheTable) on a best-effort basis;
 *   - maps an x64 driver image into non-paged pool (relocations, security
 *     cookie, kernel import resolution) and calls its DriverEntry through a
 *     temporary NtAddAtom syscall stub;
 *   - can call the resident payload's entry again (restore) and free its pool.
 *
 * No test signing is needed: the only signed driver Windows loads is iQVW64.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../shared/wraith_payload.h"

namespace wraith {
namespace byovd {

struct ProbeReport {
    bool vulnerableDriverLoaded = false;
    bool ntoskrnlFound = false;
    bool smbiosPatternFound = false;
    bool tableValid = false;
    unsigned smbiosLength = 0;
    unsigned smbiosStructures = 0;
    unsigned long long physical = 0;
    std::string notes;
};

struct MapResult {
    bool ok = false;
    std::string error;
    uint64_t payloadBase = 0;  /* kernel VA of the mapped image             */
    uint64_t entry = 0;        /* payloadBase + entry RVA                   */
    uint64_t pool = 0;         /* ExAllocatePoolWithTag pointer (for freeing) */
    uint64_t configAddr = 0;   /* kernel VA of wraith_payload_config        */
    uint32_t configSize = 0;
    uint32_t firstSectionVa = 0;
    uint32_t tailSize = 0;
    int32_t driverStatus = 0;
    std::vector<uint8_t> configOut; /* wraith_payload_config read back     */
};

/* One iQVW64 session: the vulnerable driver is loaded once and reused for
   mapping, calling the resident payload and freeing its pool. */
class VulnerableLoader {
public:
    VulnerableLoader();
    ~VulnerableLoader();
    VulnerableLoader(const VulnerableLoader &) = delete;
    VulnerableLoader &operator=(const VulnerableLoader &) = delete;

    bool open(const std::string &driverPath, std::string *error);
    void close();
    bool isOpen() const;

    /* Map an x64 driver image into pool and call its DriverEntry.
       `config` (optional) is written over the WRAITH_PAYLOAD_MAGIC_TEXT struct
       in a writable section of the staged image; the same struct is read back
       from kernel memory afterwards. When `keepResident` is set the pool
       allocation is kept so callEntry() can run the payload again later. */
    bool mapPayload(const std::vector<uint8_t> &image, const std::vector<uint8_t> &config, bool keepResident,
                    MapResult *out, std::string *error);

    /* Write `config` into the resident payload's config struct and call its
       entry again (RESTORE), reading the result back. */
    bool callEntry(const MapResult &mapped, const std::vector<uint8_t> &config, std::vector<uint8_t> *configOut,
                   int32_t *driverStatus, std::string *error);

    bool freePool(uint64_t pool, std::string *error);

    /* Kernel base of ntoskrnl.exe as resolved through the module list (valid
       while a session is open). */
    uint64_t ntoskrnlBase() const;

    /* Reads-only check: resolve ntoskrnl, find the SMBIOS globals with the
       payload's patterns and validate the mapped table. Writes nothing. */
    bool probeSmbios(ProbeReport *out, std::string *error);

    /* Convenience: open a session, probe, close. */
    static bool runProbe(const std::string &driverPath, ProbeReport *out, std::string *error);

private:
    struct Impl;
    Impl *impl_;
};

/* Paths the loader reads from (next to the executable by default). */
std::string defaultVulnerableDriverPath();
std::string defaultPayloadPath();
std::string defaultRealDriverPath();
bool readWholeFile(const std::string &path, std::vector<uint8_t> *out);
std::string formatHex64(uint64_t value);
bool parseHex64(const std::string &text, uint64_t *out);

}  // namespace byovd
}  // namespace wraith
