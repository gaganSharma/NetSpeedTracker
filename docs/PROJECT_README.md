# NetSpeedTaskbar — Project & Developer Guide

Internal engineering reference for building, navigating, and extending **NetSpeedTaskbar**.
For full architectural rationale, ERD, and ADRs, see [NetSpeedTaskbar — Software Architecture & Design Document (SADD).md](NetSpeedTaskbar%20%E2%80%94%20Software%20Architecture%20%26%20Design%20Document%20%28SADD%29.md).

## Directory Layout

```text
NetSpeedWidget/
├── package.json                 # Single source of truth for app metadata, SemVer version & build scripts
├── run_latest.bat               # Reads package.json, stops any older instance, and launches build/vX.Y.Z/
├── CMakeLists.txt               # CMake 3.20+ C++17 build (MSVC & MinGW, auto-synced version)
├── CMakePresets.json            # Release/Debug presets for MSVC and MinGW
├── Makefile                     # Direct MinGW / TDM-GCC build (mingw32-make)
├── README.md                    # Public GitHub repository README
├── docs/
│   ├── learn/                   # 8-chapter in-depth C++17 & Win32 codebase learning guide
│   ├── PROJECT_README.md        # This developer & project guide
│   ├── USER_GUIDE.md            # End-user guide, Registry settings & troubleshooting
│   ├── CLI_REFERENCE.md         # netspeed-ctl subcommands, TUI hotkeys & JSON schema
│   ├── MODULES_REFERENCE.md     # Deep C++17 module internals & 377-assertion test suite
│   └── NetSpeedTaskbar — Software Architecture & Design Document (SADD).md
├── include/netspeed/
│   ├── core/
│   │   ├── Platform.h           # Windows SDK include wrapper (WIN32_LEAN_AND_MEAN, NOMINMAX)
│   │   └── Constants.h          # Mutex name, HKCU paths, timer ID, DPI & color-key constants
│   ├── model/
│   │   └── Types.h              # Logical ERD entities, UI enums & Network Activity structs
│   ├── config/
│   │   └── ConfigManager.h      # HKCU\Software\NetSpeedTaskbar REG_DWORD persistence
│   ├── telemetry/
│   │   ├── TelemetryEngine.h        # GetIfTable2 polling, delta clamping, speed formatting
│   │   ├── NetworkActivityMonitor.h # TCP/UDP socket enumeration, process classification, DNS/rDNS
│   │   └── HostLookupStore.h        # Thread-safe persistent IP-to-website lookup table (host_lookup.tsv)
│   ├── todo/
│   │   └── TodoStore.h          # Persistent UTF-8 To-Do checklist store (top-insert)
│   ├── taskbar/
│   │   └── TaskbarDocker.h      # Shell_TrayWnd / TrayNotifyWnd docking & TaskbarCreated recovery
│   ├── ui/
│   │   ├── WidgetRenderer.h     # DPI-scaled GDI/ARGB rendering, SpeedVisibility, theme palettes
│   │   └── FlyoutMenu.h         # Unified Win32/DWM dashboard (minimal Flyout & Sidebar App Window)
│   ├── app/
│   │   └── AppController.h      # wWinMain lifecycle, single-instance mutex, WndProc, timer, menus
│   └── cli/
│       ├── DashboardStats.h     # Rolling 60-sample ring buffer, session peaks, averages, byte totals
│       ├── SparklineRenderer.h  # Pure UTF-8 / ASCII sparkline & single-flush ANSI frame renderer
│       ├── ConsoleSession.h     # RAII Win32 VT100/UTF-8 console guard, Ctrl+C hook, non-blocking input
│       └── CommandCenter.h      # CLI arg parser, interactive command bar, 1 Hz dashboard loop
├── src/                         # Module implementations mirroring include/netspeed/ (plus src/cli/main_cli.cpp)
├── resources/
│   ├── resource.h               # Menu IDs, IDI_APP_ICON & shared VersionInfo macros
│   ├── NetSpeedTaskbar.ico      # 7-size (16–256 px) Windows 11 rounded-square app icon
│   ├── NetSpeedTaskbar.manifest # PerMonitorV2 DPI awareness + asInvoker UAC manifest
│   ├── NetSpeedTaskbar.rc       # Embedded app icon, manifest & VS_VERSION_INFO for NetSpeedTaskbar.exe
│   └── netspeed-ctl.rc          # Embedded app icon & VS_VERSION_INFO for netspeed-ctl.exe
├── scripts/
│   ├── build_release.ps1        # SemVer version sync + bump + versioned build/vX.Y.Z/ pipeline
│   ├── build_mingw.ps1          # Direct MinGW / TDM-GCC PowerShell build (defaults to build/vX.Y.Z/)
│   └── build_msvc.bat           # Direct MSVC x64 Release build (outputs to build/vX.Y.Z/msvc/)
└── tests/                       # Zero-dependency C++17 unit tests (10 suites, 377 assertions)
```

## Module Map

| Module | Header / Source | Responsibility |
| :--- | :--- | :--- |
| **AppController** | `include/netspeed/app/AppController.h` · `src/app/AppController.cpp` | Single-instance mutex (`Local\NetSpeedTaskbar_SingleInstance`), PerMonitorV2 DPI setup, Win32 message loop, `WM_TIMER` (1 Hz), clean `HWND` recreation on mode switch (`RecreateWidgetWindowForMode` / `WidgetDestroyAction`), context menu & flyout re-anchoring |
| **ConfigManager** | `include/netspeed/config/ConfigManager.h` · `src/config/ConfigManager.cpp` | `HKCU\Software\NetSpeedTaskbar` `REG_DWORD` persistence (sanitization, RAII guards, reset) |
| **TelemetryEngine** | `include/netspeed/telemetry/TelemetryEngine.h` · `src/telemetry/TelemetryEngine.cpp` | `GetIfTable2` polling, physical hardware NIC filtering, anomaly clamping (`elapsedSec > 5.0` or counter reset), unit formatting |
| **NetworkActivityMonitor** | `include/netspeed/telemetry/NetworkActivityMonitor.h` · `src/telemetry/NetworkActivityMonitor.cpp` | On-demand standard-user TCP/UDP socket enumeration (`GetExtendedTcpTable`/`GetExtendedUdpTable`), process classification (`Browser`/`App`/`Background`), local DNS cache (`dnsapi.dll`), foreground browser-tab correlation, async reverse-DNS worker |
| **HostLookupStore** | `include/netspeed/telemetry/HostLookupStore.h` · `src/telemetry/HostLookupStore.cpp` | Thread-safe persistent custom IP-to-website lookup table (`%LOCALAPPDATA%\NetSpeedTaskbar\host_lookup.tsv`, 500-entry LRU / 30-day TTL, 4-tier priority, shared-CDN collision protection) |
| **TaskbarDocker** | `include/netspeed/taskbar/TaskbarDocker.h` · `src/taskbar/TaskbarDocker.cpp` | `Shell_TrayWnd` / `TrayNotifyWnd` geometry sync (`SWP_NOACTIVATE`), `WS_CHILD` / `WS_POPUP` switching with `WS_EX_LAYERED` reset around `SetParent`, `TaskbarCreated` recovery |
| **WidgetRenderer** | `include/netspeed/ui/WidgetRenderer.h` · `src/ui/WidgetRenderer.cpp` | DPI-scaled `ANTIALIASED_QUALITY` fonts, cached 32-bit premultiplied ARGB `UpdateLayeredWindow` (`alpha = 1` Docked hit-testable background), `SpeedVisibility` (`Both`/`DownloadOnly`/`UploadOnly`) single-row centering, `PaintToDc` fallback, Light/Dark palettes, DWM corners |
| **FlyoutMenu** | `include/netspeed/ui/FlyoutMenu.h` · `src/ui/FlyoutMenu.cpp` | Unified Win32/DWM dashboard host supporting both minimalist **Widget Flyout** (Network + read/toggle To-Do) and resizable **Sidebar Application Window** (Network + Live Activity card, To-Do with always-visible top input, and Settings tab) |
| **TodoStore** | `include/netspeed/todo/TodoStore.h` · `src/todo/TodoStore.cpp` | Persistent UTF-8 To-Do store (`%LOCALAPPDATA%\NetSpeedTaskbar\todos.tsv`), top-insertion & lossless escaping |
| **Data Model** | `include/netspeed/model/Types.h` | `UserConfiguration`, `WidgetWindowState`, `DisplayContext`, `NetworkAdapterInfo`, `AdapterReading`, `TelemetrySnapshot`, `FormattedSpeeds`, `SpeedVisibility`, `ConnectionEntry`, `AppNetworkSummary`, `NetworkActivitySnapshot` |
| **CLI Command Center (`netspeed-ctl`)** | `include/netspeed/cli/*.h` · `src/cli/*.cpp` | Live 1 Hz ANSI telemetry dashboard (`DashboardStats`, `SparklineRenderer`, `ConsoleSession`, `CommandCenter`), interactive command bar, and `snapshot`/`status` CLI subcommands |

## Build Requirements & Toolchain

- **Standard**: C++17 (`UNICODE`, `_UNICODE`, `WIN32_LEAN_AND_MEAN`, `NOMINMAX`)
- **Runtime Dependencies**: None (statically linked CRT; linked strictly against native Windows system libraries: `iphlpapi`, `ws2_32`, `dwmapi`, `user32`, `gdi32`, `advapi32`, plus dynamic `dnsapi.dll`)
- **Manifest**: Embedded via `resources/NetSpeedTaskbar.rc` (`PerMonitorV2` DPI awareness and `asInvoker` UAC)

### Versioning & Auto-Build Convention (`package.json`)

`package.json` is the single source of truth for the application's SemVer version (`MAJOR.MINOR.PATCH`). Builds automatically output into **`build/vX.Y.Z/`** alongside a generated `build-info.json`:

```powershell
# Sync resources/resource.h & CMakeLists.txt and build into build/v<version>/
powershell -ExecutionPolicy Bypass -File scripts\build_release.ps1 -RunTests

# Bump patch / minor / major in package.json, sync headers, and build into the new build/vX.Y.Z/
powershell -ExecutionPolicy Bypass -File scripts\build_release.ps1 -Bump patch -RunTests
powershell -ExecutionPolicy Bypass -File scripts\build_release.ps1 -Bump minor -RunTests

# Launch the latest built version declared in package.json
.\run_latest.bat
```

### Build Commands

#### 1. MinGW / TDM-GCC (PowerShell or GNU Make)

```powershell
# Defaults automatically to build/v<version-from-package.json>/
powershell -ExecutionPolicy Bypass -File scripts\build_mingw.ps1 -RunTests
# Debug build:
powershell -ExecutionPolicy Bypass -File scripts\build_mingw.ps1 -DebugBuild -RunTests
# Or with GNU Make:
mingw32-make
mingw32-make test
```

#### 2. CMake (MSVC or MinGW)

```powershell
cmake --preset msvc-release
cmake --build --preset msvc-release
ctest --test-dir build/msvc-release -C Release --output-on-failure
```

Available presets in `CMakePresets.json`: `msvc-release`, `msvc-debug`, `mingw-release`, `mingw-debug`.

#### 3. Direct MSVC Release Build

From an **x64 Native Tools Command Prompt for VS 2022**:

```bat
scripts\build_msvc.bat
```

## Testing & Code Style

- **Unit Tests**: Zero-dependency C++17 test runner (`tests/test_main.cpp`) covering 10 suites (**377 assertions**): `test_telemetry.cpp`, `test_host_lookup.cpp` (browser-tab title extraction, 4-tier priority, shared-CDN protection, PTR/CIDR inference, TSV round-trip), `test_network_activity.cpp` (process classification, direction inference, filtering, app aggregation, live TCP/UDP smoke test), `test_cli.cpp`, `test_taskbar.cpp`, `test_renderer.cpp` (DIB + ARGB `alpha = 1` hit-test + `SpeedVisibility` single-row centering checks), `test_flyout.cpp` (minimal Flyout, Window Sidebar, Settings tab, direct To-Do input, Network Activity card layout/hit-testing, & DIB checks), `test_todo.cpp` (top-insert, long text, disk round-trip), `test_config.cpp` (isolated HKCU round-trips including `SpeedVisibility`, `LastActiveTab`, `DashboardMode`, & `AppWindow` bounds), and `test_app.cpp` (command reducer including `IDM_VIS_*`, `ClassifyWidgetDestroy` lifecycle classification, & single-instance mutex). See [MODULES_REFERENCE.md](MODULES_REFERENCE.md#4-testing-architecture-tests) for details.
- **Formatting**: Controlled by `.clang-format` (Google-based style, C++17, 4-space indent, 100-column limit).
- **Warnings**: Keep builds warning-free under `/W4` (MSVC) and `-Wall -Wextra -Wpedantic` (MinGW/GCC).

## Additional Documentation

- [learn/README.md](learn/README.md) — 8-chapter in-depth C++17 & Win32 codebase learning guide (code walkthroughs, diagrams, pitfalls, and exercises)
- [USER_GUIDE.md](USER_GUIDE.md) — End-user manual, Registry schema, and troubleshooting
- [CLI_REFERENCE.md](CLI_REFERENCE.md) — `netspeed-ctl` commands, TUI controls, and JSON output
- [MODULES_REFERENCE.md](MODULES_REFERENCE.md) — Runtime architecture diagram and module internals
- [NetSpeedTaskbar — Software Architecture & Design Document (SADD).md](NetSpeedTaskbar%20%E2%80%94%20Software%20Architecture%20%26%20Design%20Document%20%28SADD%29.md) — Architecture specification, ERD, and ADRs
