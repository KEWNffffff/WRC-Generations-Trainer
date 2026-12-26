param(
    [switch]$BuildTests
)

$ErrorActionPreference = "Stop"

Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Force -Path "build" | Out-Null

    Write-Host "[1/2] Compiling resource.rc..."
    & windres -c 65001 "src/app/resource.rc" -O coff -o "build/resource.res"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "[2/2] Building WRC Generations Timer Trainer.exe..."
    & g++ -std=c++17 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -finput-charset=UTF-8 `
        -municode -mwindows -static -static-libgcc -static-libstdc++ `
        "src/app/main.cpp" "src/ui/trainer_window.cpp" "src/core/aob_scanner.cpp" "src/core/process_patcher.cpp" "src/core/settings.cpp" `
        "build/resource.res" -o "WRC Generations Timer Trainer.exe" `
        -luser32 -lgdi32 -ldwmapi -lmsimg32 -lcomctl32 -lpsapi -lshell32 -ladvapi32
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "Built: $PSScriptRoot\WRC Generations Timer Trainer.exe"

    if ($BuildTests) {
        Write-Host "[Tests 1/2] Building build/mock_target.exe..."
        & g++ -std=c++17 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -finput-charset=UTF-8 `
            -static -static-libgcc -static-libstdc++ `
            "tests/mock_target.cpp" -o "build/mock_target.exe"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        Write-Host "[Tests 2/2] Building build/test_core.exe..."
        & g++ -std=c++17 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -finput-charset=UTF-8 `
            -static -static-libgcc -static-libstdc++ `
            "tests/test_core.cpp" "src/core/aob_scanner.cpp" "src/core/process_patcher.cpp" "src/core/settings.cpp" `
            -o "build/test_core.exe" -lpsapi -ladvapi32
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        Write-Host "Built test binaries in: $PSScriptRoot\build"
    }
}
finally {
    Pop-Location
}
