#include "trainer_window.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>

#include "localization.h"
#include "theme.h"

namespace ui {

namespace {

constexpr UINT_PTR kPollTimerId = 1;
constexpr UINT kPollIntervalMs = 500;

constexpr UINT_PTR kHotkeyFallbackTimerId = 2;
constexpr UINT kHotkeyFallbackIntervalMs = 50;

constexpr int kHotkeyId = 1001;
constexpr ULONGLONG kFeedbackDurationMs = 4500;

#ifndef MOD_NOREPEAT
#define MOD_NOREPEAT 0x4000
#endif

}  // namespace

TrainerWindow::TrainerWindow(wrcg::ProcessPatcher& patcher,
                             std::optional<wrcg::Language> initialLanguageOverride)
    : patcher_(patcher),
      language_(initialLanguageOverride.value_or(wrcg::LoadLanguagePreference())) {}

TrainerWindow::~TrainerWindow() {
    ShutdownAndRestore();
    DestroyFonts();
}

bool TrainerWindow::Create(HINSTANCE hInstance, int nCmdShow) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &TrainerWindow::WindowProcSetup;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kWindowClassName;

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    const DWORD exStyle = WS_EX_APPWINDOW;

    RECT wr{0, 0, theme::kBaseClientWidth, theme::kBaseClientHeight};
    AdjustWindowRectEx(&wr, style, FALSE, exStyle);

    const int initWidth = wr.right - wr.left;
    const int initHeight = wr.bottom - wr.top;

    const UiStrings& strings = GetStrings(language_);

    HWND created = CreateWindowExW(
        exStyle,
        kWindowClassName,
        strings.windowTitle,
        style,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        initWidth,
        initHeight,
        nullptr,
        nullptr,
        hInstance,
        this);

    if (!created) {
        return false;
    }

    ShowWindow(hwnd_, nCmdShow);
    UpdateWindow(hwnd_);
    return true;
}

LRESULT CALLBACK TrainerWindow::WindowProcSetup(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        auto* self = static_cast<TrainerWindow*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&TrainerWindow::WindowProcThunk));
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK TrainerWindow::WindowProcThunk(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<TrainerWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return self->HandleMessage(msg, wParam, lParam);
}

LRESULT TrainerWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE:
            OnCreate();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            OnPaint();
            return 0;
        case WM_SIZE:
            UpdateLayout(LOWORD(lParam), HIWORD(lParam));
            return 0;
        case WM_DPICHANGED:
            OnDpiChanged(HIWORD(wParam), reinterpret_cast<const RECT*>(lParam));
            return 0;
        case WM_MOUSEMOVE:
            OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_MOUSELEAVE:
            OnMouseLeave();
            return 0;
        case WM_LBUTTONUP:
            OnLButtonUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT && hoveredZone_ != HitZone::None) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        case WM_TIMER:
            OnTimer(static_cast<UINT_PTR>(wParam));
            return 0;
        case WM_HOTKEY:
            OnHotkey(wParam);
            return 0;
        case WM_CLOSE:
            OnClose();
            return 0;
        case WM_ENDSESSION:
            OnEndSession(static_cast<BOOL>(wParam));
            return 0;
        case WM_DESTROY:
            OnDestroy();
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

void TrainerWindow::OnCreate() {
    UINT windowDpi = GetDpiForWindow(hwnd_);
    dpi_ = windowDpi != 0 ? windowDpi : static_cast<UINT>(theme::kBaseDpi);

    ApplyDarkTitleBar();

    const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_STYLE));
    const DWORD exStyle = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_EXSTYLE));
    RECT wr{0, 0, Scale(theme::kBaseClientWidth), Scale(theme::kBaseClientHeight)};
    AdjustWindowRectExForDpi(&wr, style, FALSE, exStyle, dpi_);

    const int winW = wr.right - wr.left;
    const int winH = wr.bottom - wr.top;

    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    const int posX = workArea.left + ((workArea.right - workArea.left) - winW) / 2;
    const int posY = workArea.top + ((workArea.bottom - workArea.top) - winH) / 2;
    SetWindowPos(hwnd_, nullptr, posX, posY, winW, winH, SWP_NOZORDER | SWP_NOACTIVATE);

    RECT clientRc{};
    GetClientRect(hwnd_, &clientRc);
    UpdateLayout(clientRc.right - clientRc.left, clientRc.bottom - clientRc.top);

    RecreateFonts();
    RegisterCurrentHotkey();

    status_ = patcher_.RefreshAndPoll();
    SetTimer(hwnd_, kPollTimerId, kPollIntervalMs, nullptr);
}

void TrainerWindow::OnDestroy() {
    ShutdownAndRestore();
    DestroyFonts();
    PostQuitMessage(0);
}

void TrainerWindow::OnClose() {
    ShutdownAndRestore();
    DestroyWindow(hwnd_);
}

void TrainerWindow::OnEndSession(BOOL ending) {
    if (ending != FALSE) {
        ShutdownAndRestore();
    }
}

void TrainerWindow::OnDpiChanged(UINT newDpi, const RECT* suggestedRect) {
    if (newDpi != 0) {
        dpi_ = newDpi;
    }
    if (suggestedRect != nullptr) {
        SetWindowPos(
            hwnd_,
            nullptr,
            suggestedRect->left,
            suggestedRect->top,
            suggestedRect->right - suggestedRect->left,
            suggestedRect->bottom - suggestedRect->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
    }
    RecreateFonts();
    RECT clientRc{};
    GetClientRect(hwnd_, &clientRc);
    UpdateLayout(clientRc.right - clientRc.left, clientRc.bottom - clientRc.top);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void TrainerWindow::OnMouseMove(int x, int y) {
    if (!trackingMouse_) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd_;
        TrackMouseEvent(&tme);
        trackingMouse_ = true;
    }

    const HitZone zone = HitTest(x, y);
    if (zone != hoveredZone_) {
        hoveredZone_ = zone;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void TrainerWindow::OnMouseLeave() {
    trackingMouse_ = false;
    if (hoveredZone_ != HitZone::None) {
        hoveredZone_ = HitZone::None;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void TrainerWindow::OnLButtonUp(int x, int y) {
    switch (HitTest(x, y)) {
        case HitZone::LangPill:
            ToggleLanguage();
            break;
        case HitZone::TopmostPill:
            topmost_ = !topmost_;
            ApplyTopmost();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case HitZone::SoundPill:
            soundEnabled_ = !soundEnabled_;
            if (soundEnabled_) {
                PlayAudioCue(true, false);
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case HitZone::HotkeyPill:
            CycleHotkeyPreset();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        case HitZone::ToggleSwitch:
            ToggleFreezeTimer();
            break;
        case HitZone::None:
        default:
            break;
    }
}

void TrainerWindow::OnTimer(UINT_PTR timerId) {
    if (timerId == kPollTimerId) {
        const wrcg::PatchStatus prev = status_;
        status_ = patcher_.RefreshAndPoll();

        bool needsRepaint = (prev.state != status_.state) ||
                            (prev.pid != status_.pid) ||
                            (prev.isPatched != status_.isPatched) ||
                            (prev.detail != status_.detail);

        if (!feedbackText_.empty() && GetTickCount64() >= feedbackExpireTick_) {
            feedbackText_.clear();
            feedbackIsError_ = false;
            needsRepaint = true;
        }

        if (needsRepaint) {
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;
    }

    if (timerId == kHotkeyFallbackTimerId && hotkeyFallbackActive_) {
        const UINT vk = kHotkeyPresets[hotkeyIndex_].vk;
        const bool isDown = (GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) != 0;
        if (isDown && !wasHotkeyDown_) {
            wasHotkeyDown_ = true;
            ToggleFreezeTimer();
        } else if (!isDown) {
            wasHotkeyDown_ = false;
        }
    }
}

void TrainerWindow::OnHotkey(WPARAM hotkeyId) {
    if (static_cast<int>(hotkeyId) == kHotkeyId) {
        ToggleFreezeTimer();
    }
}

void TrainerWindow::UpdateLayout(int clientWidth, int clientHeight) {
    const int marginX = Scale(16);
    const int contentW = (std::max)(Scale(200), clientWidth - marginX * 2);

    // Top-right pills (中/EN / 置顶 / 音效)
    const int pillH = Scale(26);
    const int pillY = Scale(16);
    const int soundW = Scale(54);
    const int topmostW = Scale(56);
    const int langW = Scale(54);
    const int pillGap = Scale(6);

    soundRect_ = {clientWidth - marginX - soundW, pillY, clientWidth - marginX, pillY + pillH};
    topmostRect_ = {soundRect_.left - pillGap - topmostW, pillY, soundRect_.left - pillGap, pillY + pillH};
    langRect_ = {topmostRect_.left - pillGap - langW, pillY, topmostRect_.left - pillGap, pillY + pillH};

    // Connection status card
    statusCardRect_ = {marginX, Scale(72), marginX + contentW, Scale(116)};

    // Core feature card
    featureCardRect_ = {marginX, Scale(128), marginX + contentW, Scale(226)};

    // Inside feature card: hotkey pill & ON/OFF switch
    const int ctrlY = featureCardRect_.top + Scale(16);
    const int ctrlH = Scale(28);
    const int switchW = Scale(60);
    const int hotkeyW = Scale(64);
    const int ctrlGap = Scale(8);
    const int cardPadX = Scale(14);

    toggleRect_ = {
        featureCardRect_.right - cardPadX - switchW,
        ctrlY,
        featureCardRect_.right - cardPadX,
        ctrlY + ctrlH};
    hotkeyRect_ = {
        toggleRect_.left - ctrlGap - hotkeyW,
        ctrlY,
        toggleRect_.left - ctrlGap,
        ctrlY + ctrlH};

    // Footer offline warning card
    const int footerBottom = (std::max)(Scale(306), clientHeight - Scale(14));
    footerCardRect_ = {marginX, Scale(238), marginX + contentW, footerBottom};
}

TrainerWindow::HitZone TrainerWindow::HitTest(int x, int y) const {
    const POINT pt{x, y};
    if (PtInRect(&langRect_, pt)) return HitZone::LangPill;
    if (PtInRect(&topmostRect_, pt)) return HitZone::TopmostPill;
    if (PtInRect(&soundRect_, pt)) return HitZone::SoundPill;
    if (PtInRect(&hotkeyRect_, pt)) return HitZone::HotkeyPill;
    if (PtInRect(&toggleRect_, pt)) return HitZone::ToggleSwitch;
    return HitZone::None;
}

void TrainerWindow::RecreateFonts() {
    DestroyFonts();

    auto makeFont = [this](int dipHeight, int weight) -> HFONT {
        HFONT f = CreateFontW(
            -Scale(dipHeight),
            0,
            0,
            0,
            weight,
            FALSE,
            FALSE,
            FALSE,
            DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE,
            theme::kFontPrimary);
        if (!f) {
            f = CreateFontW(
                -Scale(dipHeight),
                0,
                0,
                0,
                weight,
                FALSE,
                FALSE,
                FALSE,
                DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS,
                CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE,
                theme::kFontFallback);
        }
        return f;
    };

    fontTitle_ = makeFont(16, FW_BOLD);
    fontSubtitle_ = makeFont(11, FW_NORMAL);
    fontBodyBold_ = makeFont(14, FW_SEMIBOLD);
    fontBody_ = makeFont(12, FW_NORMAL);
    fontSmall_ = makeFont(11, FW_NORMAL);
    fontPill_ = makeFont(11, FW_SEMIBOLD);
}

void TrainerWindow::DestroyFonts() {
    auto safeDelete = [](HFONT& f) {
        if (f != nullptr) {
            DeleteObject(f);
            f = nullptr;
        }
    };
    safeDelete(fontTitle_);
    safeDelete(fontSubtitle_);
    safeDelete(fontBodyBold_);
    safeDelete(fontBody_);
    safeDelete(fontSmall_);
    safeDelete(fontPill_);
}

void TrainerWindow::ApplyDarkTitleBar() {
    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(hwnd_, theme::kDwmwaUseImmersiveDarkMode, &darkMode, sizeof(darkMode));
}

void TrainerWindow::ApplyTopmost() {
    SetWindowPos(
        hwnd_,
        topmost_ ? HWND_TOPMOST : HWND_NOTOPMOST,
        0,
        0,
        0,
        0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void TrainerWindow::ToggleLanguage() {
    language_ = (language_ == wrcg::Language::ZhCn) ? wrcg::Language::EnUs : wrcg::Language::ZhCn;
    wrcg::SaveLanguagePreference(language_);

    const UiStrings& strings = GetStrings(language_);
    if (hwnd_ != nullptr) {
        SetWindowTextW(hwnd_, strings.windowTitle);
    }

    feedbackText_ = strings.feedbackLanguageChanged;
    feedbackIsError_ = false;
    feedbackExpireTick_ = GetTickCount64() + 2500;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void TrainerWindow::RegisterCurrentHotkey() {
    UnregisterCurrentHotkey();

    const UINT vk = kHotkeyPresets[hotkeyIndex_].vk;
    if (RegisterHotKey(hwnd_, kHotkeyId, MOD_NOREPEAT, vk) != FALSE) {
        hotkeyFallbackActive_ = false;
        wasHotkeyDown_ = false;
    } else {
        hotkeyFallbackActive_ = true;
        wasHotkeyDown_ = (GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) != 0;
        SetTimer(hwnd_, kHotkeyFallbackTimerId, kHotkeyFallbackIntervalMs, nullptr);
    }
}

void TrainerWindow::UnregisterCurrentHotkey() {
    if (hwnd_ != nullptr) {
        UnregisterHotKey(hwnd_, kHotkeyId);
        KillTimer(hwnd_, kHotkeyFallbackTimerId);
    }
    hotkeyFallbackActive_ = false;
    wasHotkeyDown_ = false;
}

void TrainerWindow::CycleHotkeyPreset() {
    hotkeyIndex_ = (hotkeyIndex_ + 1) % kHotkeyPresets.size();
    RegisterCurrentHotkey();

    const UiStrings& strings = GetStrings(language_);
    feedbackText_ = std::wstring(strings.feedbackHotkeyChangedPrefix) + kHotkeyPresets[hotkeyIndex_].label;
    feedbackIsError_ = false;
    feedbackExpireTick_ = GetTickCount64() + 2500;
}

void TrainerWindow::ToggleFreezeTimer() {
    status_ = patcher_.RefreshAndPoll();
    const UiStrings& strings = GetStrings(language_);

    if (status_.state != wrcg::AttachState::AttachedReady) {
        switch (status_.state) {
            case wrcg::AttachState::Detached:
                feedbackText_ = strings.feedbackErrDetached;
                break;
            case wrcg::AttachState::ErrorAccessDenied:
                feedbackText_ = strings.feedbackErrAccessDenied;
                break;
            case wrcg::AttachState::ErrorAobMismatch:
                feedbackText_ = strings.feedbackErrAobMismatch;
                break;
            case wrcg::AttachState::AttachedReady:
                break;
        }
        feedbackIsError_ = true;
        feedbackExpireTick_ = GetTickCount64() + kFeedbackDurationMs;
        PlayAudioCue(false, true);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    std::string err;
    if (status_.isPatched) {
        if (patcher_.DisablePatches(err)) {
            status_ = patcher_.GetStatus();
            feedbackText_ = strings.feedbackRestored;
            feedbackIsError_ = false;
            feedbackExpireTick_ = GetTickCount64() + 2500;
            PlayAudioCue(false, false);
        } else {
            status_ = patcher_.GetStatus();
            feedbackText_ = std::wstring(strings.feedbackRestoreFailedPrefix) + Utf8ToWide(err);
            feedbackIsError_ = true;
            feedbackExpireTick_ = GetTickCount64() + kFeedbackDurationMs;
            PlayAudioCue(false, true);
        }
    } else {
        if (patcher_.EnablePatches(err)) {
            status_ = patcher_.GetStatus();
            feedbackText_ = strings.feedbackFrozen;
            feedbackIsError_ = false;
            feedbackExpireTick_ = GetTickCount64() + 2500;
            PlayAudioCue(true, false);
        } else {
            status_ = patcher_.GetStatus();
            feedbackText_ = std::wstring(strings.feedbackEnableFailedPrefix) + Utf8ToWide(err);
            feedbackIsError_ = true;
            feedbackExpireTick_ = GetTickCount64() + kFeedbackDurationMs;
            PlayAudioCue(false, true);
        }
    }

    InvalidateRect(hwnd_, nullptr, FALSE);
}

void TrainerWindow::PlayAudioCue(bool isActivate, bool isError) const {
    if (!soundEnabled_) {
        return;
    }
    if (isError) {
        MessageBeep(MB_ICONHAND);
    } else if (isActivate) {
        MessageBeep(MB_OK);
    } else {
        MessageBeep(MB_ICONASTERISK);
    }
}

void TrainerWindow::ShutdownAndRestore() {
    if (cleanedUp_) {
        return;
    }
    cleanedUp_ = true;

    if (hwnd_ != nullptr) {
        KillTimer(hwnd_, kPollTimerId);
    }
    UnregisterCurrentHotkey();

    std::string ignoredError;
    patcher_.DisablePatches(ignoredError);
}

void TrainerWindow::OnPaint() {
    PAINTSTRUCT ps{};
    HDC paintDc = BeginPaint(hwnd_, &ps);

    RECT clientRc{};
    GetClientRect(hwnd_, &clientRc);
    const int width = clientRc.right - clientRc.left;
    const int height = clientRc.bottom - clientRc.top;

    if (width <= 0 || height <= 0) {
        EndPaint(hwnd_, &ps);
        return;
    }

    HDC memDc = CreateCompatibleDC(paintDc);
    HBITMAP memBmp = CreateCompatibleBitmap(paintDc, width, height);
    HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

    SetBkMode(memDc, TRANSPARENT);

    // Background
    HBRUSH bgBrush = CreateSolidBrush(theme::kBgPrimary);
    FillRect(memDc, &clientRc, bgBrush);
    DeleteObject(bgBrush);

    const UiStrings& strings = GetStrings(language_);

    // 1. Header
    const int marginX = Scale(16);
    RECT titleRc{marginX, Scale(13), langRect_.left - Scale(8), Scale(37)};
    SelectObject(memDc, fontTitle_);
    SetTextColor(memDc, theme::kTextPrimary);
    DrawTextW(memDc, strings.headerTitle, -1, &titleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    RECT subRc{marginX, Scale(40), clientRc.right - marginX, Scale(60)};
    SelectObject(memDc, fontSubtitle_);
    SetTextColor(memDc, theme::kTextSecondary);
    DrawTextW(memDc, strings.headerSubtitle, -1, &subRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    DrawPillButton(memDc, langRect_, strings.pillLanguage, false, hoveredZone_ == HitZone::LangPill, fontPill_);
    DrawPillButton(memDc, topmostRect_, strings.pillTopmost, topmost_, hoveredZone_ == HitZone::TopmostPill, fontPill_);
    DrawPillButton(memDc, soundRect_, strings.pillSound, soundEnabled_, hoveredZone_ == HitZone::SoundPill, fontPill_);

    // 2. Connection Status Banner
    COLORREF statusCardFill = theme::kCardSurface;
    COLORREF statusCardBorder = theme::kBorder;
    COLORREF dotColor = theme::kWarningAmber;
    COLORREF statusTextColor = theme::kTextPrimary;
    std::wstring statusText;

    switch (status_.state) {
        case wrcg::AttachState::Detached:
            dotColor = theme::kWarningAmber;
            statusText = strings.statusWaiting;
            break;
        case wrcg::AttachState::AttachedReady:
            dotColor = theme::kActiveGreen;
            if (status_.isPatched) {
                statusText = std::wstring(strings.statusAttachedPrefix) + std::to_wstring(status_.pid) +
                             strings.statusAttachedFrozenSuffix;
                statusTextColor = theme::kActiveGreen;
            } else {
                statusText = std::wstring(strings.statusAttachedPrefix) + std::to_wstring(status_.pid) +
                             strings.statusAttachedReadySuffix;
            }
            break;
        case wrcg::AttachState::ErrorAccessDenied:
            dotColor = theme::kErrorRed;
            statusCardFill = theme::kErrorBg;
            statusCardBorder = theme::kErrorBorder;
            statusTextColor = theme::kErrorRed;
            statusText = strings.statusAccessDenied;
            break;
        case wrcg::AttachState::ErrorAobMismatch:
            dotColor = theme::kErrorRed;
            statusCardFill = theme::kErrorBg;
            statusCardBorder = theme::kErrorBorder;
            statusTextColor = theme::kErrorRed;
            statusText = strings.statusAobMismatch;
            break;
    }

    DrawCard(memDc, statusCardRect_, statusCardFill, statusCardBorder, Scale(8));

    const int dotSize = Scale(9);
    const int dotX = statusCardRect_.left + Scale(14);
    const int dotY = statusCardRect_.top + (statusCardRect_.bottom - statusCardRect_.top - dotSize) / 2;
    HPEN dotPen = CreatePen(PS_SOLID, 1, dotColor);
    HBRUSH dotBrush = CreateSolidBrush(dotColor);
    HGDIOBJ oldPen = SelectObject(memDc, dotPen);
    HGDIOBJ oldBrush = SelectObject(memDc, dotBrush);
    Ellipse(memDc, dotX, dotY, dotX + dotSize, dotY + dotSize);
    SelectObject(memDc, oldPen);
    SelectObject(memDc, oldBrush);
    DeleteObject(dotPen);
    DeleteObject(dotBrush);

    RECT statusTxtRc{
        dotX + dotSize + Scale(9),
        statusCardRect_.top,
        statusCardRect_.right - Scale(12),
        statusCardRect_.bottom};
    SelectObject(memDc, fontBody_);
    SetTextColor(memDc, statusTextColor);
    DrawTextW(memDc, statusText.c_str(), -1, &statusTxtRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    // 3. Core Feature Card
    const bool isReady = (status_.state == wrcg::AttachState::AttachedReady);
    const bool isActive = isReady && status_.isPatched;
    const COLORREF featureBorder = isActive ? theme::kBorderActive : theme::kBorder;
    DrawCard(memDc, featureCardRect_, theme::kCardSurface, featureBorder, Scale(10));

    RECT featTitleRc{
        featureCardRect_.left + Scale(14),
        featureCardRect_.top + Scale(14),
        hotkeyRect_.left - Scale(10),
        featureCardRect_.top + Scale(36)};
    SelectObject(memDc, fontBodyBold_);
    SetTextColor(memDc, isActive ? theme::kActiveGreen : theme::kTextPrimary);
    DrawTextW(memDc, strings.featureTitle, -1, &featTitleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    RECT featSubRc{
        featureCardRect_.left + Scale(14),
        featureCardRect_.top + Scale(38),
        hotkeyRect_.left - Scale(10),
        featureCardRect_.top + Scale(58)};
    SelectObject(memDc, fontSmall_);
    SetTextColor(memDc, theme::kTextSecondary);
    DrawTextW(memDc, strings.featureSubtitle, -1, &featSubRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    DrawPillButton(
        memDc,
        hotkeyRect_,
        kHotkeyPresets[hotkeyIndex_].label,
        false,
        hoveredZone_ == HitZone::HotkeyPill,
        fontPill_);
    DrawToggleSwitch(
        memDc,
        toggleRect_,
        isActive,
        isReady,
        hoveredZone_ == HitZone::ToggleSwitch);

    // Separator inside feature card
    const int sepY = featureCardRect_.top + Scale(66);
    HPEN sepPen = CreatePen(PS_SOLID, 1, theme::kBorder);
    HGDIOBJ prevSepPen = SelectObject(memDc, sepPen);
    MoveToEx(memDc, featureCardRect_.left + Scale(14), sepY, nullptr);
    LineTo(memDc, featureCardRect_.right - Scale(14), sepY);
    SelectObject(memDc, prevSepPen);
    DeleteObject(sepPen);

    RECT featBottomRc{
        featureCardRect_.left + Scale(14),
        sepY + Scale(4),
        featureCardRect_.right - Scale(14),
        featureCardRect_.bottom - Scale(6)};
    SelectObject(memDc, fontSmall_);

    if (!feedbackText_.empty()) {
        SetTextColor(memDc, feedbackIsError_ ? theme::kErrorRed : theme::kAccentBlue);
        DrawTextW(memDc, feedbackText_.c_str(), -1, &featBottomRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    } else if (hotkeyFallbackActive_) {
        SetTextColor(memDc, theme::kWarningAmber);
        const std::wstring msg = std::wstring(strings.hotkeyFallbackPrefix) + kHotkeyPresets[hotkeyIndex_].label +
                                 strings.hotkeyFallbackSuffix;
        DrawTextW(memDc, msg.c_str(), -1, &featBottomRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    } else {
        SetTextColor(memDc, theme::kTextSecondary);
        const std::wstring msg = std::wstring(strings.hotkeyHintPrefix) + kHotkeyPresets[hotkeyIndex_].label +
                                 strings.hotkeyHintSuffix;
        DrawTextW(memDc, msg.c_str(), -1, &featBottomRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

    // 4. Footer Disclaimer & Recovery Note
    DrawCard(memDc, footerCardRect_, theme::kWarningBg, theme::kWarningBorder, Scale(8));

    RECT warnLineRc{
        footerCardRect_.left + Scale(12),
        footerCardRect_.top + Scale(10),
        footerCardRect_.right - Scale(12),
        footerCardRect_.top + Scale(32)};
    SelectObject(memDc, fontSmall_);
    SetTextColor(memDc, theme::kWarningAmber);
    DrawTextW(
        memDc,
        strings.footerWarning,
        -1,
        &warnLineRc,
        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    RECT recLineRc{
        footerCardRect_.left + Scale(12),
        footerCardRect_.top + Scale(34),
        footerCardRect_.right - Scale(12),
        footerCardRect_.bottom - Scale(10)};
    SelectObject(memDc, fontSmall_);
    SetTextColor(memDc, theme::kTextSecondary);
    DrawTextW(
        memDc,
        strings.footerRecovery,
        -1,
        &recLineRc,
        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    BitBlt(paintDc, 0, 0, width, height, memDc, 0, 0, SRCCOPY);

    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);

    EndPaint(hwnd_, &ps);
}

void TrainerWindow::DrawCard(HDC hdc, const RECT& rc, COLORREF fill, COLORREF border, int radius) const {
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HBRUSH brush = CreateSolidBrush(fill);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    HGDIOBJ oldBrush = SelectObject(hdc, brush);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
}

void TrainerWindow::DrawPillButton(HDC hdc, const RECT& rc, const wchar_t* text, bool active, bool hovered, HFONT font) const {
    COLORREF fill = active ? theme::kAccentBlueSoft : (hovered ? theme::kPillHoverBg : theme::kPillBg);
    COLORREF border = active ? theme::kAccentBlue : (hovered ? theme::kTextSecondary : theme::kBorder);
    COLORREF textColor = active ? theme::kTextPrimary : (hovered ? theme::kTextPrimary : theme::kTextSecondary);

    const int radius = (rc.bottom - rc.top);
    DrawCard(hdc, rc, fill, border, radius);

    RECT textRc = rc;
    SelectObject(hdc, font);
    SetTextColor(hdc, textColor);
    DrawTextW(hdc, text, -1, &textRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

void TrainerWindow::DrawToggleSwitch(HDC hdc, const RECT& rc, bool isOn, bool enabled, bool hovered) const {
    const int height = rc.bottom - rc.top;
    COLORREF trackColor = theme::kSwitchDisabledTrack;
    COLORREF borderColor = theme::kBorder;

    if (enabled) {
        if (isOn) {
            trackColor = theme::kActiveGreen;
            borderColor = theme::kActiveGreen;
        } else {
            trackColor = hovered ? theme::kPillHoverBg : theme::kSwitchOffTrack;
            borderColor = hovered ? theme::kTextSecondary : theme::kBorder;
        }
    }

    DrawCard(hdc, rc, trackColor, borderColor, height);

    const int pad = Scale(3);
    const int knobSize = height - pad * 2;
    const int knobX = isOn ? (rc.right - pad - knobSize) : (rc.left + pad);
    const int knobY = rc.top + pad;

    const COLORREF knobColor = enabled ? theme::kSwitchKnob : theme::kTextMuted;
    HPEN knobPen = CreatePen(PS_SOLID, 1, knobColor);
    HBRUSH knobBrush = CreateSolidBrush(knobColor);
    HGDIOBJ oldPen = SelectObject(hdc, knobPen);
    HGDIOBJ oldBrush = SelectObject(hdc, knobBrush);
    Ellipse(hdc, knobX, knobY, knobX + knobSize, knobY + knobSize);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
    DeleteObject(knobPen);
    DeleteObject(knobBrush);

    const UiStrings& strings = GetStrings(language_);
    RECT labelRc = isOn
                       ? RECT{rc.left + Scale(5), rc.top, knobX - Scale(2), rc.bottom}
                       : RECT{knobX + knobSize + Scale(2), rc.top, rc.right - Scale(5), rc.bottom};
    SelectObject(hdc, fontPill_);
    SetTextColor(hdc, enabled ? theme::kTextPrimary : theme::kTextMuted);
    DrawTextW(hdc, isOn ? strings.toggleOn : strings.toggleOff, -1, &labelRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

std::wstring TrainerWindow::Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    return wide;
}

int TrainerWindow::Scale(int dip) const {
    return theme::ScaleDip(dip, dpi_);
}

}  // namespace ui
