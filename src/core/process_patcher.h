#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace wrcg {

enum class AttachState {
    Detached,
    AttachedReady,
    ErrorAccessDenied,
    ErrorAobMismatch
};

struct PatchSpec {
    std::string id;
    std::string aobPattern;
    size_t patchOffsetInAob = 0;
    std::vector<uint8_t> origBytes;
    std::vector<uint8_t> patchBytes;
};

struct PatchStatus {
    AttachState state = AttachState::Detached;
    DWORD pid = 0;
    uintptr_t moduleBase = 0;
    bool isPatched = false;
    std::string detail;
};

class ProcessPatcher {
public:
    explicit ProcessPatcher(std::wstring targetProcessName = L"WRCG.exe",
                            std::vector<PatchSpec> specs = {});
    ~ProcessPatcher();

    ProcessPatcher(const ProcessPatcher&) = delete;
    ProcessPatcher& operator=(const ProcessPatcher&) = delete;

    PatchStatus RefreshAndPoll();
    bool EnablePatches(std::string& outError);
    bool DisablePatches(std::string& outError);
    PatchStatus GetStatus() const;

private:
    struct ResolvedSite {
        PatchSpec spec;
        uintptr_t address = 0;
    };

    void ResetToDetached();
    bool IsProcessAlive() const;
    bool ReadRemoteBytes(uintptr_t addr, std::vector<uint8_t>& outBytes, DWORD& outErr) const;
    bool WriteProtectedBytes(uintptr_t addr,
                             const std::vector<uint8_t>& bytes,
                             DWORD& outErr,
                             bool* outModified = nullptr) const;
    void RollbackSitesToOrig(const std::vector<size_t>& modifiedIndices) const;

    std::wstring targetProcessName_;
    std::vector<PatchSpec> specs_;

    HANDLE hProcess_ = nullptr;
    DWORD latchedMismatchPid_ = 0;
    std::vector<ResolvedSite> sites_;
    PatchStatus status_;
};

}  // namespace wrcg
