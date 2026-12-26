#pragma once

#include <windows.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "../core/process_patcher.h"
#include "../core/settings.h"

namespace ui {

class TrainerWindow {
public:
    static constexpr wchar_t kWindowClassName[] = L"WRCG_Timer_Trainer_MainWindow_Cls";

    explicit TrainerWindow(wrcg::ProcessPatcher& patcher,
                           std::optional<wrcg::Language> initialLanguageOverride = std::nullopt);
    ~TrainerWindow();

    TrainerWindow(const TrainerWindow&) = delete;
    TrainerWindow& operator=(const TrainerWindow&) = delete;

    bool Create(HINSTANCE hInstance, int nCmdShow);
    HWND Handle() const { return hwnd_; }

private:
    struct HotkeyPreset {
        UINT vk;
        const wchar_t* label;
    };

    static constexpr std::array<HotkeyPreset, 4> kHotkeyPresets = {{
        {VK_F1, L"F1"},
        {VK_NUMPAD0, L"Num 0"},
        {VK_F2, L"F2"},
        {VK_F3, L"F3"},
    }};

    enum class HitZone {
        None,
        LangPill,
        TopmostPill,
        SoundPill,
        HotkeyPill,
        ToggleSwitch,
    };

    static LRESULT CALLBACK WindowProcSetup(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK WindowProcThunk(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void OnCreate();
    void OnDestroy();
    void OnClose();
    void OnEndSession(BOOL ending);
    void OnDpiChanged(UINT newDpi, const RECT* suggestedRect);
    void OnPaint();
    void OnMouseMove(int x, int y);
    void OnMouseLeave();
    void OnLButtonUp(int x, int y);
    void OnTimer(UINT_PTR timerId);
    void OnHotkey(WPARAM hotkeyId);

    void UpdateLayout(int clientWidth, int clientHeight);
    HitZone HitTest(int x, int y) const;
    void RecreateFonts();
    void DestroyFonts();

    void ApplyDarkTitleBar();
    void ApplyTopmost();
    void ToggleLanguage();
    void RegisterCurrentHotkey();
    void UnregisterCurrentHotkey();
    void CycleHotkeyPreset();
    void ToggleFreezeTimer();
    void PlayAudioCue(bool isActivate, bool isError) const;
    void ShutdownAndRestore();

    void DrawCard(HDC hdc, const RECT& rc, COLORREF fill, COLORREF border, int radius) const;
    void DrawPillButton(HDC hdc, const RECT& rc, const wchar_t* text, bool active, bool hovered, HFONT font) const;
    void DrawToggleSwitch(HDC hdc, const RECT& rc, bool isOn, bool enabled, bool hovered) const;

    static std::wstring Utf8ToWide(const std::string& utf8);
    int Scale(int dip) const;

    wrcg::ProcessPatcher& patcher_;
    wrcg::PatchStatus status_;

    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    wrcg::Language language_ = wrcg::Language::ZhCn;
    bool topmost_ = false;
    bool soundEnabled_ = true;
    size_t hotkeyIndex_ = 0;
    bool hotkeyFallbackActive_ = false;
    bool wasHotkeyDown_ = false;
    bool cleanedUp_ = false;

    bool trackingMouse_ = false;
    HitZone hoveredZone_ = HitZone::None;

    std::wstring feedbackText_;
    bool feedbackIsError_ = false;
    ULONGLONG feedbackExpireTick_ = 0;

    RECT langRect_{};
    RECT topmostRect_{};
    RECT soundRect_{};
    RECT statusCardRect_{};
    RECT featureCardRect_{};
    RECT hotkeyRect_{};
    RECT toggleRect_{};
    RECT footerCardRect_{};

    HFONT fontTitle_ = nullptr;
    HFONT fontSubtitle_ = nullptr;
    HFONT fontBodyBold_ = nullptr;
    HFONT fontBody_ = nullptr;
    HFONT fontSmall_ = nullptr;
    HFONT fontPill_ = nullptr;
};

}  // namespace ui
