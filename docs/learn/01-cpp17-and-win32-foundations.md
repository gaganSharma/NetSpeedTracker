# Chapter 1: C++17 & Win32 Foundations

> **Previous**: [Guide Index](README.md) · **Next**: [Chapter 2: Kernel Telemetry Engine](02-kernel-telemetry-engine.md)

## Learning Objectives
- Understand why Win32 header inclusion order matters (`<winsock2.h>` before `<windows.h>`).
- Learn what `UNICODE`, `_UNICODE`, `WIN32_LEAN_AND_MEAN`, and `NOMINMAX` prevent.
- See how `wWinMain` (GUI subsystem) differs from `wmain` (Console subsystem).
- Learn how C++17 `inline constexpr` constants and strongly typed `enum class` structs map an architecture ERD directly into code.

## Files Covered
- `include/netspeed/core/Platform.h`
- `include/netspeed/core/Constants.h`
- `include/netspeed/model/Types.h`
- `src/main.cpp`
- `src/cli/main_cli.cpp`

---

## Architecture & Mental Model

Every module in the codebase sits on top of three tiny foundational headers so that platform macros, constants, and domain types are defined **once** and shared cleanly between the GUI app (`NetSpeedTaskbar.exe`), the CLI tool (`netspeed-ctl.exe`), and the test binary (`netspeed_tests.exe`):

```mermaid
flowchart LR
    Platform["core/Platform.h<br/>Win10 SDK & Header Ordering"] --> Constants["core/Constants.h<br/>Names, IDs, DPI & Color Key"]
    Platform --> Types["model/Types.h<br/>Domain Structs & Enums"]
    Constants --> Types
    Types --> Core["Core Modules<br/>Telemetry, Docker, Renderer,<br/>Flyout, Config, App, CLI"]
```

---

## Annotated Code Walkthrough

### 1. Taming Windows Headers (`include/netspeed/core/Platform.h`)

```cpp
#pragma once

// Target Windows 10 (1703+ for PerMonitorV2 DPI awareness)
#ifndef WINVER
#define WINVER 0x0A00
#endif

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

// Include winsock2 before windows.h to satisfy iphlpapi / netioapi ordering
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <dwmapi.h>
```

**Why every single line here exists:**
- `#pragma once`: Modern include guard preventing duplicate compilation of the header in one translation unit.
- `_WIN32_WINNT 0x0A00` / `WINVER 0x0A00`: Tells the Windows SDK headers to expose Windows 10 APIs such as `SetProcessDpiAwarenessContext` and `GetIfTable2`. Without this, older MinGW headers may hide post-Windows-7 declarations.
- `WIN32_LEAN_AND_MEAN`: Excludes rarely used legacy Windows headers (cryptography, DDE, RPC, Winsock 1) from `<windows.h>`, speeding up builds AND preventing `<windows.h>` from pulling in old `<winsock.h>`.
- `NOMINMAX`: Stops `<windows.h>` from defining `#define min(a,b)` and `#define max(a,b)` preprocessor macros, which otherwise break `std::min`, `std::max`, `std::clamp`, and `std::numeric_limits<double>::max()`!
- **`<winsock2.h>` BEFORE `<windows.h>`**: `<iphlpapi.h>` and `<netioapi.h>` require Winsock 2 types. If `<windows.h>` is included first without `WIN32_LEAN_AND_MEAN`, it includes legacy `<winsock.h>`, causing dozens of struct redefinition errors when `<winsock2.h>` appears later. Centralizing all Windows includes inside `Platform.h` eliminates header-order bugs across the entire project.

### 2. Compile-Time Constants in C++17 (`include/netspeed/core/Constants.h`)

```cpp
namespace netspeed::constants {

inline constexpr wchar_t kAppName[]                 = L"NetSpeedTaskbar";
inline constexpr wchar_t kWindowClassName[]         = L"NetSpeedTaskbarWidgetWnd";
inline constexpr wchar_t kSentinelWindowClassName[] = L"NetSpeedTaskbarSentinelWnd";
inline constexpr wchar_t kFlyoutWindowClassName[]   = L"NetSpeedTaskbarFlyoutWnd";
inline constexpr wchar_t kMutexName[]               = L"Local\\NetSpeedTaskbar_SingleInstance";

inline constexpr UINT_PTR kTelemetryTimerId     = 1;
inline constexpr UINT_PTR kRecoveryTimerId      = 2;
inline constexpr int      kDefaultRefreshMs     = 1000;
inline constexpr double   kMaxValidElapsedSec   = 5.0;

inline constexpr COLORREF kTransparencyColorKey = RGB(1, 1, 1);

} // namespace netspeed::constants
```

**C++17 features at work:**
- **Nested namespace syntax**: `namespace netspeed::constants { ... }` replaces nested `namespace netspeed { namespace constants { ... } }`.
- **`inline constexpr`**: Prior to C++17, putting `constexpr` arrays in a header could create separate copies per `.cpp` file or trigger ODR (One Definition Rule) violations if their address was taken. `inline constexpr` guarantees a single shared entity across all translation units with zero runtime cost.
- **`L"..."` Wide String Literals**: Windows' native kernel and UI APIs (`*W` functions like `FindWindowW`, `CreateWindowExW`, `DrawTextW`) use UTF-16 (`wchar_t`). Passing `L"..."` avoids lossy ANSI codepage conversions.

### 3. Modeling the ERD as Plain Data Structs (`include/netspeed/model/Types.h`)

```cpp
enum class DisplayMode : uint32_t {
    Docked   = 0, // WS_CHILD attached to Shell_TrayWnd
    Floating = 1  // WS_POPUP topmost draggable window
};

enum class SpeedUnit : uint32_t {
    BytesPerSec = 0, // B/s, KB/s, MB/s, GB/s
    BitsPerSec  = 1  // bps, Kbps, Mbps, Gbps
};

struct UserConfiguration {
    DisplayMode displayMode       = DisplayMode::Docked;
    SpeedUnit   speedUnit         = SpeedUnit::BytesPerSec;
    int         floatingPosX      = 100;
    int         floatingPosY      = 100;
    int         refreshIntervalMs = constants::kDefaultRefreshMs;
};
```

**Design takeaways:**
- **`enum class : uint32_t`**: Scoped enums prevent accidental implicit conversion to `int` (you can't accidentally compare a `DisplayMode` to a `SpeedUnit`), while specifying `: uint32_t` matches Windows `REG_DWORD` (32-bit unsigned) cleanly when persisting to the Registry.
- **Default Member Initializers**: Every struct field in `Types.h` has an explicit default (`= 0`, `= nullptr`, `= DisplayMode::Docked`). Simply writing `UserConfiguration cfg{};` produces a valid, initialized object with zero uninitialized garbage memory.

### 4. Two Subsystems, Two Entry Points (`src/main.cpp` vs. `src/cli/main_cli.cpp`)

**GUI Entry Point (`src/main.cpp` — `/SUBSYSTEM:WINDOWS` / `-mwindows`):**
```cpp
#include "netspeed/app/AppController.h"

int WINAPI wWinMain(HINSTANCE hInstance,
                    HINSTANCE /*hPrevInstance*/,
                    LPWSTR    /*lpCmdLine*/,
                    int       nCmdShow) {
    netspeed::app::AppController app;
    return app.Run(hInstance, nCmdShow);
}
```

**Console Entry Point (`src/cli/main_cli.cpp` — `/SUBSYSTEM:CONSOLE`):**
```cpp
#include "netspeed/cli/CommandCenter.h"

int wmain(int argc, wchar_t* argv[]) {
    netspeed::cli::CommandCenter cli;
    return cli.Run(argc, argv);
}
```

- Linking with `/SUBSYSTEM:WINDOWS` (`-mwindows` on MinGW) tells Windows **not** to create or attach a black console window when double-clicking `NetSpeedTaskbar.exe`.
- Keeping both entry points under 10 lines ensures all real logic lives inside testable classes (`AppController` and `CommandCenter`) rather than global variables in `main`.

---

## Pitfalls & "Why Not the Naive Way?"

| Pitfall | What Goes Wrong | How This Codebase Prevents It |
| :--- | :--- | :--- |
| **Forgetting `NOMINMAX`** | `std::clamp` / `std::max` fail to compile with cryptic macro errors because `<windows.h>` defines `#define max(a,b)`. | `Platform.h` defines `NOMINMAX` before `<windows.h>`. |
| **Calling `*A` ANSI Win32 APIs** | Non-ASCII adapter descriptions or paths corrupt on non-English Windows locales. | Build defines `UNICODE` and `_UNICODE`; code exclusively calls explicit `*W` APIs. |
| **Spawning a Telemetry Thread** | Adds mutex locks, cross-thread UI invalidation races, and ~1 MB extra thread stack RAM for a `< 1 ms` `GetIfTable2` call. | Single-threaded Win32 message loop + 1 Hz `WM_TIMER` eliminates synchronization bugs entirely. |

---

## Hands-On Exercises

1. **Test `NOMINMAX`**: Temporarily comment out `#define NOMINMAX` in `include/netspeed/core/Platform.h` and observe which exact lines in `TaskbarDocker.cpp` or `ConfigManager.cpp` fail to compile—then restore it.
2. **Trace Static vs. Dynamic Dependencies**: Inspect `CMakeLists.txt` lines 36–44. Why are only `iphlpapi`, `dwmapi`, `user32`, `gdi32`, and `advapi32` linked? Map each library to one Win32 API call in the codebase.
3. **Add a Constant Safely**: Trace how `constants::kBaseWidgetWidthPx` flows from `Constants.h` → `Types.h` → `TaskbarDocker::ComputeScaledSize`.
