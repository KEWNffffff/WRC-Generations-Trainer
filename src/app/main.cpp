#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <cstring>
#include <optional>

#include "../core/process_patcher.h"
#include "../core/settings.h"
#include "../core/wrcg_patches.h"
#include "../ui/trainer_window.h"

namespace {

struct CliOptions {
    bool smokeExit = false;
    std::optional<wrcg::Language> langOverride;
};

CliOptions ParseCliOptions() {
    CliOptions opts{};
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        return opts;
    }
    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--smoke-exit") == 0) {
            opts.smokeExit = true;
        } else if (_wcsicmp(argv[i], L"--lang=zh") == 0) {
            opts.langOverride = wrcg::Language::ZhCn;
        } else if (_wcsicmp(argv[i], L"--lang=en") == 0) {
            opts.langOverride = wrcg::Language::EnUs;
        }
    }
    LocalFree(argv);
    return opts;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, PWSTR /*pCmdLine*/, int nCmdShow) {
    const CliOptions cli = ParseCliOptions();
    const bool smokeExit = cli.smokeExit;

    HANDLE singletonMutex = nullptr;
    if (!smokeExit) {
        singletonMutex = CreateMutexW(nullptr, TRUE, L"Local\\WRCG_Timer_Trainer_Singleton");
        if (singletonMutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
            HWND existing = FindWindowW(ui::TrainerWindow::kWindowClassName, nullptr);
            if (existing != nullptr) {
                if (IsIconic(existing)) {
                    ShowWindow(existing, SW_RESTORE);
                }
                SetForegroundWindow(existing);
            }
            CloseHandle(singletonMutex);
            return 0;
        }
    }

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    wrcg::ProcessPatcher patcher(L"WRCG.exe", wrcg::CreateWrcgTimerPatchSpecs());
    ui::TrainerWindow window(patcher, cli.langOverride);

    if (!window.Create(hInstance, smokeExit ? SW_SHOWNOACTIVATE : nCmdShow)) {
        if (singletonMutex != nullptr) {
            CloseHandle(singletonMutex);
        }
        return 1;
    }

    MSG msg{};
    if (smokeExit) {
        UpdateWindow(window.Handle());
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        SendMessageW(window.Handle(), WM_CLOSE, 0, 0);
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    } else {
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (singletonMutex != nullptr) {
        CloseHandle(singletonMutex);
    }

    return smokeExit ? 0 : static_cast<int>(msg.wParam);
}
