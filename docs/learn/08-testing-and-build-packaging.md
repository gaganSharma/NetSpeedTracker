# Chapter 8: Testing, Resources & Build Packaging

> **Previous**: [Chapter 7: CLI Command Center & ANSI TUI](07-cli-tui-and-ansi-dashboard.md) · **Back to Index**: [Learning Guide Index](README.md)

## Learning Objectives
- Learn how to unit-test a native Win32 C++ codebase with **zero external test frameworks** (377 assertions across 10 suites).
- Master the **Pure Functional Seam** and **Headless 32-bit DIB & ARGB Pixel Testing** patterns.
- Learn safe OS-level testing via injectable Registry subkeys, temporary TSV storage paths, and PID-scoped named mutexes.
- Understand Win32 application manifests (`PerMonitorV2`, `asInvoker`), multi-resolution `.ico` icons (`IDI_APP_ICON`), `VS_VERSION_INFO` resources (`.rc`), SemVer `package.json` versioned builds (`build/vX.Y.Z/`), `run_latest.bat`, static library layering (`ws2_32` + `iphlpapi` + `dwmapi`), and MSVC vs. MinGW/TDM-GCC packaging.

## Files Covered
- `tests/test_main.cpp` and `tests/test_*.cpp` (all 10 suites)
- `package.json`, `run_latest.bat`, `scripts/build_release.ps1`
- `resources/resource.h`, `resources/NetSpeedTaskbar.ico`, `resources/NetSpeedTaskbar.manifest`, `resources/NetSpeedTaskbar.rc`, `resources/netspeed-ctl.rc`
- `CMakeLists.txt`, `CMakePresets.json`, `Makefile`, `scripts/build_mingw.ps1`, `scripts/build_msvc.bat`

---

## Architecture & Mental Model

Notice how the build graph shares compiled modules cleanly without duplicating source files:

```mermaid
flowchart TD
    Core["netspeed_core (STATIC LIB)<br/>AppController, DashboardStats, ConfigManager,<br/>TodoStore, TaskbarDocker, TelemetryEngine,<br/>NetworkActivityMonitor, HostLookupStore,<br/>FlyoutMenu, WidgetRenderer<br/>(links iphlpapi, ws2_32, dwmapi, gdi32, user32, advapi32)"]
    CliCore["netspeed_cli_core (STATIC LIB)<br/>SparklineRenderer, ConsoleSession, CommandCenter"]
    Core --> Gui["NetSpeedTaskbar.exe<br/>(WIN32 GUI + NetSpeedTaskbar.rc)"]
    Core --> CliCore
    CliCore --> Cli["netspeed-ctl.exe<br/>(CONSOLE + netspeed-ctl.rc)"]
    CliCore --> Tests["netspeed_tests.exe<br/>(10 Test Suites, 377 Assertions)"]
```

---

## Annotated Code Walkthrough

### 1. Four Testing Patterns Used Across Our 377 Assertions

Win32 GUI apps are notoriously hard to unit test—unless you design clean **seams** into every module:

| Pattern | Example in This Codebase | Why It Works |
| :--- | :--- | :--- |
| **1. Pure Static Math & State Reducers** | `TelemetryEngine::ComputeClampedRate`, `NetworkActivityMonitor::ClassifyProcess` / `InferDirection`, `HostLookupStore::ExtractSiteLabelFromBrowserTitle` / `InferProviderFromIp`, `TaskbarDocker::ComputeDockedGeometry`, `AppController::ReduceCommand` / `ClassifyWidgetDestroy`, `FlyoutMenu::HitTest`, `CommandCenter::ParseCommand` | Zero OS side effects; runs identically on any Windows machine or headless CI server in microseconds. |
| **2. Pure Data Injection Seam** | `TelemetryEngine::IngestSample(tickMs, readings)`, `TodoStore` & `HostLookupStore` temp-file round-trips (`test_todo.cpp`, `test_host_lookup.cpp`) | Tests multi-NIC joins, disconnects, sleep spikes, counter resets, shared-CDN collision protection, LRU eviction, and UTF-8 TSV persistence deterministically without live traffic or touching user data! |
| **3. Real 32-Bit DIB & Premultiplied ARGB Pixel Verification** | `WidgetRenderer::PaintToDc` & `RenderArgbSurface` (`test_renderer.cpp`), `FlyoutMenu::PaintToDc` (`test_flyout.cpp`) | Allocates an in-memory 32-bit `CreateDIBSection`, runs the real GDI/ARGB renderer, and reads raw BGRA pixels to assert exact `alpha = 1` Docked hit-test corners, single-row `SpeedVisibility` centering, Floating borders, and non-background text ink across Flyout & Sidebar Window modes! |
| **4. PID-Scoped Isolated OS Resources** | `ConfigManager(L"Software\\NetSpeedTaskbar_UnitTest_" + pid)` + `TempRegistryTreeGuard` (`test_config.cpp`), `AppController(L"Local\\NetSpeedTaskbar_UnitTest_" + pid)` (`test_app.cpp`), `TempFileGuard` (`test_host_lookup.cpp`) | Tests real Windows Registry, filesystem, and named-mutex APIs without ever touching the user's real settings or conflicting with a running `NetSpeedTaskbar.exe`! |

**Inspecting Raw DIB Pixels (`tests/test_renderer.cpp`):**
```cpp
BITMAPINFO bmi{};
bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
bmi.bmiHeader.biWidth       = w;
bmi.bmiHeader.biHeight      = -h; // Negative height = top-down row order (row 0 at top!)
bmi.bmiHeader.biPlanes      = 1;
bmi.bmiHeader.biBitCount    = 32;
bmi.bmiHeader.biCompression = BI_RGB;

HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &rawBits, nullptr, 0);
```
And reading a pixel at `(x, y)`:
```cpp
COLORREF PixelAt(int x, int y) const noexcept {
    const uint32_t bgra = pixels[y * width + x];
    const BYTE b = static_cast<BYTE>(bgra & 0xFF);
    const BYTE g = static_cast<BYTE>((bgra >> 8) & 0xFF);
    const BYTE r = static_cast<BYTE>((bgra >> 16) & 0xFF);
    return RGB(r, g, b);
}
```
Notice two classic Win32 bitmap gotchas handled here:
1. **`biHeight = -h`**: Positive height in Win32 DIBs is *bottom-up* (row 0 is the bottom of the image!). Setting negative height makes memory layout intuitive top-down (`pixels[y * width + x]`).
2. **BGRA Byte Order**: 32-bit Win32 `BI_RGB` pixels store Blue in the lowest byte, then Green, then Red (`0x00RRGGBB` in little-endian `uint32_t`), whereas `RGB(r, g, b)` packs Red in the lowest byte!

### 2. Win32 Manifest, Multi-Resolution `.ico` & `VS_VERSION_INFO` Packaging (`resources/`)

**Multi-Resolution Windows App Icon (`resources/NetSpeedTaskbar.ico`):**
- Packs 7 standard sizes (`16`, `24`, `32`, `48`, `64`, `128`, `256` px, PNG-in-ICO with smooth Windows 11 rounded corners) so Windows selects the sharpest size automatically across File Explorer tiles, taskbar buttons, Alt+Tab, and small 16×16 window title bars.
- Embedded with the lowest icon resource ID (`IDI_APP_ICON = 101`) in both `NetSpeedTaskbar.rc` and `netspeed-ctl.rc` (Windows Explorer always picks the lowest-ID `RT_GROUP_ICON` as the executable's icon), and loaded via `LoadImageW(..., LR_SHARED)` for `WNDCLASSEXW::hIcon`/`hIconSm` and `WM_SETICON` (`ICON_BIG`/`ICON_SMALL`).

**Application Manifest (`resources/NetSpeedTaskbar.manifest`):**
- `<requestedExecutionLevel level="asInvoker" uiAccess="false" />`: Tells Windows UAC to launch as a normal standard user (no admin prompt).
- `<dpiAwareness>PerMonitorV2</dpiAwareness>`: Instructs Windows to deliver crisp unscaled coordinates and `WM_DPICHANGED` notifications per display rather than stretching a blurry 96-DPI bitmap!
- Embedded into `NetSpeedTaskbar.exe` via resource ID `1` and type `24` (`RT_MANIFEST`) inside `resources/NetSpeedTaskbar.rc`:
  ```rc
  1 24 "NetSpeedTaskbar.manifest"
  ```
  Note: On MSVC, we pass `/MANIFEST:NO` to the linker (`CMakeLists.txt` line 82 and `scripts/build_msvc.bat`) so `link.exe` doesn't try to emit a second colliding manifest alongside our `.rc` resource!

**`VS_VERSION_INFO` (`resources/resource.h`, `NetSpeedTaskbar.rc`, `netspeed-ctl.rc`):**
- Centralizes version macros (`VER_MAJOR`, `VER_MINOR`, `VER_PATCH`, `VER_BUILD`) and metadata (`CompanyName`, `ProductName`, `FileDescription`, `LegalCopyright`, `OriginalFilename`) in one header so Windows File Explorer → Properties → Details stays consistent across both `.exe` binaries.
- Uses `#if defined(_DEBUG) || !defined(NDEBUG)` to tag debug builds with `VS_FF_DEBUG` (`IsDebug: True`) and release builds with `0x0L` (`IsDebug: False`).

### 3. Cross-Toolchain Notes: MSVC vs. MinGW / TDM-GCC

| Aspect | MSVC (`cl.exe` / `rc.exe`) | MinGW / TDM-GCC (`g++` / `windres`) |
| :--- | :--- | :--- |
| **Static Zero-Dep Runtime** | `/MT` (Release) / `MSVC_RUNTIME_LIBRARY "MultiThreaded..."` | `-static-libgcc -static-libstdc++` |
| **Unicode Entry (`wWinMain`/`wmain`)** | Automatic with `/DUNICODE /D_UNICODE` | Requires explicit `-municode` flag |
| **GUI Subsystem** | `/link /SUBSYSTEM:WINDOWS /MANIFEST:NO` | `-mwindows` |
| **Strict Warnings** | `/W4 /permissive-` | `-Wall -Wextra -Wpedantic` |
| **Resource Defines** | `rc /DNDEBUG ...` | `windres -D NDEBUG ...` *(space after `-D`!)* |
| **Defender Heuristics** | Cleanest for local unsigned builds | Unsigned `-mwindows` + static MinGW runtime may require a local `build\` exclusion in Windows Security |

### 4. SemVer `package.json`, Versioned `build/vX.Y.Z/` Automation & `run_latest.bat` (`v1.6.0`)

`package.json` serves as the single source of truth for app metadata and SemVer version (`MAJOR.MINOR.PATCH`). Running `scripts/build_release.ps1`:
1. Reads (and optionally bumps via `-Bump patch|minor|major`) `version` in `package.json`.
2. Automatically syncs `VER_MAJOR`/`VER_MINOR`/`VER_PATCH`/`VER_FILEVERSION_STR` in `resources/resource.h` and `project(NetSpeedTaskbar VERSION ...)` in `CMakeLists.txt`.
3. Compiles all binaries directly into **`build/vX.Y.Z/`** and writes `build/vX.Y.Z/build-info.json` with git commit, timestamp, binary sizes, embedded `fileVersion`, and test status.

To launch the latest built version without updating paths or shortcuts after each release, **`run_latest.bat`** (referenced by `scripts.start` in `package.json`):
1. Reads `version` and `binaries.gui` from `package.json` via `$env:PKG_JSON` (safe with spaces or special characters in paths).
2. Resolves `build\v<version>\<gui>` (with automatic fallback to `build\v<version>\msvc\<gui>`).
3. Stops any already-running older instance via `taskkill /IM` so the single-instance mutex does not block the newer binary, then launches the latest executable cleanly detached via `start ""`.

---

## Pitfalls & "Why Not the Naive Way?"

| Pitfall | What Goes Wrong | How This Codebase Prevents It |
| :--- | :--- | :--- |
| **Writing unit tests against production `HKCU\Software\NetSpeedTaskbar`** | Running tests overwrites or deletes the developer's real app settings! | Injects a PID-scoped test subkey + RAII `TempRegistryTreeGuard` calling `RegDeleteTreeW`. |
| **Forgetting `/MANIFEST:NO` on MSVC with `.rc` manifest** | Linker fails with `CVTRES : fatal error CVT1100: duplicate resource type:MANIFEST`. | Both `CMakeLists.txt` and `scripts/build_msvc.bat` explicitly pass `/MANIFEST:NO`. |
| **Testing `netspeed_core` only via manual GUI clicking** | Easy to miss subtle DPI, rounding, or multi-monitor bugs. | 377 automated assertions across 10 suites run in `< 0.5 s` via `scripts\build_release.ps1 -RunTests` or `ctest`. |

---

## Hands-On Exercises

1. **Run the Full Suite & Inspect Output**: Execute `powershell -ExecutionPolicy Bypass -File scripts\build_release.ps1 -RunTests` and read the `[PASS]` lines for all 10 suites plus `build\v1.6.0\build-info.json`.
2. **Bump a Version Automatically**: Try `powershell -ExecutionPolicy Bypass -File scripts\build_release.ps1 -Bump patch -RunTests` (or inspect `scripts/build_release.ps1`) and see how `package.json`, `resources/resource.h`, `CMakeLists.txt`, and `build/vX.Y.Z/` stay synchronized automatically—then launch with `.\run_latest.bat`.
3. **Write Your First New Test**: Add a new test case to `tests/test_telemetry.cpp` verifying `TelemetryEngine::FormatSpeed(1.5 * 1024 * 1024 * 1024, SpeedUnit::BytesPerSec)` returns `L"1.5 GB/s"`, then rebuild and run `netspeed_tests.exe`!
