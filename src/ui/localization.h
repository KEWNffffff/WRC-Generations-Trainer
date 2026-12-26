#pragma once

#include "../core/settings.h"

namespace ui {

struct UiStrings {
    const wchar_t* windowTitle;
    const wchar_t* headerTitle;
    const wchar_t* headerSubtitle;

    const wchar_t* pillLanguage;
    const wchar_t* pillTopmost;
    const wchar_t* pillSound;

    const wchar_t* statusWaiting;
    const wchar_t* statusAttachedPrefix;
    const wchar_t* statusAttachedFrozenSuffix;
    const wchar_t* statusAttachedReadySuffix;
    const wchar_t* statusAccessDenied;
    const wchar_t* statusAobMismatch;

    const wchar_t* featureTitle;
    const wchar_t* featureSubtitle;
    const wchar_t* toggleOn;
    const wchar_t* toggleOff;

    const wchar_t* hotkeyFallbackPrefix;
    const wchar_t* hotkeyFallbackSuffix;
    const wchar_t* hotkeyHintPrefix;
    const wchar_t* hotkeyHintSuffix;

    const wchar_t* feedbackHotkeyChangedPrefix;
    const wchar_t* feedbackLanguageChanged;
    const wchar_t* feedbackErrDetached;
    const wchar_t* feedbackErrAccessDenied;
    const wchar_t* feedbackErrAobMismatch;
    const wchar_t* feedbackRestored;
    const wchar_t* feedbackRestoreFailedPrefix;
    const wchar_t* feedbackFrozen;
    const wchar_t* feedbackEnableFailedPrefix;

    const wchar_t* footerWarning;
    const wchar_t* footerRecovery;
};

inline const UiStrings& GetStrings(wrcg::Language lang) {
    static constexpr UiStrings kZhStrings{
        L"WRC Generations 生涯计时修改器",
        L"WRC Generations 生涯计时修改器",
        L"独立单游戏版 · 适配 WRCG.exe (x64)",

        L"中/EN",
        L"置顶",
        L"音效",

        L"等待游戏 WRCG.exe 启动...",
        L"已连接 WRCG.exe (PID: ",
        L") · 计时已冻结",
        L") · 就绪",
        L"无法打开游戏进程，请尝试以管理员身份运行",
        L"特征码未唯一匹配，已禁止修改以保护游戏进程",

        L"暂停 / 冻结赛段计时",
        L"仅冻结比赛计时，不影响车辆物理、AI 与操作",
        L"开",
        L"关",

        L"热键 ",
        L" 被占用，已自动切换底层按键轮询",
        L"全局热键: ",
        L" (点击热键胶囊可切换 · 全屏游戏可用)",

        L"全局热键已切换为 ",
        L"界面语言已切换为 简体中文",
        L"游戏 WRCG.exe 尚未启动，请先运行游戏",
        L"无法打开游戏进程，请右键以管理员身份运行本程序",
        L"特征码未唯一匹配，已禁止修改以保护游戏进程",
        L"已恢复游戏原始计时代码",
        L"还原失败: ",
        L"已冻结赛段计时",
        L"启用失败: ",

        L"仅限单人生涯/离线模式使用，请勿用于联网排行榜或多人模式",
        L"关闭开关或退出本程序将自动还原游戏原始代码",
    };

    static constexpr UiStrings kEnStrings{
        L"WRC Generations Timer Trainer",
        L"WRC Generations Timer Trainer",
        L"Standalone Edition · For WRCG.exe (x64)",

        L"中/EN",
        L"On Top",
        L"Sound",

        L"Waiting for WRCG.exe to launch...",
        L"Attached to WRCG.exe (PID: ",
        L") · Timer Frozen",
        L") · Ready",
        L"Cannot open game process. Try running as Administrator.",
        L"AOB signature mismatch. Patching disabled for safety.",

        L"Pause / Freeze Stage Timer",
        L"Freezes stage timer only; physics & AI unaffected",
        L"ON",
        L"OFF",

        L"Hotkey ",
        L" in use — switched to low-level key polling",
        L"Global hotkey: ",
        L" (click pill to cycle · works in fullscreen)",

        L"Global hotkey changed to ",
        L"Language switched to English",
        L"WRCG.exe is not running. Please launch the game first.",
        L"Cannot open game process. Run this trainer as Administrator.",
        L"AOB mismatch — patching blocked to protect the game.",
        L"Original game timer code restored.",
        L"Restore failed: ",
        L"Stage timer frozen.",
        L"Enable failed: ",

        L"Offline single-player career only. Do NOT use in online modes or leaderboards.",
        L"Turning the switch off or exiting automatically restores original game code.",
    };

    return (lang == wrcg::Language::EnUs) ? kEnStrings : kZhStrings;
}

}  // namespace ui
