# WRC Generations Trainer / WRC 世代修改器

Standalone stage timer trainer for **WRC Generations** (`WRCG.exe`, x64) — offline single-player career only.  
**WRC Generations（WRC 世代）** 独立赛段计时修改器（适配 `WRCG.exe` x64）—— 仅限单人生涯/离线模式使用。

[English](#english) | [简体中文](#简体中文)

---

## English

### Overview

**WRC Generations Timer Trainer** is a lightweight, standalone Windows (x64) trainer for *WRC Generations* (`WRCG.exe`). It lets you pause/freeze the stage timer in offline single-player career mode without affecting car physics, AI, or controls.

### Features

- **Pause / Freeze Stage Timer**: Freezes the in-game stage clock only; vehicle physics, handling, AI, and controls remain completely unaffected.
- **Bilingual UI (English / Chinese) with Auto-Save**: Click the **`中/EN`** button in the top-right corner to switch between English and Simplified Chinese. Your choice is automatically persisted (via `HKCU\Software\WRCG_Timer_Trainer`) and restored the next time you open the trainer.
- **Global Hotkeys (Fullscreen Friendly)**: Press **`F1`** by default to toggle the timer freeze from inside fullscreen gameplay. Click the hotkey pill to cycle through `F1`, `Num 0`, `F2`, and `F3` (with automatic low-level key polling fallback if a global hotkey is occupied by another app).
- **Always-on-Top & Audio Cues**: Built-in **`On Top`** window pinning and **`Sound`** cue toggles.
- **Safe AOB Signature Verification & Auto-Restore**: Locates target instructions in `WRCG.exe`'s `.text` section via unique AOB signatures and refuses to patch if signatures do not match uniquely. Turning the switch off or closing the trainer automatically restores the original game instructions.
- **Zero-Dependency Standalone Executable**: Statically linked native Win32 C++ binary — no runtime installers, DLLs, or extra files required. It can be placed and run from any folder.

### How to Use

1. **Download**: Download `WRC Generations Timer Trainer.exe` from the [Releases](https://github.com/KEWNffffff/WRC-Generations-Trainer/releases) page. No installation is needed, and it does **not** need to be placed inside the game directory.
2. **Launch the Game**: Start **WRC Generations** (`WRCG.exe`) and enter a single-player / offline career stage.
3. **Run the Trainer**: Double-click `WRC Generations Timer Trainer.exe` (you can start it before or after launching the game — it automatically polls for `WRCG.exe`).
   - *Tip*: If the status banner reports access denied, right-click the `.exe` and select **Run as Administrator**.
4. **Confirm Connection**: Wait until the status banner turns green and displays `Attached to WRCG.exe (PID: ...) · Ready`.
5. **Freeze / Resume Timer**:
   - Press **`F1`** in-game (or click the **ON / OFF** switch on the trainer) to freeze or unfreeze the stage timer.
   - Click the hotkey pill (`F1`) to switch between `F1`, `Num 0`, `F2`, and `F3`.
6. **Header Controls**:
   - **`中/EN`**: Toggle UI language between English and Chinese (remembered across restarts).
   - **`On Top`**: Pin the trainer window above other windows.
   - **`Sound`**: Enable or mute activation/error audio cues.
7. **Restore Original Code**: Toggle the switch **OFF** or simply close the trainer — original game code is restored automatically.

### Build from Source

Requires Windows 10/11 (x64) with MinGW-w64 (`g++` with C++17 support and `windres`) on `PATH`:

```powershell
# Build standalone executable: WRC Generations Timer Trainer.exe
.\build.ps1

# Build standalone executable + unit/integration test binaries in build/
.\build.ps1 -BuildTests
.\build\test_core.exe
```

### Disclaimer

> **For offline single-player career mode ONLY.**  
> Do **NOT** use this tool in online multiplayer, Leagues, clubs, or online leaderboards.

---

## 简体中文

### 简介

**WRC Generations 生涯计时修改器** 是一款专为《WRC Generations（WRC 世代）》（`WRCG.exe` x64）打造的轻量级独立桌面修改器，可在单人生涯/离线模式中随时暂停或冻结赛段计时，同时不影响车辆物理、操控手感与 AI 表现。

### 功能特性

- **暂停 / 冻结赛段计时**：仅冻结比赛赛段计时器，不影响车辆物理引擎、操作响应与 AI 行为。
- **中英文双语切换与自动记忆**：点击右上角 **`中/EN`** 按钮即可一键切换简体中文/英文界面；切换后会自动保存设置（写入用户注册表 `HKCU\Software\WRCG_Timer_Trainer`），下次打开将自动保留上次使用的语言。
- **全局热键（支持全屏游戏）**：默认热键为 **`F1`**，游戏全屏状态下也可直接触发；点击热键胶囊可在 `F1`、`Num 0`、`F2`、`F3` 之间循环切换（若热键被其他软件占用，会自动切换到底层按键轮询）。
- **窗口置顶与音效提示**：支持一键切换 **`置顶`** 与 **`音效`** 开关。
- **安全 AOB 特征码校验与自动还原**：写入前对 `WRCG.exe` 的 `.text` 代码段执行唯一特征码匹配，未唯一匹配时自动禁止修改以保护游戏进程；关闭功能开关或退出修改器时会自动还原游戏原始代码。
- **单文件绿色独立运行**：采用静态链接编译的原生 Win32 C++ 程序，无需安装任何运行库或附加 DLL，从 Releases 下载单个 `.exe` 即可放在任意目录直接运行。

### 使用步骤

1. **下载程序**：前往本仓库的 [Releases](https://github.com/KEWNffffff/WRC-Generations-Trainer/releases) 页面下载 `WRC Generations Timer Trainer.exe`（绿色单文件，无需安装，也不必放入游戏目录）。
2. **启动游戏**：运行 **WRC Generations**（`WRCG.exe`）并进入单人生涯/离线赛段。
3. **运行修改器**：双击运行 `WRC Generations Timer Trainer.exe`（先开游戏或先开修改器均可，程序会自动检测并连接 `WRCG.exe`）。
   - *提示*：如果界面提示“无法打开游戏进程”，请右键该 `.exe` 选择 **以管理员身份运行**。
4. **确认连接状态**：等待状态栏变为绿色并显示 `已连接 WRCG.exe (PID: ...) · 就绪`。
5. **冻结 / 恢复计时**：
   - 在游戏中按下 **`F1`**（或点击修改器上的 **开 / 关** 开关）即可冻结或恢复赛段计时。
   - 点击界面中的热键胶囊（默认 `F1`）可循环切换为 `F1` / `Num 0` / `F2` / `F3`。
6. **顶部快捷按钮**：
   - **`中/EN`**：切换中英文界面（自动保存，下次打开生效）。
   - **`置顶`**：将修改器窗口保持在最前端。
   - **`音效`**：开启或关闭状态切换提示音。
7. **自动还原**：关闭计时冻结开关，或直接关闭修改器窗口，程序会自动将游戏内存中的原始指令完整还原。

### 从源码编译

需要 Windows 10/11 (x64) 环境，并在 `PATH` 中安装 MinGW-w64（含支持 C++17 的 `g++` 与 `windres`）：

```powershell
# 编译独立可执行文件：WRC Generations Timer Trainer.exe
.\build.ps1

# 同时编译独立可执行文件与 build/ 下的测试程序
.\build.ps1 -BuildTests
.\build\test_core.exe
```

### 免责声明

> **仅限单人生涯/离线模式使用。**  
> 请勿将本工具用于任何联机多人模式、联赛或在线排行榜。
