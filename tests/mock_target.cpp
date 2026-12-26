#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace {

struct MockTargetSharedState {
    uint64_t magic;
    volatile uint64_t heartbeat;
    volatile uint64_t timer1;
    volatile uint64_t timer2;
};

constexpr uint64_t kMockMagic = 0x575243474D4F434BULL;

volatile uint32_t g_primaryTimer = 0;
volatile uint32_t g_secondaryTimer = 0;
volatile uint32_t g_dupGuardA = 0;
volatile uint32_t g_dupGuardB = 0;

__attribute__((noinline)) void AdvanceTimerPrimary(volatile uint32_t* counterPtr) {
    register volatile uint32_t* rcxPtr __asm__("rcx") = counterPtr;
    __asm__ volatile(
        "movl $0x13572468, %%r10d\n\t"
        "xorl $0x24681357, %%r10d\n\t"
        "addl $1, (%%rcx)\n\t"
        "movl $0x76543210, %%r11d\n\t"
        "xorl $0x01234567, %%r11d\n\t"
        :
        : "r"(rcxPtr)
        : "r10", "r11", "cc", "memory");
}

__attribute__((noinline)) void AdvanceTimerSecondary(volatile uint32_t* counterPtr) {
    register volatile uint32_t* rcxPtr __asm__("rcx") = counterPtr;
    __asm__ volatile(
        "movl $0x2468ACE0, %%r10d\n\t"
        "xorl $0x13579BDF, %%r10d\n\t"
        "addl $2, (%%rcx)\n\t"
        "movl $0x87654321, %%r11d\n\t"
        "xorl $0xFEDCBA98, %%r11d\n\t"
        :
        : "r"(rcxPtr)
        : "r10", "r11", "cc", "memory");
}

__attribute__((noinline)) uint32_t DuplicateMarkerRoutineA() {
    __asm__ volatile(
        "movl $0x5A3C9E17, %%r10d\n\t"
        "xorl $0x179E3C5A, %%r10d\n\t"
        "nop\n\t"
        "nop\n\t"
        "nop\n\t"
        "movl $0x6B4D8F28, %%r11d\n\t"
        "xorl $0x288F4D6B, %%r11d\n\t"
        :
        :
        : "r10", "r11", "cc");
    g_dupGuardA += 1;
    return g_dupGuardA;
}

__attribute__((noinline)) uint32_t DuplicateMarkerRoutineB() {
    __asm__ volatile(
        "movl $0x5A3C9E17, %%r10d\n\t"
        "xorl $0x179E3C5A, %%r10d\n\t"
        "nop\n\t"
        "nop\n\t"
        "nop\n\t"
        "movl $0x6B4D8F28, %%r11d\n\t"
        "xorl $0x288F4D6B, %%r11d\n\t"
        :
        :
        : "r10", "r11", "cc");
    g_dupGuardB += 5;
    return g_dupGuardB + 17;
}

}  // namespace

int main(int argc, char** argv) {
    bool verbose = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--verbose") == 0) {
            verbose = true;
        }
    }

    const DWORD pid = GetCurrentProcessId();
    wchar_t shmName[128] = {};
    wchar_t exitEventName[128] = {};
    std::swprintf(shmName, 128, L"Local\\WRCG_MockTarget_Shm_%lu", pid);
    std::swprintf(exitEventName, 128, L"Local\\WRCG_MockTarget_Exit_%lu", pid);

    HANDLE hMap = CreateFileMappingW(INVALID_HANDLE_VALUE,
                                     nullptr,
                                     PAGE_READWRITE,
                                     0,
                                     sizeof(MockTargetSharedState),
                                     shmName);
    if (!hMap) {
        std::fprintf(stderr, "CreateFileMappingW failed: %lu\n", GetLastError());
        return 1;
    }

    auto* shm = static_cast<MockTargetSharedState*>(
        MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(MockTargetSharedState)));
    if (!shm) {
        CloseHandle(hMap);
        std::fprintf(stderr, "MapViewOfFile failed: %lu\n", GetLastError());
        return 1;
    }

    shm->magic = kMockMagic;
    shm->heartbeat = 0;
    shm->timer1 = 0;
    shm->timer2 = 0;

    HANDLE hExitEvent = CreateEventW(nullptr, TRUE, FALSE, exitEventName);
    if (!hExitEvent) {
        UnmapViewOfFile(shm);
        CloseHandle(hMap);
        std::fprintf(stderr, "CreateEventW failed: %lu\n", GetLastError());
        return 1;
    }

    // Touch duplicate routines once so linker cannot GC them.
    volatile uint32_t keepAlive = DuplicateMarkerRoutineA() ^ DuplicateMarkerRoutineB();
    (void)keepAlive;

    // Perform initial tick before signaling READY.
    AdvanceTimerPrimary(&g_primaryTimer);
    AdvanceTimerSecondary(&g_secondaryTimer);
    shm->timer1 = g_primaryTimer;
    shm->timer2 = g_secondaryTimer;
    shm->heartbeat = 1;

    std::printf("READY %lu\n", pid);
    std::fflush(stdout);

    while (WaitForSingleObject(hExitEvent, 10) == WAIT_TIMEOUT) {
        AdvanceTimerPrimary(&g_primaryTimer);
        AdvanceTimerSecondary(&g_secondaryTimer);
        shm->timer1 = g_primaryTimer;
        shm->timer2 = g_secondaryTimer;
        shm->heartbeat = shm->heartbeat + 1;

        if (verbose && (shm->heartbeat % 50) == 0) {
            std::printf("TICK hb=%llu t1=%llu t2=%llu\n",
                        static_cast<unsigned long long>(shm->heartbeat),
                        static_cast<unsigned long long>(shm->timer1),
                        static_cast<unsigned long long>(shm->timer2));
            std::fflush(stdout);
        }
    }

    CloseHandle(hExitEvent);
    UnmapViewOfFile(shm);
    CloseHandle(hMap);
    return 0;
}
