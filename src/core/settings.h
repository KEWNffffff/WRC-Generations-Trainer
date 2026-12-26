#pragma once

#include <windows.h>

namespace wrcg {

enum class Language {
    ZhCn,
    EnUs,
};

inline constexpr wchar_t kDefaultSettingsRegPath[] = L"Software\\WRCG_Timer_Trainer";
inline constexpr wchar_t kLanguageValueName[] = L"Language";

Language DetectSystemDefaultLanguage();

Language LoadLanguagePreference(const wchar_t* regSubKey = kDefaultSettingsRegPath,
                                Language fallbackLanguage = DetectSystemDefaultLanguage());

bool SaveLanguagePreference(Language lang, const wchar_t* regSubKey = kDefaultSettingsRegPath);

}  // namespace wrcg
