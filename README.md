# NetSpeedTaskbar

![Language](https://img.shields.io/badge/C%2B%2B-17-blue?logo=cplusplus)
![Platform](https://img.shields.io/badge/Platform-Windows%2010%20%2F%2011-0078D6?logo=windows)
![Dependencies](https://img.shields.io/badge/Runtime%20Dependencies-Zero-brightgreen)
![Architecture](https://img.shields.io/badge/Win32-Single--Threaded-informational)

A lightweight, native **C++17 Win32** network speed monitor that sits cleanly inside the Windows 10/11 taskbar—no Electron, no .NET runtime, no DLL injection, and zero external dependencies.

---

## Features

- **Native Taskbar Docking** — Integrates directly into `Shell_TrayWnd` via user-space `WS_CHILD` parenting with an automatic **Floating Mode** (`WS_POPUP`) fallback and automatic recovery if `explorer.exe` restarts (`TaskbarCreated`).
- **Real-Time 1 Hz Telemetry** — Polls the Windows kernel MIB table (`GetIfTable2`) on a single thread with minimal CPU and memory overhead.
- **Accurate Readings** — Filters active physical hardware NICs (excluding loopback and VPN TUN/TAP virtual adapters to prevent double-counting) and clamps anomalies across sleep/hibernation or adapter resets.
- **Crisp HiDPI & Theme Support** — Per-Monitor V2 DPI awareness, greyscale anti-aliased GDI typography (`ANTIALIASED_QUALITY`), colour-key transparency over Mica/Acrylic taskbars, and automatic Light/Dark mode palettes.
- **Portable & Non-Invasive** — Single-instance enforcement via a named mutex, user-level `asInvoker` UAC manifest, and zero config files on disk (persisted cleanly under `HKCU\Software\NetSpeedTaskbar`).
- **Flexible Display & Units** — Toggle between `B/s` (`KB/s`, `MB/s`) and `bps` (`Kbps`, `Mbps`), and switch between Docked and Floating modes via right-click context menu.
- **In-App Flyout Dashboard** — Left-click the widget to open a native Windows 11-style flyout with live Download/Upload cards, a 60-second throughput graph, session peaks/totals, and instant Docked/Floating, B/s/bps, Reset, and Exit buttons.
- **Shell Command Center & Live TUI Dashboard (`netspeed-ctl`)** — Native ANSI terminal dashboard with 1 Hz live speeds, rolling sparklines, session peaks/averages/totals, interactive hotkeys & command bar, plus scriptable `snapshot --json` and `status` subcommands.

---

## Quick Start

### Prerequisites

- **OS**: Windows 10 (1703+) or Windows 11 (x64)
- **Compiler** (any one of):
  - Visual Studio 2022 (MSVC + Windows SDK)
  - MinGW-w64 / TDM-GCC (`g++`, `windres`)
  - Optional: CMake 3.20+

### Build from Source

**CMake (MSVC x64 Release):**

```powershell
git clone https://github.com/gaganSharma/NetSpeedTracker.git
cd NetSpeedTracker
cmake --preset msvc-release
cmake --build --preset msvc-release
```

**MinGW / TDM-GCC (PowerShell):**

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build_mingw.ps1 -RunTests
```

**Direct MSVC Release Script** *(from x64 Native Tools Command Prompt for VS 2022)*:

```bat
scripts\build_msvc.bat
```

The standalone executables (`NetSpeedTaskbar.exe` and `netspeed-ctl.exe`) are output to `build/` and link strictly against native Windows system libraries (`iphlpapi`, `dwmapi`, `user32`, `gdi32`, `advapi32`).

### Shell Command Center (`netspeed-ctl`)

```powershell
# Launch live interactive 1 Hz ANSI dashboard (hotkeys: U, P, R, :, H, Q)
.\build\netspeed-ctl.exe

# Capture a single live reading as JSON or human-readable output
.\build\netspeed-ctl.exe snapshot --json
.\build\netspeed-ctl.exe snapshot --bits

# Check widget process and configuration status
.\build\netspeed-ctl.exe status
```

---

## Project Status & Roadmap

- [x] Base C++17 Win32 project architecture, build system, embedded manifest, and unit test harness
- [x] `TelemetryEngine` — `GetIfTable2` hardware NIC polling & delta aggregation
- [x] `netspeed-ctl` — Native Shell Command Center & live ANSI telemetry dashboard (sparklines, peaks/totals, CLI subcommands)
- [x] `TaskbarDocker` — `WS_CHILD` docking, geometry sync, and Floating mode fallback & clamping
- [x] `WidgetRenderer` — Off-screen double-buffered GDI rendering, Light/Dark palettes, DWM rounded corners
- [x] `ConfigManager` — `HKCU` Registry load/save (`HKCU\Software\NetSpeedTaskbar`)
- [x] `AppController` — Right-click context menu, mode/unit toggles, and Floating mode drag/drop
- [x] `FlyoutMenu` — Native Win32/DWM in-app flyout dashboard with 60-second live graph & quick-action controls

---

## Documentation

- **[Codebase Learning Guide (8-Chapter Walkthrough)](docs/learn/README.md)** — In-depth C++17 & Win32 systems programming textbook walking through every module, code pattern, pitfall, and hands-on exercise.
- **[User Guide & Troubleshooting](docs/USER_GUIDE.md)** — Display modes, right-click menu, HKCU Registry reference, clean uninstall, and FAQ.
- **[CLI & Dashboard Reference (`netspeed-ctl`)](docs/CLI_REFERENCE.md)** — Subcommands, flags, JSON schema, TUI hotkeys, and inline command bar.
- **[Technical Module & Testing Reference](docs/MODULES_REFERENCE.md)** — Runtime architecture diagram, C++17 module internals, VersionInfo packaging, and 216-assertion test suite.
- **[Project & Developer Guide](docs/PROJECT_README.md)** — Directory layout, build presets, scripts, testing, and coding standards.
- **[Software Architecture & Design Document (SADD)](docs/NetSpeedTaskbar%20%E2%80%94%20Software%20Architecture%20%26%20Design%20Document%20%28SADD%29.md)** — Original architecture specification, ERD, and ADRs.
