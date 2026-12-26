#pragma once

#include <windows.h>
#include <cstdint>

namespace ui::theme {

inline constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;

inline constexpr int kBaseDpi = 96;
inline constexpr int kBaseClientWidth = 480;
inline constexpr int kBaseClientHeight = 320;

// Dark palette (SPEC §3.2)
inline constexpr COLORREF kBgPrimary = RGB(0x16, 0x19, 0x1E);       // #16191E
inline constexpr COLORREF kCardSurface = RGB(0x1F, 0x24, 0x2D);     // #1F242D
inline constexpr COLORREF kCardSurfaceHover = RGB(0x25, 0x2B, 0x36);
inline constexpr COLORREF kBorder = RGB(0x2D, 0x34, 0x42);          // #2D3442
inline constexpr COLORREF kBorderActive = RGB(0x22, 0xC5, 0x5E);    // #22C55E
inline constexpr COLORREF kTextPrimary = RGB(0xE6, 0xEA, 0xF0);     // #E6EAF0
inline constexpr COLORREF kTextSecondary = RGB(0x8D, 0x97, 0xA8);   // #8D97A8
inline constexpr COLORREF kTextMuted = RGB(0x64, 0x6E, 0x80);

inline constexpr COLORREF kActiveGreen = RGB(0x22, 0xC5, 0x5E);     // #22C55E
inline constexpr COLORREF kActiveGreenSoft = RGB(0x16, 0x33, 0x24);
inline constexpr COLORREF kAccentBlue = RGB(0x3B, 0x82, 0xF6);      // #3B82F6
inline constexpr COLORREF kAccentBlueSoft = RGB(0x1B, 0x2C, 0x47);
inline constexpr COLORREF kWarningAmber = RGB(0xF5, 0x9E, 0x0B);    // #F59E0B
inline constexpr COLORREF kWarningBg = RGB(0x26, 0x20, 0x16);
inline constexpr COLORREF kWarningBorder = RGB(0x5B, 0x42, 0x18);
inline constexpr COLORREF kErrorRed = RGB(0xEF, 0x44, 0x44);        // #EF4444
inline constexpr COLORREF kErrorBg = RGB(0x2B, 0x1A, 0x1D);
inline constexpr COLORREF kErrorBorder = RGB(0x63, 0x29, 0x2F);

inline constexpr COLORREF kPillBg = RGB(0x27, 0x2E, 0x3A);
inline constexpr COLORREF kPillHoverBg = RGB(0x31, 0x3A, 0x49);
inline constexpr COLORREF kSwitchOffTrack = RGB(0x32, 0x3A, 0x47);
inline constexpr COLORREF kSwitchDisabledTrack = RGB(0x24, 0x29, 0x33);
inline constexpr COLORREF kSwitchKnob = RGB(0xF8, 0xFA, 0xFC);

inline constexpr wchar_t kFontPrimary[] = L"Microsoft YaHei UI";
inline constexpr wchar_t kFontFallback[] = L"Segoe UI";

inline int ScaleDip(int dip, UINT dpi) {
    return MulDiv(dip, static_cast<int>(dpi), kBaseDpi);
}

}  // namespace ui::theme
