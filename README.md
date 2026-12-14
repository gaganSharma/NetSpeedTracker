# NetSpeedTaskbar

Native, single-threaded, zero-dependency C++17 Win32 network speed widget for the Windows taskbar.

See the full specification in [docs/NetSpeedTaskbar — Software Architecture & Design Document (SADD).md](docs/NetSpeedTaskbar%20%E2%80%94%20Software%20Architecture%20%26%20Design%20Document%20%28SADD%29.md).

## Project Structure

```text
NetSpeedWidget/
├── CMakeLists.txt               # CMake 3.20+ C++17 build (MSVC & MinGW)
├── CMakePresets.json            # Release/Debug presets for MSVC and MinGW
├── Makefile                     # Direct MinGW / TDM-GCC build (mingw32-make)
├── docs/                        # Architecture & design documentation (SADD)
├── include/netspeed/
│   ├── core/
│   │   ├── Platform.h           # Windows SDK include wrapper (WIN32_LEAN_AND_MEAN, NOMINMAX)
│   │   └── Constants.h          # Mutex name, HKCU paths, timer ID, DPI & color-key constants
│   ├── model/
│   │   └── Types.h              # Logical ERD entities & enums
│   ├── config/
│   │   └── ConfigManager.h      # HKCU Registry persistence & startup key sync
│   ├── telemetry/
│   │   └── TelemetryEngine.h    # GetIfTable2 polling, delta clamping, speed formatting
│   ├── taskbar/
│   │   └── TaskbarDocker.h      # Shell_TrayWnd / TrayNotifyWnd docking & TaskbarCreated recovery
│   ├── ui/
│   │   └── WidgetRenderer.h     # DPI-scaled GDI rendering, double-buffering, theme palettes
│   └── app/
│       └── AppController.h      # wWinMain lifecycle, single-instance mutex, WndProc, timer, menus
├── src/                         # Module implementations matching include/netspeed/
├── resources/
│   ├── resource.h               # Menu & version resource IDs
│   ├── NetSpeedTaskbar.manifest # PerMonitorV2 DPI awareness + asInvoker UAC manifest
│   └── NetSpeedTaskbar.rc       # Embedded manifest & VS_VERSION_INFO
├── scripts/
│   ├── build_mingw.ps1          # Direct MinGW / TDM-GCC PowerShell build & test script
│   └── build_msvc.bat           # Direct MSVC x64 Release build script
└── tests/                       # Zero-dependency C++17 unit tests
```

## Building

### Option 1: MinGW / TDM-GCC (PowerShell or `mingw32-make`)

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build_mingw.ps1 -RunTests
# or with GNU Make:
mingw32-make
mingw32-make test
```

### Option 2: CMake (MSVC or MinGW)

```powershell
cmake --preset msvc-release
cmake --build --preset msvc-release
ctest --test-dir build/msvc-release -C Release --output-on-failure
```

### Option 3: Direct MSVC Release Script

From an **x64 Native Tools Command Prompt for VS 2022**:

```bat
scripts\build_msvc.bat
```
