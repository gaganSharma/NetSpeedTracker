# NetSpeedTaskbar

![Version](https://img.shields.io/badge/Version-v2.0.0-purple)
![Language](https://img.shields.io/badge/C%2B%2B-17-blue?logo=cplusplus)
![Platform](https://img.shields.io/badge/Platform-Windows%2010%20%2F%2011-0078D6?logo=windows)
![Dependencies](https://img.shields.io/badge/Runtime%20Dependencies-Zero-brightgreen)
![Architecture](https://img.shields.io/badge/Win32-Single--Threaded-informational)

A lightweight, native **C++17 Win32** network speed monitor that sits cleanly inside the Windows 10/11 taskbar—no Electron, no .NET runtime, no DLL injection, and zero external dependencies.

> **Architecture Note (`v2.0.0`)**: Starting with `v2.0.0`, the To-Do & desktop tasks feature introduced in `v1.1.0`–`v1.6.0` has been separated into its own standalone Windows 11 application (**`TaskNotes`**) so `NetSpeedTaskbar` remains laser-focused on pure network speed and live connection monitoring. Any legacy tasks in `%LOCALAPPDATA%\NetSpeedTaskbar\todos.tsv` are left untouched on disk and automatically imported by `TaskNotes` on first launch.

---

## Features

- **Native Taskbar Docking** — Integrates directly into `Shell_TrayWnd` via user-space `WS_CHILD` parenting with an automatic **Floating Mode** (`WS_POPUP`) fallback and automatic recovery if `explorer.exe` restarts (`TaskbarCreated`).
- **Real-Time 1 Hz Telemetry** — Polls the Windows kernel MIB table (`GetIfTable2`) on a single thread with minimal CPU and memory overhead.
- **Accurate Readings** — Filters active physical hardware NICs (excluding loopback and VPN TUN/TAP virtual adapters to prevent double-counting) and clamps anomalies across sleep/hibernation or adapter resets.
- **Crisp HiDPI & Full-Container Click** — Per-Monitor V2 DPI awareness, 32-bit premultiplied ARGB layered rendering (`alpha = 1` Docked background so clicking anywhere inside the taskbar container opens the dashboard), greyscale anti-aliased typography, and automatic Light/Dark mode palettes.
- **Portable & Non-Invasive** — Single-instance enforcement via a named mutex, user-level `asInvoker` UAC manifest, and zero startup Registry hooks (preferences persisted under `HKCU\Software\NetSpeedTaskbar`).
- **Flexible Display, Units & Visibility** — Toggle between `B/s` (`KB/s`, `MB/s`) and `bps` (`Kbps`, `Mbps`), switch between Docked and Floating modes, and display **Both (`↓` + `↑`)**, **Download Only (`↓`)**, or **Upload Only (`↑`)** (vertically centered in the widget) from the **Settings** tab or right-click menu.
- **Minimalist Network Flyout ↔ Sidebar Application Window Dashboard** — Left-click anywhere on the taskbar widget to open the dashboard and switch anytime via **`↗ Window`** / **`↙ Flyout`** (or right-click menu):
  - **Widget Flyout *(Compact Default)***: Clean, auto-dismissing `304×312` single-view popup focused exclusively on live Download/Upload cards and a full-height 60-second sparkline graph.
  - **Application Window *(Resizable Sidebar)***: Full native `WS_OVERLAPPEDWINDOW` (`700×540` default, `520×440` min) with a `176 px` left navigation sidebar (`Network`, bottom-pinned `Settings`, `↙ Flyout`, and `Exit`), live **Network Activity Monitor**, a dedicated **Settings** tab (Widget Placement, Speed Units, Widget Speed Display, Clear Stats, Clear IP Cache), and saved multi-monitor bounds.
- **Live Network Activity Monitor & Custom IP Lookup Table *(Window Mode)*** — On-demand per-app and per-connection monitor inside Window mode's **Network** tab (`By App` | `Conns` views and `All` | `Web` | `BG` filters) using standard-user `GetExtendedTcpTable` / `GetExtendedUdpTable` socket enumeration, process classification (`Browser`/`Web`, `App`, `Background`), Windows local DNS cache (`dnsapi.dll`), and a persistent **`HostLookupStore`** (`%LOCALAPPDATA%\NetSpeedTaskbar\host_lookup.tsv`) that maps IPs to visited website/domain names (Local DNS → Foreground Browser Tab correlation with shared-CDN protection → Cleaned PTR / CDN provider → raw IP).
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

**Versioned Auto-Build (`package.json` → `build/vX.Y.Z/`):**

```powershell
# Reads version from package.json, syncs resource.h & CMakeLists.txt, builds into build/v2.0.0/
powershell -ExecutionPolicy Bypass -File scripts\build_release.ps1 -RunTests

# Bump version automatically (patch | minor | major) and build into the new build/vX.Y.Z/ folder
powershell -ExecutionPolicy Bypass -File scripts\build_release.ps1 -Bump patch -RunTests

# Launch the latest version listed in package.json (stops any older instance automatically)
.\run_latest.bat
```

**MinGW / TDM-GCC (PowerShell):**

```powershell
# Automatically outputs to build/v<version-from-package.json>/
powershell -ExecutionPolicy Bypass -File scripts\build_mingw.ps1 -RunTests
```

**Direct MSVC Release Script** *(from x64 Native Tools Command Prompt for VS 2022)*:

```bat
scripts\build_msvc.bat
```

The standalone executables (`NetSpeedTaskbar.exe` and `netspeed-ctl.exe`) are output to `build/vX.Y.Z/` (along with `build-info.json`) and link strictly against native Windows system libraries (`iphlpapi`, `ws2_32`, `dwmapi`, `user32`, `gdi32`, `advapi32`, plus dynamic `dnsapi.dll`).

### Shell Command Center (`netspeed-ctl`)

```powershell
# Launch live interactive 1 Hz ANSI dashboard (hotkeys: U, P, R, :, H, Q)
.\build\v2.0.0\netspeed-ctl.exe

# Capture a single live reading as JSON or human-readable output
.\build\v2.0.0\netspeed-ctl.exe snapshot --json
.\build\v2.0.0\netspeed-ctl.exe snapshot --bits

# Check widget process and configuration status
.\build\v2.0.0\netspeed-ctl.exe status
```

---

## Project Status & Roadmap

- [x] Base C++17 Win32 project architecture, build system, embedded manifest, and unit test harness
- [x] `TelemetryEngine` — `GetIfTable2` hardware NIC polling & delta aggregation
- [x] `netspeed-ctl` — Native Shell Command Center & live ANSI telemetry dashboard (sparklines, peaks/totals, CLI subcommands)
- [x] `TaskbarDocker` — `WS_CHILD` docking, geometry sync, and Floating mode fallback & clamping
- [x] `WidgetRenderer` — 32-bit premultiplied ARGB full-container clickable rendering, `Both` / `Download Only` / `Upload Only` speed visibility, Light/Dark palettes, DWM rounded corners
- [x] `ConfigManager` — `HKCU` Registry load/save (`HKCU\Software\NetSpeedTaskbar`, including `SpeedVisibility`, `LastActiveTab`, `DashboardMode`, & `AppWindow` bounds)
- [x] `AppController` — Hidden top-level sentinel window, explorer-restart recovery, right-click context menu, Floating drag/drop, on-demand network activity polling
- [x] `FlyoutMenu` — Minimalist single-view **Network Flyout** ↔ Resizable **Sidebar Application Window** (`Network` + `Settings`)
- [x] `NetworkActivityMonitor` & `HostLookupStore` — Standard-user live TCP/UDP per-app & per-connection activity viewer (`By App` / `Conns`, `All` / `Web` / `BG`) with local DNS cache + persistent browser-tab IP-to-website lookup table (`host_lookup.tsv`)
- [x] Multi-resolution native Windows app icon (`resources/NetSpeedTaskbar.ico`), SemVer `package.json` manifest, `build/vX.Y.Z/` versioned build pipeline & `run_latest.bat` launcher
- [x] `v2.0.0` Separation — Extracted To-Do & permanent Windows 11 desktop notes into standalone **`TaskNotes`** app

---

## Documentation

- **[Codebase Learning Guide (8-Chapter Walkthrough)](docs/learn/README.md)** — In-depth C++17 & Win32 systems programming textbook walking through every module, code pattern, pitfall, and hands-on exercise.
- **[User Guide & Troubleshooting](docs/USER_GUIDE.md)** — Display modes, minimalist Flyout vs. Sidebar Window, Network Activity Monitor, Settings tab, right-click menu, HKCU Registry reference, clean uninstall, and FAQ.
- **[CLI & Dashboard Reference (`netspeed-ctl`)](docs/CLI_REFERENCE.md)** — Subcommands, flags, JSON schema, TUI hotkeys, and inline command bar.
- **[Technical Module & Testing Reference](docs/MODULES_REFERENCE.md)** — Runtime architecture diagram, C++17 module internals, VersionInfo & icon packaging, and 339-assertion test suite across 9 suites.
- **[Project & Developer Guide](docs/PROJECT_README.md)** — Directory layout, build presets, scripts, testing, and coding standards.
- **[Software Architecture & Design Document (SADD)](docs/NetSpeedTaskbar%20%E2%80%94%20Software%20Architecture%20%26%20Design%20Document%20%28SADD%29.md)** — Original architecture specification, ERD, and ADRs.
- **[Product Website](website/index.html)** — Dedicated static product website with live interactive preview, documentation portal, CLI reference, Terms & Conditions, and license details.

---

## License

`NetSpeedTaskbar` is open source and licensed under the **[MIT + No-AI Training License](LICENSE)** (`Copyright © 2026 Gagan Sharma`).

- **Permitted**: Free for humans to use, study, modify, build, distribute, and use commercially or non-commercially.
- **Not Permitted**: Using the source code, binaries, documentation, or assets to train, fine-tune, evaluate, or build datasets for AI / machine learning models without explicit written authorization.
