#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "../src/core/aob_scanner.h"
#include "../src/core/process_patcher.h"
#include "../src/core/settings.h"
#include "../src/core/wrcg_patches.h"

namespace {

namespace fs = std::filesystem;

struct MockTargetSharedState {
    uint64_t magic;
    volatile uint64_t heartbeat;
    volatile uint64_t timer1;
    volatile uint64_t timer2;
};

constexpr uint64_t kMockMagic = 0x575243474D4F434BULL;

int g_failures = 0;

#define CHECK(cond, msg)                                                                  \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " (" << #cond << ") " \
                      << (msg) << "\n";                                                   \
            ++g_failures;                                                                 \
            return false;                                                                 \
        }                                                                                 \
    } while (0)

std::vector<wrcg::PatchSpec> CreateMockPatchSpecs() {
    return {
        wrcg::PatchSpec{
            "mock_primary_add",
            "41 BA 68 24 57 13 41 81 F2 57 13 68 24 ?? ?? ?? 41 BB 10 32 54 76 41 81 F3 67 45 23 01",
            13,
            {0x83, 0x01, 0x01},
            {0x90, 0x90, 0x90},
        },
        wrcg::PatchSpec{
            "mock_secondary_add",
            "41 BA E0 AC 68 24 41 81 F2 DF 9B 57 13 ?? ?? ?? 41 BB 21 43 65 87 41 81 F3 98 BA DC FE",
            13,
            {0x83, 0x01, 0x02},
            {0x90, 0x90, 0x90},
        },
    };
}

wrcg::PatchSpec CreateMockPrimaryOnlySpec() {
    return CreateMockPatchSpecs()[0];
}

wrcg::PatchSpec CreateMockDuplicateSpec() {
    return wrcg::PatchSpec{
        "mock_duplicate",
        "41 BA 17 9E 3C 5A 41 81 F2 5A 3C 9E 17 90 90 90 41 BB 28 8F 4D 6B 41 81 F3 6B 4D 8F 28",
        13,
        {0x90, 0x90, 0x90},
        {0xCC, 0xCC, 0xCC},
    };
}

wrcg::PatchSpec CreateMockNonExistentSpec() {
    return wrcg::PatchSpec{
        "mock_missing",
        "41 BA DE AD BE EF 41 81 F2 CA FE BA BE ?? ?? ?? 41 BB 11 22 33 44 41 81 F3 55 66 77 88",
        13,
        {0x90, 0x90, 0x90},
        {0xCC, 0xCC, 0xCC},
    };
}

fs::path GetExeDir() {
    wchar_t buf[MAX_PATH] = {};
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return fs::path(std::wstring(buf, len)).parent_path();
}

fs::path FindWrcgExePath() {
    fs::path exeDir = GetExeDir();
    std::vector<fs::path> candidates = {
        exeDir / L".." / L".." / L"WRCG.exe",
        exeDir / L".." / L"WRCG.exe",
        fs::current_path() / L"WRCG.exe",
        fs::current_path() / L".." / L"WRCG.exe",
    };
    for (const auto& p : candidates) {
        std::error_code ec;
        fs::path norm = fs::weakly_canonical(p, ec);
        if (!ec && fs::is_regular_file(norm, ec)) {
            return norm;
        }
    }
    return {};
}

class MockChildProcess {
public:
    MockChildProcess() = default;
    ~MockChildProcess() { Stop(); }

    MockChildProcess(const MockChildProcess&) = delete;
    MockChildProcess& operator=(const MockChildProcess&) = delete;

    bool Start(const fs::path& sourceExePath, int seqId) {
        std::error_code ec;
        fs::path tempDir = fs::temp_directory_path(ec);
        if (ec) {
            return false;
        }

        std::wostringstream nameStream;
        nameStream << L"wrcg_mock_" << GetCurrentProcessId() << L"_" << seqId << L".exe";
        exeName_ = nameStream.str();
        tempExePath_ = tempDir / exeName_;

        if (!fs::copy_file(sourceExePath, tempExePath_, fs::copy_options::overwrite_existing, ec)) {
            return false;
        }

        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;

        HANDLE hReadPipe = nullptr;
        HANDLE hWritePipe = nullptr;
        if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) {
            return false;
        }
        SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = hWritePipe;
        si.hStdError = hWritePipe;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

        PROCESS_INFORMATION pi{};
        std::wstring cmdLine = L"\"" + tempExePath_.wstring() + L"\"";
        BOOL ok = CreateProcessW(tempExePath_.c_str(),
                                 cmdLine.data(),
                                 nullptr,
                                 nullptr,
                                 TRUE,
                                 CREATE_NO_WINDOW,
                                 nullptr,
                                 nullptr,
                                 &si,
                                 &pi);
        CloseHandle(hWritePipe);
        if (!ok) {
            CloseHandle(hReadPipe);
            return false;
        }

        hProcess_ = pi.hProcess;
        hThread_ = pi.hThread;
        pid_ = pi.dwProcessId;

        // Wait for READY line from mock_target stdout (up to 5s).
        std::string lineBuf;
        const DWORD startTick = GetTickCount();
        bool ready = false;
        while (GetTickCount() - startTick < 5000) {
            DWORD avail = 0;
            if (PeekNamedPipe(hReadPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                char ch[256] = {};
                DWORD readBytes = 0;
                if (ReadFile(hReadPipe, ch, sizeof(ch) - 1, &readBytes, nullptr) && readBytes > 0) {
                    lineBuf.append(ch, readBytes);
                    if (lineBuf.find("READY ") != std::string::npos) {
                        ready = true;
                        break;
                    }
                }
            } else {
                if (WaitForSingleObject(hProcess_, 10) == WAIT_OBJECT_0) {
                    break;
                }
            }
        }
        CloseHandle(hReadPipe);
        if (!ready) {
            Stop();
            return false;
        }

        wchar_t shmName[128] = {};
        wchar_t exitEventName[128] = {};
        std::swprintf(shmName, 128, L"Local\\WRCG_MockTarget_Shm_%lu", pid_);
        std::swprintf(exitEventName, 128, L"Local\\WRCG_MockTarget_Exit_%lu", pid_);

        hMap_ = OpenFileMappingW(FILE_MAP_READ, FALSE, shmName);
        if (!hMap_) {
            Stop();
            return false;
        }
        shm_ = static_cast<const MockTargetSharedState*>(
            MapViewOfFile(hMap_, FILE_MAP_READ, 0, 0, sizeof(MockTargetSharedState)));
        if (!shm_ || shm_->magic != kMockMagic) {
            Stop();
            return false;
        }

        hExitEvent_ = OpenEventW(EVENT_MODIFY_STATE, FALSE, exitEventName);
        return true;
    }

    void TerminateImmediately() {
        if (hProcess_) {
            TerminateProcess(hProcess_, 0xDEAD);
            WaitForSingleObject(hProcess_, 3000);
        }
    }

    void Stop() {
        if (hExitEvent_) {
            SetEvent(hExitEvent_);
            CloseHandle(hExitEvent_);
            hExitEvent_ = nullptr;
        }
        if (shm_) {
            UnmapViewOfFile(shm_);
            shm_ = nullptr;
        }
        if (hMap_) {
            CloseHandle(hMap_);
            hMap_ = nullptr;
        }
        if (hProcess_) {
            if (WaitForSingleObject(hProcess_, 1500) != WAIT_OBJECT_0) {
                TerminateProcess(hProcess_, 1);
                WaitForSingleObject(hProcess_, 2000);
            }
            CloseHandle(hProcess_);
            hProcess_ = nullptr;
        }
        if (hThread_) {
            CloseHandle(hThread_);
            hThread_ = nullptr;
        }
        if (!tempExePath_.empty()) {
            std::error_code ec;
            fs::remove(tempExePath_, ec);
            tempExePath_.clear();
        }
    }

    const std::wstring& ExeName() const { return exeName_; }
    DWORD Pid() const { return pid_; }
    HANDLE ProcessHandle() const { return hProcess_; }
    const MockTargetSharedState* Shm() const { return shm_; }

    bool WaitForHeartbeats(uint64_t minTicks, DWORD timeoutMs = 2000) const {
        if (!shm_) {
            return false;
        }
        const uint64_t startHb = shm_->heartbeat;
        const DWORD startMs = GetTickCount();
        while (GetTickCount() - startMs < timeoutMs) {
            if (shm_->heartbeat >= startHb + minTicks) {
                return true;
            }
            Sleep(10);
        }
        return false;
    }

private:
    std::wstring exeName_;
    fs::path tempExePath_;
    HANDLE hProcess_ = nullptr;
    HANDLE hThread_ = nullptr;
    DWORD pid_ = 0;
    HANDLE hMap_ = nullptr;
    const MockTargetSharedState* shm_ = nullptr;
    HANDLE hExitEvent_ = nullptr;
};

bool TestAobParseAndScanBuffer() {
    std::cout << "[TEST] TestAobParseAndScanBuffer...\n";
    wrcg::AobPattern pat;

    // Valid pattern with mixed case, single '?' and '??', tabs/newlines
    CHECK(wrcg::AobPattern::Parse("  f3 0F ? ??\t58\nc6  ", pat), "valid pattern parse");
    CHECK(pat.bytes.size() == 6 && pat.mask.size() == 6, "parsed length == 6");
    CHECK(pat.bytes[0] == 0xF3 && pat.mask[0], "byte 0 exact");
    CHECK(pat.bytes[1] == 0x0F && pat.mask[1], "byte 1 exact");
    CHECK(!pat.mask[2] && !pat.mask[3], "wildcards masked false");
    CHECK(pat.bytes[4] == 0x58 && pat.mask[4], "byte 4 exact");
    CHECK(pat.bytes[5] == 0xC6 && pat.mask[5], "byte 5 exact");

    // Invalid patterns
    CHECK(!wrcg::AobPattern::Parse("", pat), "empty rejected");
    CHECK(!wrcg::AobPattern::Parse("   \t\n ", pat), "whitespace rejected");
    if (wrcg::AobPattern::Parse("?? ? ??", pat)) {
        const uint8_t sample[5] = {1, 2, 3, 4, 5};
        auto resAllWild = wrcg::ScanBuffer(sample, sizeof(sample), 0x1000, pat);
        CHECK(!resAllWild.uniqueOk && resAllWild.matchCount == 3,
              "all-wildcard cannot be unique on multi-byte buffer");
    }
    CHECK(!wrcg::AobPattern::Parse("F3 0", pat), "1-char token rejected");
    CHECK(!wrcg::AobPattern::Parse("F3 0F1", pat), "3-char token rejected");
    CHECK(!wrcg::AobPattern::Parse("F3 ZZ", pat), "non-hex rejected");
    CHECK(!wrcg::AobPattern::Parse("F3 1G", pat), "non-hex second nibble rejected");

    // ScanBuffer tests
    const std::vector<uint8_t> buf = {0xAA, 0xAA, 0xAA, 0x11, 0x22, 0x33, 0x44, 0x99, 0x11, 0xFF, 0x33};
    const uintptr_t base = 0x140001000ULL;

    // 0 matches
    CHECK(wrcg::AobPattern::Parse("DE AD BE EF", pat), "parse missing");
    auto res0 = wrcg::ScanBuffer(buf.data(), buf.size(), base, pat);
    CHECK(!res0.uniqueOk && res0.matchCount == 0, "0 matches");

    // 1 exact match at boundary end? Let's test start and middle and end
    CHECK(wrcg::AobPattern::Parse("11 22 33 44", pat), "parse exact");
    auto res1 = wrcg::ScanBuffer(buf.data(), buf.size(), base, pat);
    CHECK(res1.uniqueOk && res1.matchCount == 1 && res1.address == base + 3, "1 exact match");

    // Wildcard yielding 2 matches
    CHECK(wrcg::AobPattern::Parse("11 ?? 33", pat), "parse wildcard 2 matches");
    auto res2 = wrcg::ScanBuffer(buf.data(), buf.size(), base, pat);
    CHECK(!res2.uniqueOk && res2.matchCount == 2, "2 wildcard matches");

    // Overlapping matches at start (AA AA in AA AA AA)
    CHECK(wrcg::AobPattern::Parse("AA AA", pat), "parse overlap");
    auto resOverlap = wrcg::ScanBuffer(buf.data(), buf.size(), base, pat);
    CHECK(!resOverlap.uniqueOk && resOverlap.matchCount == 2, "overlapping matches counted");

    // Boundary match at end (FF 33)
    CHECK(wrcg::AobPattern::Parse("FF 33", pat), "parse tail");
    auto resTail = wrcg::ScanBuffer(buf.data(), buf.size(), base, pat);
    CHECK(resTail.uniqueOk && resTail.matchCount == 1 && resTail.address == base + buf.size() - 2,
          "tail boundary match");

    // Buffer smaller than pattern
    CHECK(wrcg::AobPattern::Parse("AA AA AA AA AA AA AA AA AA AA AA AA", pat), "parse longer");
    auto resShort = wrcg::ScanBuffer(buf.data(), buf.size(), base, pat);
    CHECK(!resShort.uniqueOk && resShort.matchCount == 0, "short buffer returns 0");

    std::cout << "[PASS] TestAobParseAndScanBuffer\n";
    return true;
}

bool TestWrcgDiskTextSectionReadOnly() {
    std::cout << "[TEST] TestWrcgDiskTextSectionReadOnly...\n";
    const fs::path wrcgPath = FindWrcgExePath();
    CHECK(!wrcgPath.empty(), "Locate WRCG.exe on disk");

    std::ifstream file(wrcgPath, std::ios::binary | std::ios::ate);
    CHECK(file.is_open(), "Open WRCG.exe read-only");
    const std::streamsize fileSize = file.tellg();
    CHECK(fileSize > 0x1000, "WRCG.exe non-empty");
    file.seekg(0, std::ios::beg);

    std::vector<uint8_t> pe(static_cast<size_t>(fileSize));
    CHECK(file.read(reinterpret_cast<char*>(pe.data()), fileSize).good(), "Read WRCG.exe");

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(pe.data());
    CHECK(dos->e_magic == IMAGE_DOS_SIGNATURE, "Valid DOS header");
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(pe.data() + dos->e_lfanew);
    CHECK(nt->Signature == IMAGE_NT_SIGNATURE, "Valid NT header");
    CHECK(nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC, "Valid PE32+");

    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    const IMAGE_SECTION_HEADER* textSec = nullptr;
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (std::strncmp(reinterpret_cast<const char*>(sec[i].Name), ".text", 5) == 0) {
            textSec = &sec[i];
            break;
        }
    }
    CHECK(textSec != nullptr, "Found .text section");

    const size_t scanSize = std::min(textSec->Misc.VirtualSize, textSec->SizeOfRawData);
    CHECK(textSec->PointerToRawData + scanSize <= pe.size(), ".text bounds valid");

    std::vector<uint8_t> textCopy(pe.begin() + textSec->PointerToRawData,
                                  pe.begin() + textSec->PointerToRawData + scanSize);

    const auto specs = wrcg::CreateWrcgTimerPatchSpecs();
    CHECK(specs.size() == 3, "3 production specs");

    const uintptr_t expectedRvas[3] = {0x115A660, 0x115A809, 0x85AB67};
    for (size_t i = 0; i < specs.size(); ++i) {
        wrcg::AobPattern pat;
        CHECK(wrcg::AobPattern::Parse(specs[i].aobPattern, pat), "Parse production AOB");

        const auto res = wrcg::ScanBuffer(textCopy.data(), textCopy.size(), textSec->VirtualAddress, pat);
        CHECK(res.uniqueOk && res.matchCount == 1, "Production AOB unique match == 1");
        CHECK(res.address == expectedRvas[i], "Production AOB exact RVA");

        const size_t patchOffInText = static_cast<size_t>(res.address - textSec->VirtualAddress) + specs[i].patchOffsetInAob;
        CHECK(patchOffInText + specs[i].origBytes.size() <= textCopy.size(), "Patch offset inside .text");
        CHECK(std::memcmp(textCopy.data() + patchOffInText,
                          specs[i].origBytes.data(),
                          specs[i].origBytes.size()) == 0,
              "origBytes match at patch offset");

        // Apply patch bytes to in-memory copy only
        std::memcpy(textCopy.data() + patchOffInText,
                    specs[i].patchBytes.data(),
                    specs[i].patchBytes.size());
    }

    // Re-scan in-memory patched .text copy
    for (size_t i = 0; i < specs.size(); ++i) {
        wrcg::AobPattern pat;
        CHECK(wrcg::AobPattern::Parse(specs[i].aobPattern, pat), "Parse production AOB post-patch");
        const auto res = wrcg::ScanBuffer(textCopy.data(), textCopy.size(), textSec->VirtualAddress, pat);
        CHECK(res.uniqueOk && res.matchCount == 1, "Post-patch wildcard AOB still unique == 1");
        CHECK(res.address == expectedRvas[i], "Post-patch RVA unchanged");
    }

    std::cout << "[PASS] TestWrcgDiskTextSectionReadOnly\n";
    return true;
}

bool VerifyRemoteSitesProtection(HANDLE hProcess,
                                 uintptr_t moduleBase,
                                 const std::vector<wrcg::PatchSpec>& specs,
                                 DWORD expectedProtect) {
    for (const auto& spec : specs) {
        wrcg::AobPattern pat;
        if (!wrcg::AobPattern::Parse(spec.aobPattern, pat)) {
            return false;
        }
        auto res = wrcg::ScanRemoteTextSection(hProcess, moduleBase, pat);
        if (!res.uniqueOk || res.matchCount != 1) {
            return false;
        }
        MEMORY_BASIC_INFORMATION mbi{};
        const uintptr_t patchAddr = res.address + spec.patchOffsetInAob;
        if (VirtualQueryEx(hProcess, reinterpret_cast<LPCVOID>(patchAddr), &mbi, sizeof(mbi)) == 0) {
            return false;
        }
        if (mbi.Protect != expectedProtect) {
            std::cerr << "[FAIL] Unexpected page protect 0x" << std::hex << mbi.Protect
                      << " expected 0x" << expectedProtect << std::dec << "\n";
            return false;
        }
    }
    return true;
}

bool TestCrossProcessLifecycleAndSync(const fs::path& mockExe) {
    std::cout << "[TEST] TestCrossProcessLifecycleAndSync...\n";
    MockChildProcess child;
    CHECK(child.Start(mockExe, 1), "Start mock_target child");

    // 1. Verify simulated timers are advancing before patching
    CHECK(child.WaitForHeartbeats(3), "Wait for heartbeats before patch");
    const uint64_t t1Before = child.Shm()->timer1;
    const uint64_t t2Before = child.Shm()->timer2;
    CHECK(child.WaitForHeartbeats(5), "Wait 5 more heartbeats");
    CHECK(child.Shm()->timer1 > t1Before, "timer1 advancing before patch");
    CHECK(child.Shm()->timer2 > t2Before, "timer2 advancing before patch");

    const auto specs = CreateMockPatchSpecs();
    {
        wrcg::ProcessPatcher patcher1(child.ExeName(), specs);
        auto st = patcher1.RefreshAndPoll();
        CHECK(st.state == wrcg::AttachState::AttachedReady, "patcher1 AttachedReady");
        CHECK(st.pid == child.Pid(), "patcher1 matched child PID");
        CHECK(st.moduleBase != 0, "patcher1 resolved moduleBase");
        CHECK(!st.isPatched, "patcher1 initially unpatched");

        CHECK(VerifyRemoteSitesProtection(child.ProcessHandle(), st.moduleBase, specs, PAGE_EXECUTE_READ),
              ".text protection is PAGE_EXECUTE_READ before patch");

        std::string err;
        CHECK(patcher1.EnablePatches(err), "EnablePatches succeeds");
        CHECK(patcher1.GetStatus().isPatched, "isPatched == true after EnablePatches");

        CHECK(VerifyRemoteSitesProtection(child.ProcessHandle(), st.moduleBase, specs, PAGE_EXECUTE_READ),
              ".text protection restored to PAGE_EXECUTE_READ after patch");

        // Wait a couple heartbeats for any in-flight loop iteration, then assert timers are frozen
        CHECK(child.WaitForHeartbeats(2), "Sync heartbeat post-patch");
        const uint64_t t1Frozen = child.Shm()->timer1;
        const uint64_t t2Frozen = child.Shm()->timer2;
        CHECK(child.WaitForHeartbeats(8), "Heartbeat still advancing while patched");
        CHECK(child.Shm()->timer1 == t1Frozen, "timer1 frozen after EnablePatches");
        CHECK(child.Shm()->timer2 == t2Frozen, "timer2 frozen after EnablePatches");

        // Idempotent EnablePatches
        CHECK(patcher1.EnablePatches(err), "Idempotent EnablePatches succeeds");
        CHECK(patcher1.GetStatus().isPatched, "Still patched after idempotent call");
        CHECK(child.WaitForHeartbeats(4), "Heartbeat continues");
        CHECK(child.Shm()->timer1 == t1Frozen && child.Shm()->timer2 == t2Frozen,
              "Timers remain frozen after idempotent EnablePatches");

        // Reconnect state sync: second ProcessPatcher attaches to already-patched target
        {
            wrcg::ProcessPatcher patcher2(child.ExeName(), specs);
            auto st2 = patcher2.RefreshAndPoll();
            CHECK(st2.state == wrcg::AttachState::AttachedReady, "patcher2 AttachedReady");
            CHECK(st2.pid == child.Pid(), "patcher2 matched child PID");
            CHECK(st2.isPatched, "patcher2 synced isPatched == true from patched target");

            // Disable via patcher2
            CHECK(patcher2.DisablePatches(err), "patcher2 DisablePatches succeeds");
            CHECK(!patcher2.GetStatus().isPatched, "patcher2 isPatched == false after disable");
            CHECK(VerifyRemoteSitesProtection(child.ProcessHandle(), st2.moduleBase, specs, PAGE_EXECUTE_READ),
                  ".text protection remains PAGE_EXECUTE_READ after disable");
        }

        // Verify timers resumed advancing
        const uint64_t t1ResumedStart = child.Shm()->timer1;
        const uint64_t t2ResumedStart = child.Shm()->timer2;
        CHECK(child.WaitForHeartbeats(6), "Wait heartbeats after DisablePatches");
        CHECK(child.Shm()->timer1 > t1ResumedStart, "timer1 resumed advancing");
        CHECK(child.Shm()->timer2 > t2ResumedStart, "timer2 resumed advancing");
    }

    // 2. Verify RAII destructor auto-restores patches when leaving scope while patched
    {
        wrcg::ProcessPatcher patcherRaii(child.ExeName(), specs);
        auto st = patcherRaii.RefreshAndPoll();
        CHECK(st.state == wrcg::AttachState::AttachedReady && !st.isPatched, "RAII patcher ready");
        std::string err;
        CHECK(patcherRaii.EnablePatches(err), "RAII patcher enables patches");
        CHECK(child.WaitForHeartbeats(2), "Sync heartbeat");
        const uint64_t t1Frozen = child.Shm()->timer1;
        CHECK(child.WaitForHeartbeats(5), "Verify frozen in RAII scope");
        CHECK(child.Shm()->timer1 == t1Frozen, "timer1 frozen inside RAII scope");
    }
    // Outside scope, destructor should have restored original bytes
    {
        wrcg::ProcessPatcher verifyPatcher(child.ExeName(), specs);
        auto st = verifyPatcher.RefreshAndPoll();
        CHECK(st.state == wrcg::AttachState::AttachedReady && !st.isPatched,
              "Target restored to unpatched after RAII destructor");
        const uint64_t t1Start = child.Shm()->timer1;
        CHECK(child.WaitForHeartbeats(5), "Wait after RAII restore");
        CHECK(child.Shm()->timer1 > t1Start, "timer1 resumed after RAII destructor");
    }

    std::cout << "[PASS] TestCrossProcessLifecycleAndSync\n";
    return true;
}

bool TestNegativeInvariants(const fs::path& mockExe) {
    std::cout << "[TEST] TestNegativeInvariants...\n";
    MockChildProcess child;
    CHECK(child.Start(mockExe, 2), "Start mock_target for negative tests");

    // 1. 0-match AOB -> ErrorAobMismatch and refuse writes (valid site remains untouched)
    {
        std::vector<wrcg::PatchSpec> badSpecs = {
            CreateMockPrimaryOnlySpec(),
            CreateMockNonExistentSpec(),
        };
        wrcg::ProcessPatcher patcher(child.ExeName(), badSpecs);
        auto st = patcher.RefreshAndPoll();
        CHECK(st.state == wrcg::AttachState::ErrorAobMismatch, "0-match returns ErrorAobMismatch");
        CHECK(!st.isPatched, "Not patched on 0-match");

        std::string err;
        CHECK(!patcher.EnablePatches(err), "EnablePatches refuses on ErrorAobMismatch");
        const uint64_t t1Start = child.Shm()->timer1;
        CHECK(child.WaitForHeartbeats(5), "Wait heartbeats");
        CHECK(child.Shm()->timer1 > t1Start, "timer1 untouched when EnablePatches refused");
    }

    // 2. 2+-match AOB -> ErrorAobMismatch and refuse writes
    {
        std::vector<wrcg::PatchSpec> dupSpecs = {CreateMockDuplicateSpec()};
        wrcg::ProcessPatcher patcher(child.ExeName(), dupSpecs);
        auto st = patcher.RefreshAndPoll();
        CHECK(st.state == wrcg::AttachState::ErrorAobMismatch, "2+-match returns ErrorAobMismatch");

        std::string err;
        CHECK(!patcher.EnablePatches(err), "EnablePatches refuses on 2+-match");
    }

    // 3. Mixed-state (1 site patched, 1 site unpatched) -> ErrorAobMismatch and refuse writes
    {
        wrcg::ProcessPatcher singlePatcher(child.ExeName(), {CreateMockPrimaryOnlySpec()});
        auto st1 = singlePatcher.RefreshAndPoll();
        CHECK(st1.state == wrcg::AttachState::AttachedReady, "Single patcher attached");
        std::string err;
        CHECK(singlePatcher.EnablePatches(err), "Patch only primary site");

        wrcg::ProcessPatcher dualPatcher(child.ExeName(), CreateMockPatchSpecs());
        auto st2 = dualPatcher.RefreshAndPoll();
        CHECK(st2.state == wrcg::AttachState::ErrorAobMismatch, "Mixed state detected as ErrorAobMismatch");
        CHECK(!dualPatcher.EnablePatches(err), "EnablePatches refuses on mixed state");

        // Secondary site must still be advancing
        const uint64_t t2Start = child.Shm()->timer2;
        CHECK(child.WaitForHeartbeats(5), "Wait heartbeats during mixed state");
        CHECK(child.Shm()->timer2 > t2Start, "Secondary timer untouched during mixed state refusal");
    }

    std::cout << "[PASS] TestNegativeInvariants\n";
    return true;
}

bool TestEarlyTerminationRecovery(const fs::path& mockExe) {
    std::cout << "[TEST] TestEarlyTerminationRecovery...\n";

    // Case A: Terminate while patched, then call RefreshAndPoll()
    {
        MockChildProcess child;
        CHECK(child.Start(mockExe, 3), "Start mock_target for early term A");
        wrcg::ProcessPatcher patcher(child.ExeName(), CreateMockPatchSpecs());
        auto st = patcher.RefreshAndPoll();
        CHECK(st.state == wrcg::AttachState::AttachedReady, "Attached before termination A");

        std::string err;
        CHECK(patcher.EnablePatches(err), "EnablePatches before termination A");
        child.TerminateImmediately();

        st = patcher.RefreshAndPoll();
        CHECK(st.state == wrcg::AttachState::Detached, "RefreshAndPoll returns Detached after exit");
        CHECK(st.pid == 0 && !st.isPatched, "State reset after exit");
        CHECK(patcher.DisablePatches(err), "DisablePatches safe when already Detached");
    }

    // Case B: Terminate while patched, then call DisablePatches() directly without polling first
    {
        MockChildProcess child;
        CHECK(child.Start(mockExe, 4), "Start mock_target for early term B");
        wrcg::ProcessPatcher patcher(child.ExeName(), CreateMockPatchSpecs());
        auto st = patcher.RefreshAndPoll();
        CHECK(st.state == wrcg::AttachState::AttachedReady, "Attached before termination B");

        std::string err;
        CHECK(patcher.EnablePatches(err), "EnablePatches before termination B");
        child.TerminateImmediately();

        CHECK(patcher.DisablePatches(err), "DisablePatches succeeds safely after process exit");
        st = patcher.GetStatus();
        CHECK(st.state == wrcg::AttachState::Detached && !st.isPatched && st.pid == 0,
              "GetStatus is Detached and unpatched after DisablePatches on exited process");
    }

    std::cout << "[PASS] TestEarlyTerminationRecovery\n";
    return true;
}

bool TestLanguageSettingsPersistence() {
    std::cout << "[TEST] TestLanguageSettingsPersistence...\n";

    std::wostringstream keyStream;
    keyStream << L"Software\\WRCG_Timer_Trainer_Test_" << GetCurrentProcessId();
    const std::wstring testSubKey = keyStream.str();

    struct RegCleanup {
        std::wstring subKey;
        ~RegCleanup() { RegDeleteTreeW(HKEY_CURRENT_USER, subKey.c_str()); }
    } cleanup{testSubKey};

    RegDeleteTreeW(HKEY_CURRENT_USER, testSubKey.c_str());

    // 1. Missing key falls back cleanly to caller-specified default
    CHECK(wrcg::LoadLanguagePreference(testSubKey.c_str(), wrcg::Language::ZhCn) == wrcg::Language::ZhCn,
          "Missing key falls back to ZhCn");
    CHECK(wrcg::LoadLanguagePreference(testSubKey.c_str(), wrcg::Language::EnUs) == wrcg::Language::EnUs,
          "Missing key falls back to EnUs");

    // 2. Save EnUs and reload (even when fallback is ZhCn)
    CHECK(wrcg::SaveLanguagePreference(wrcg::Language::EnUs, testSubKey.c_str()),
          "Save EnUs succeeds");
    CHECK(wrcg::LoadLanguagePreference(testSubKey.c_str(), wrcg::Language::ZhCn) == wrcg::Language::EnUs,
          "Reload returns persisted EnUs");

    // 3. Switch back to ZhCn and reload (even when fallback is EnUs)
    CHECK(wrcg::SaveLanguagePreference(wrcg::Language::ZhCn, testSubKey.c_str()),
          "Save ZhCn succeeds");
    CHECK(wrcg::LoadLanguagePreference(testSubKey.c_str(), wrcg::Language::EnUs) == wrcg::Language::ZhCn,
          "Reload returns persisted ZhCn");

    // 4. Unknown value falls back gracefully
    HKEY hKey = nullptr;
    CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, testSubKey.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) ==
              ERROR_SUCCESS,
          "Open test key for invalid value check");
    const wchar_t badVal[] = L"fr";
    RegSetValueExW(hKey, wrcg::kLanguageValueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(badVal), sizeof(badVal));
    RegCloseKey(hKey);
    CHECK(wrcg::LoadLanguagePreference(testSubKey.c_str(), wrcg::Language::EnUs) == wrcg::Language::EnUs,
          "Unknown value falls back to EnUs");

    std::cout << "[PASS] TestLanguageSettingsPersistence\n";
    return true;
}

}  // namespace

int main() {
    const fs::path mockExe = GetExeDir() / L"mock_target.exe";
    if (!fs::is_regular_file(mockExe)) {
        std::cerr << "[FAIL] mock_target.exe not found next to test_core.exe: "
                  << mockExe.string() << "\n";
        return 1;
    }

    bool ok = true;
    ok = TestAobParseAndScanBuffer() && ok;
    ok = TestLanguageSettingsPersistence() && ok;
    ok = TestWrcgDiskTextSectionReadOnly() && ok;
    ok = TestCrossProcessLifecycleAndSync(mockExe) && ok;
    ok = TestNegativeInvariants(mockExe) && ok;
    ok = TestEarlyTerminationRecovery(mockExe) && ok;

    if (!ok || g_failures > 0) {
        std::cerr << "TEST SUITE FAILED (failures=" << g_failures << ")\n";
        return 1;
    }

    std::cout << "ALL CORE INTEGRATION TESTS PASSED.\n";
    return 0;
}
