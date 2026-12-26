#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "settings.h"

#include <cwchar>

namespace wrcg {

Language DetectSystemDefaultLanguage() {
    const LANGID langId = GetUserDefaultUILanguage();
    if (PRIMARYLANGID(langId) == LANG_CHINESE) {
        return Language::ZhCn;
    }
    return Language::EnUs;
}

Language LoadLanguagePreference(const wchar_t* regSubKey, Language fallbackLanguage) {
    if (regSubKey == nullptr || regSubKey[0] == L'\0') {
        return fallbackLanguage;
    }

    wchar_t buf[32] = {};
    DWORD byteSize = sizeof(buf);
    const LSTATUS st = RegGetValueW(
        HKEY_CURRENT_USER,
        regSubKey,
        kLanguageValueName,
        RRF_RT_REG_SZ,
        nullptr,
        buf,
        &byteSize);

    if (st != ERROR_SUCCESS) {
        return fallbackLanguage;
    }

    if (_wcsicmp(buf, L"en") == 0 || _wcsicmp(buf, L"en-US") == 0) {
        return Language::EnUs;
    }
    if (_wcsicmp(buf, L"zh") == 0 || _wcsicmp(buf, L"zh-CN") == 0) {
        return Language::ZhCn;
    }

    return fallbackLanguage;
}

bool SaveLanguagePreference(Language lang, const wchar_t* regSubKey) {
    if (regSubKey == nullptr || regSubKey[0] == L'\0') {
        return false;
    }

    HKEY hKey = nullptr;
    const LSTATUS createSt = RegCreateKeyExW(
        HKEY_CURRENT_USER,
        regSubKey,
        0,
        nullptr,
        REG_OPTION_NON_VOLATILE,
        KEY_SET_VALUE,
        nullptr,
        &hKey,
        nullptr);

    if (createSt != ERROR_SUCCESS || hKey == nullptr) {
        return false;
    }

    const wchar_t* value = (lang == Language::EnUs) ? L"en" : L"zh";
    const DWORD byteSize = static_cast<DWORD>((std::wcslen(value) + 1) * sizeof(wchar_t));
    const LSTATUS setSt = RegSetValueExW(
        hKey,
        kLanguageValueName,
        0,
        REG_SZ,
        reinterpret_cast<const BYTE*>(value),
        byteSize);

    RegCloseKey(hKey);
    return setSt == ERROR_SUCCESS;
}

}  // namespace wrcg
