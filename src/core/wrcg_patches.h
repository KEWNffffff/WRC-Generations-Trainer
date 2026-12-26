#pragma once

#include "process_patcher.h"

#include <vector>

namespace wrcg {

inline std::vector<PatchSpec> CreateWrcgTimerPatchSpecs() {
    return {
        PatchSpec{
            "timer_update_addss",
            "F3 0F 10 44 24 60 48 8D 15 ?? ?? ?? ?? ?? ?? ?? ?? 48 8D 4C 24 68 F3 0F 11 44 24 60 E8 ?? ?? ?? ??",
            13,
            {0xF3, 0x0F, 0x58, 0xC6},
            {0x90, 0x90, 0x90, 0x90},
        },
        PatchSpec{
            "timer_qpc_jitter_jbe",
            "48 8D 8B E0 02 00 00 E8 ?? ?? ?? ?? 0F 57 C9 0F 2F C1 ?? ?? ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? F3 0F 10 41 48",
            18,
            {0x0F, 0x86, 0xDC, 0x00, 0x00, 0x00},
            {0xE9, 0xDD, 0x00, 0x00, 0x00, 0x90},
        },
        PatchSpec{
            "chrono_state_movss",
            "80 BB 9C 00 00 00 00 74 5D 80 BB 9D 00 00 00 00 75 54 49 8B CE E8 ?? ?? ?? ?? 48 8B 05 ?? ?? ?? ?? F3 0F 58 80 D8 9B 00 00 ?? ?? ?? ?? ?? ?? ?? ??",
            41,
            {0xF3, 0x0F, 0x11, 0x80, 0xD8, 0x9B, 0x00, 0x00},
            {0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90},
        },
    };
}

}  // namespace wrcg
