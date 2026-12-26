#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace wrcg {

struct AobPattern {
    std::vector<uint8_t> bytes;
    std::vector<bool> mask;  // true = exact byte match, false = wildcard

    static bool Parse(const std::string& patternStr, AobPattern& out);
};

struct ScanResult {
    bool uniqueOk = false;
    size_t matchCount = 0;
    uintptr_t address = 0;
    std::string error;
};

ScanResult ScanBuffer(const uint8_t* buf, size_t size, uintptr_t baseAddr, const AobPattern& pat);

ScanResult ScanRemoteTextSection(HANDLE hProcess, uintptr_t moduleBase, const AobPattern& pat);

ScanResult ScanRemoteTextSectionEx(HANDLE hProcess,
                                   uintptr_t moduleBase,
                                   const AobPattern& pat,
                                   DWORD* outWin32Error);

}  // namespace wrcg
