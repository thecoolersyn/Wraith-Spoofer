/* The spoof / revert flows and verification, shared by the app and wraithctl. */
#pragma once

#include <string>
#include <vector>

#include "byovd.h"
#include "machine_info.h"
#include "state.h"

namespace wraith {

/* Progress sink: the GUI renders these into the flow overlay, the CLI prints them. */
struct FlowLogger {
    virtual ~FlowLogger() {}
    virtual void logBegin(const std::string &text) = 0;
    virtual void logDone(const std::string &detail) = 0;
    virtual void logFail(const std::string &detail) = 0;
    virtual void progress(double value) = 0;
};

struct FlowOutcome {
    bool ok = false;
    std::string error;
    unsigned kernelApplied = 0;
    unsigned kernelUnsupported = 0;
    unsigned kernelFailed = 0;
};

namespace flow {

FlowOutcome spoof(State *state, const RealMachineInfo &real, FlowLogger *log);
FlowOutcome revert(State *state, FlowLogger *log);

/* Detects that Windows restarted since the spoof was applied (the mapped
   payload and the hooks are gone after a restart) and restores the user-mode
   values. Returns a banner message, or an empty string when nothing had to be
   restored. */
std::string bootCheck(State *state);

/* Read-only: iQVW64 + ntoskrnl + SMBIOS pattern + table validation, no writes. */
bool probeKernel(byovd::ProbeReport *report, std::string *error);

/* Read-only comparison of the live machine against the active identity. */
void verify(const Identity &identity, const RealMachineInfo &real, std::vector<std::string> *lines, bool *allMatch,
            int *mismatchCount, bool advanced = true);

}  // namespace flow
}  // namespace wraith
