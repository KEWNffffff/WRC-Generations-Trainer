#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "process_patcher.h"

#include "aob_scanner.h"

#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstring>
#include <sstream>

namespace wrcg {
namespace {

constexpr DWORD kProcessAccess = PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION |
                                 PROCESS_QUERY_INFORMATION | SYNCHRONIZE;

std::string FormatWin32Err(const char* prefix, DWORD err) {
    std::ostringstream oss;
    oss << prefix << " (Win32 error " << err << ")";
    return oss.str();
}

std::vector<DWORD> FindProcessIdsByName(const std::wstring& exeName) {
    std::vector<DWORD> pids;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return pids;
    }

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snap, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, exeName.c_str()) == 0) {
                pids.push_back(entry.th32ProcessID);
            }
        } while (Process32NextW(snap, &entry));
    }

    CloseHandle(snap);
    return pids;
}

bool FindMainModuleBase(HANDLE hProcess,
                        const std::wstring& targetName,
                        uintptr_t& outBase,
                        DWORD& outErr) {
    outBase = 0;
    outErr = ERROR_SUCCESS;

    DWORD cbNeeded = 0;
    std::vector<HMODULE> modules(64);
    if (!EnumProcessModulesEx(hProcess,
                              modules.data(),
                              static_cast<DWORD>(modules.size() * sizeof(HMODULE)),
                              &cbNeeded,
                              LIST_MODULES_64BIT)) {
        outErr = GetLastError();
        if (outErr == ERROR_SUCCESS) {
            outErr = ERROR_PARTIAL_COPY;
        }
        return false;
    }

    if (cbNeeded == 0) {
        outErr = ERROR_PARTIAL_COPY;
        return false;
    }

    const size_t totalMods = cbNeeded / sizeof(HMODULE);
    if (cbNeeded > modules.size() * sizeof(HMODULE)) {
        modules.resize(totalMods);
        if (!EnumProcessModulesEx(hProcess,
                                  modules.data(),
                                  cbNeeded,
                                  &cbNeeded,
                                  LIST_MODULES_64BIT)) {
            outErr = GetLastError();
            if (outErr == ERROR_SUCCESS) {
                outErr = ERROR_PARTIAL_COPY;
            }
            return false;
        }
    }

    const size_t count = (std::min)(totalMods, modules.size());
    if (count == 0 || modules[0] == nullptr) {
        outErr = ERROR_PARTIAL_COPY;
        return false;
    }

    for (size_t i = 0; i < count; ++i) {
        wchar_t modName[MAX_PATH] = {};
        if (GetModuleBaseNameW(hProcess, modules[i], modName, MAX_PATH) > 0) {
            if (_wcsicmp(modName, targetName.c_str()) == 0) {
                outBase = reinterpret_cast<uintptr_t>(modules[i]);
                return true;
            }
        }
    }

    outBase = reinterpret_cast<uintptr_t>(modules[0]);
    return true;
}

bool IsTransientStartupError(DWORD err) {
    return err == ERROR_PARTIAL_COPY;
}

}  // namespace

ProcessPatcher::ProcessPatcher(std::wstring targetProcessName, std::vector<PatchSpec> specs)
    : targetProcessName_(std::move(targetProcessName)), specs_(std::move(specs)) {}

ProcessPatcher::~ProcessPatcher() {
    std::string ignored;
    DisablePatches(ignored);
    ResetToDetached();
}

void ProcessPatcher::ResetToDetached() {
    if (hProcess_ != nullptr) {
        CloseHandle(hProcess_);
        hProcess_ = nullptr;
    }
    sites_.clear();
    latchedMismatchPid_ = 0;
    status_ = PatchStatus{};
}

bool ProcessPatcher::IsProcessAlive() const {
    if (hProcess_ == nullptr) {
        return false;
    }
    return WaitForSingleObject(hProcess_, 0) == WAIT_TIMEOUT;
}

bool ProcessPatcher::ReadRemoteBytes(uintptr_t addr,
                                     std::vector<uint8_t>& outBytes,
                                     DWORD& outErr) const {
    outErr = ERROR_SUCCESS;
    if (hProcess_ == nullptr || outBytes.empty()) {
        outErr = ERROR_INVALID_HANDLE;
        return false;
    }

    SIZE_T bytesRead = 0;
    if (!ReadProcessMemory(hProcess_,
                           reinterpret_cast<LPCVOID>(addr),
                           outBytes.data(),
                           outBytes.size(),
                           &bytesRead) ||
        bytesRead != outBytes.size()) {
        outErr = GetLastError();
        if (outErr == ERROR_SUCCESS) {
            outErr = ERROR_PARTIAL_COPY;
        }
        return false;
    }
    return true;
}

bool ProcessPatcher::WriteProtectedBytes(uintptr_t addr,
                                         const std::vector<uint8_t>& bytes,
                                         DWORD& outErr,
                                         bool* outModified) const {
    outErr = ERROR_SUCCESS;
    if (outModified != nullptr) {
        *outModified = false;
    }
    if (hProcess_ == nullptr || bytes.empty()) {
        outErr = ERROR_INVALID_HANDLE;
        return false;
    }

    LPVOID targetAddr = reinterpret_cast<LPVOID>(addr);
    const SIZE_T size = bytes.size();
    DWORD oldProtect = 0;

    if (!VirtualProtectEx(hProcess_, targetAddr, size, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        outErr = GetLastError();
        return false;
    }

    SIZE_T bytesWritten = 0;
    const BOOL writeOk = WriteProcessMemory(hProcess_,
                                            targetAddr,
                                            bytes.data(),
                                            size,
                                            &bytesWritten);
    const DWORD writeErr = writeOk ? ERROR_SUCCESS : GetLastError();

    DWORD unusedProtect = 0;
    const BOOL restoreOk = VirtualProtectEx(hProcess_, targetAddr, size, oldProtect, &unusedProtect);
    const DWORD restoreErr = restoreOk ? ERROR_SUCCESS : GetLastError();

    if (!writeOk || bytesWritten != size) {
        outErr = (writeErr != ERROR_SUCCESS) ? writeErr : ERROR_PARTIAL_COPY;
        return false;
    }

    if (outModified != nullptr) {
        *outModified = true;
    }

    FlushInstructionCache(hProcess_, targetAddr, size);

    if (!restoreOk) {
        outErr = restoreErr;
        return false;
    }

    return true;
}

void ProcessPatcher::RollbackSitesToOrig(const std::vector<size_t>& modifiedIndices) const {
    for (auto it = modifiedIndices.rbegin(); it != modifiedIndices.rend(); ++it) {
        const auto& site = sites_[*it];
        DWORD ignoredErr = 0;
        WriteProtectedBytes(site.address, site.spec.origBytes, ignoredErr);
    }
}

PatchStatus ProcessPatcher::RefreshAndPoll() {
    if (hProcess_ != nullptr) {
        if (IsProcessAlive()) {
            if (status_.state == AttachState::ErrorAobMismatch &&
                latchedMismatchPid_ == status_.pid) {
                return status_;
            }
            if (status_.state == AttachState::AttachedReady) {
                return status_;
            }
        }
        ResetToDetached();
    }

    const std::vector<DWORD> pids = FindProcessIdsByName(targetProcessName_);
    if (pids.empty()) {
        ResetToDetached();
        return status_;
    }

    const DWORD pid = pids.front();

    if (latchedMismatchPid_ == pid && status_.state == AttachState::ErrorAobMismatch) {
        return status_;
    }

    HANDLE proc = OpenProcess(kProcessAccess, FALSE, pid);
    if (proc == nullptr) {
        const DWORD err = GetLastError();
        if (err == ERROR_ACCESS_DENIED) {
            status_.state = AttachState::ErrorAccessDenied;
            status_.pid = pid;
            status_.moduleBase = 0;
            status_.isPatched = false;
            status_.detail = "Access denied opening target process";
            return status_;
        }
        ResetToDetached();
        return status_;
    }

    if (WaitForSingleObject(proc, 0) != WAIT_TIMEOUT) {
        CloseHandle(proc);
        ResetToDetached();
        return status_;
    }

    uintptr_t moduleBase = 0;
    DWORD enumErr = ERROR_SUCCESS;
    if (!FindMainModuleBase(proc, targetProcessName_, moduleBase, enumErr)) {
        CloseHandle(proc);
        if (enumErr == ERROR_ACCESS_DENIED) {
            status_.state = AttachState::ErrorAccessDenied;
            status_.pid = pid;
            status_.moduleBase = 0;
            status_.isPatched = false;
            status_.detail = "Access denied enumerating process modules";
            return status_;
        }
        ResetToDetached();
        return status_;
    }

    hProcess_ = proc;

    if (specs_.empty()) {
        sites_.clear();
        latchedMismatchPid_ = pid;
        status_.state = AttachState::ErrorAobMismatch;
        status_.pid = pid;
        status_.moduleBase = moduleBase;
        status_.isPatched = false;
        status_.detail = "No patch specifications configured";
        return status_;
    }

    std::vector<ResolvedSite> resolved;
    resolved.reserve(specs_.size());

    bool allOrig = true;
    bool allPatched = true;

    for (const auto& spec : specs_) {
        AobPattern pat;
        if (!AobPattern::Parse(spec.aobPattern, pat) ||
            spec.origBytes.empty() ||
            spec.origBytes.size() != spec.patchBytes.size() ||
            spec.patchOffsetInAob + spec.origBytes.size() > pat.bytes.size()) {
            sites_.clear();
            latchedMismatchPid_ = pid;
            status_.state = AttachState::ErrorAobMismatch;
            status_.pid = pid;
            status_.moduleBase = moduleBase;
            status_.isPatched = false;
            status_.detail = "Invalid patch specification: " + spec.id;
            return status_;
        }

        DWORD scanErr = ERROR_SUCCESS;
        const ScanResult scanRes = ScanRemoteTextSectionEx(hProcess_, moduleBase, pat, &scanErr);

        if (!IsProcessAlive()) {
            ResetToDetached();
            return status_;
        }

        if (scanErr != ERROR_SUCCESS) {
            if (IsTransientStartupError(scanErr)) {
                ResetToDetached();
                return status_;
            }
            if (scanErr == ERROR_ACCESS_DENIED) {
                ResetToDetached();
                status_.state = AttachState::ErrorAccessDenied;
                status_.pid = pid;
                status_.detail = FormatWin32Err("Access denied reading process memory", scanErr);
                return status_;
            }
            sites_.clear();
            latchedMismatchPid_ = pid;
            status_.state = AttachState::ErrorAobMismatch;
            status_.pid = pid;
            status_.moduleBase = moduleBase;
            status_.isPatched = false;
            status_.detail = scanRes.error;
            return status_;
        }

        if (!scanRes.uniqueOk) {
            sites_.clear();
            latchedMismatchPid_ = pid;
            status_.state = AttachState::ErrorAobMismatch;
            status_.pid = pid;
            status_.moduleBase = moduleBase;
            status_.isPatched = false;
            status_.detail = spec.id + ": " + scanRes.error;
            return status_;
        }

        const uintptr_t patchAddr = scanRes.address + spec.patchOffsetInAob;
        std::vector<uint8_t> current(spec.origBytes.size());
        DWORD readErr = ERROR_SUCCESS;
        if (!ReadRemoteBytes(patchAddr, current, readErr)) {
            if (!IsProcessAlive() || IsTransientStartupError(readErr)) {
                ResetToDetached();
                return status_;
            }
            sites_.clear();
            latchedMismatchPid_ = pid;
            status_.state = AttachState::ErrorAobMismatch;
            status_.pid = pid;
            status_.moduleBase = moduleBase;
            status_.isPatched = false;
            status_.detail = FormatWin32Err("Failed to read target patch bytes", readErr);
            return status_;
        }

        const bool matchesOrig = (current == spec.origBytes);
        const bool matchesPatch = (current == spec.patchBytes);
        if (!matchesOrig) {
            allOrig = false;
        }
        if (!matchesPatch) {
            allPatched = false;
        }

        resolved.push_back(ResolvedSite{spec, patchAddr});
    }

    if (allOrig && !allPatched) {
        sites_ = std::move(resolved);
        latchedMismatchPid_ = 0;
        status_.state = AttachState::AttachedReady;
        status_.pid = pid;
        status_.moduleBase = moduleBase;
        status_.isPatched = false;
        status_.detail = "Attached and ready";
        return status_;
    }

    if (allPatched && !allOrig) {
        sites_ = std::move(resolved);
        latchedMismatchPid_ = 0;
        status_.state = AttachState::AttachedReady;
        status_.pid = pid;
        status_.moduleBase = moduleBase;
        status_.isPatched = true;
        status_.detail = "Attached (patches already active)";
        return status_;
    }

    sites_.clear();
    latchedMismatchPid_ = pid;
    status_.state = AttachState::ErrorAobMismatch;
    status_.pid = pid;
    status_.moduleBase = moduleBase;
    status_.isPatched = false;
    status_.detail = "Target bytes do not match expected original or patched state";
    return status_;
}

bool ProcessPatcher::EnablePatches(std::string& outError) {
    outError.clear();

    if (hProcess_ == nullptr || !IsProcessAlive()) {
        ResetToDetached();
        outError = "Target process is not running";
        return false;
    }

    if (status_.state != AttachState::AttachedReady || sites_.empty()) {
        outError = status_.detail.empty() ? "Not attached or AOB mismatch" : status_.detail;
        return false;
    }

    bool allOrig = true;
    bool allPatched = true;

    for (const auto& site : sites_) {
        std::vector<uint8_t> current(site.spec.origBytes.size());
        DWORD readErr = ERROR_SUCCESS;
        if (!ReadRemoteBytes(site.address, current, readErr)) {
            if (!IsProcessAlive()) {
                ResetToDetached();
                outError = "Target process exited before patching";
                return false;
            }
            outError = FormatWin32Err("Pre-patch byte verification failed", readErr);
            return false;
        }

        const bool matchesOrig = (current == site.spec.origBytes);
        const bool matchesPatch = (current == site.spec.patchBytes);
        if (!matchesOrig) {
            allOrig = false;
        }
        if (!matchesPatch) {
            allPatched = false;
        }
        if (!matchesOrig && !matchesPatch) {
            sites_.clear();
            latchedMismatchPid_ = status_.pid;
            status_.state = AttachState::ErrorAobMismatch;
            status_.isPatched = false;
            status_.detail = "Unexpected bytes at patch site " + site.spec.id;
            outError = status_.detail;
            return false;
        }
    }

    if (allPatched && !allOrig) {
        status_.isPatched = true;
        return true;
    }

    if (!allOrig) {
        sites_.clear();
        latchedMismatchPid_ = status_.pid;
        status_.state = AttachState::ErrorAobMismatch;
        status_.isPatched = false;
        status_.detail = "Mixed patch state detected at target sites";
        outError = status_.detail;
        return false;
    }

    std::vector<size_t> modifiedIndices;
    modifiedIndices.reserve(sites_.size());

    for (size_t i = 0; i < sites_.size(); ++i) {
        const auto& site = sites_[i];
        DWORD writeErr = ERROR_SUCCESS;
        bool bytesWritten = false;
        if (!WriteProtectedBytes(site.address, site.spec.patchBytes, writeErr, &bytesWritten)) {
            if (bytesWritten) {
                modifiedIndices.push_back(i);
            }
            RollbackSitesToOrig(modifiedIndices);
            if (!IsProcessAlive()) {
                ResetToDetached();
                outError = "Target process exited during patching";
                return false;
            }
            outError = FormatWin32Err(("Failed to write patch " + site.spec.id).c_str(), writeErr);
            return false;
        }
        modifiedIndices.push_back(i);
    }

    status_.isPatched = true;
    status_.detail = "Patches active";
    return true;
}

bool ProcessPatcher::DisablePatches(std::string& outError) {
    outError.clear();

    if (hProcess_ == nullptr || status_.state == AttachState::Detached) {
        ResetToDetached();
        return true;
    }

    if (!IsProcessAlive()) {
        ResetToDetached();
        return true;
    }

    if (status_.state != AttachState::AttachedReady || sites_.empty()) {
        status_.isPatched = false;
        return true;
    }

    for (const auto& site : sites_) {
        std::vector<uint8_t> current(site.spec.origBytes.size());
        DWORD readErr = ERROR_SUCCESS;
        if (!ReadRemoteBytes(site.address, current, readErr)) {
            if (!IsProcessAlive()) {
                ResetToDetached();
                return true;
            }
            outError = FormatWin32Err("Failed to read bytes during restore", readErr);
            return false;
        }

        if (current == site.spec.origBytes) {
            continue;
        }

        if (current != site.spec.patchBytes) {
            outError = "Unexpected bytes at site " + site.spec.id + " during restore";
            return false;
        }

        DWORD writeErr = ERROR_SUCCESS;
        if (!WriteProtectedBytes(site.address, site.spec.origBytes, writeErr)) {
            if (!IsProcessAlive()) {
                ResetToDetached();
                return true;
            }
            outError = FormatWin32Err(("Failed to restore patch " + site.spec.id).c_str(), writeErr);
            return false;
        }
    }

    status_.isPatched = false;
    status_.detail = "Attached and ready";
    return true;
}

PatchStatus ProcessPatcher::GetStatus() const {
    return status_;
}

}  // namespace wrcg
