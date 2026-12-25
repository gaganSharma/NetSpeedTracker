# NetSpeedTaskbar — Technical Module & Testing Reference

Engineering reference for the implemented C++17 modules, runtime architecture, Win32 packaging, and 279-assertion test suite.
For the original design specification, ERD, and Architecture Decision Records, see [NetSpeedTaskbar — Software Architecture & Design Document (SADD).md](NetSpeedTaskbar%20%E2%80%94%20Software%20Architecture%20%26%20Design%20Document%20%28SADD%29.md).

---

## 1. Runtime Architecture & Event Flow

NetSpeedTaskbar runs strictly on a **single Win32 UI thread** with **zero external runtime dependencies**, pairing the visible widget window with a hidden top-level sentinel window so shell and power broadcasts are never missed when docked as a `WS_CHILD`.

```mermaid
flowchart TD
    Entry["wWinMain (src/main.cpp)"] --> App["AppController::Run"]
    App --> Mutex["AcquireSingleInstanceMutex<br/>(Local\\NetSpeedTaskbar_SingleInstance)"]
    App --> Cfg["ConfigManager::Load<br/>(HKCU\\Software\\NetSpeedTaskbar)"]
    App --> Sentinel["CreateSentinelWindow<br/>(Hidden Top-Level WS_POPUP)"]
    App --> Widget["CreateWidgetWindow<br/>(WS_EX_LAYERED | WS_EX_TOOLWINDOW)"]
    Widget --> Docker["TaskbarDocker::ApplyDisplayMode<br/>(WS_CHILD Docked or WS_POPUP Floating)"]
    Widget --> Renderer["WidgetRenderer::Initialize<br/>(DPI Font + 32-bit ARGB + DWM)"]

    Timer["WM_TIMER (1 Hz)"] --> Poll["TelemetryEngine::Update<br/>(GetIfTable2 + Per-LUID Deltas)"]
    Poll --> Sync["TaskbarDocker::SyncPosition<br/>(Change-Only SWP_NOACTIVATE)"]
    Sync --> Paint["RenderWidget -> UpdateLayeredWindow<br/>(Premultiplied ARGB, alpha=1 Docked)"]

    ModeSwitch["Floating <-> Docked Command"] --> RecreateMode["RecreateWidgetWindowForMode<br/>(Fresh HWND + ReanchorFlyout)"]
    Sentinel -->|"TaskbarCreated / 2s Recovery Timer"| Recover["RecreateWidgetAfterExplorerRestart"]
    Sentinel -->|"WM_POWERBROADCAST"| Reset["TelemetryEngine::Reset"]
    Sentinel -->|"WM_ENDSESSION"| Flush["SaveConfigIfDirty"]
```

---

## 2. Module Reference

### `TelemetryEngine` (`include/netspeed/telemetry/TelemetryEngine.h`)
- **Polling & Resource Safety**: Calls `GetIfTable2(&table)` wrapped in an RAII `MibTableGuard` that unconditionally invokes `FreeMibTable(table)`. API errors reset internal history cleanly to prevent false spikes on recovery.
- **Hardware NIC Filtering (`IsQualifyingAdapter`)**:
  - Requires `HardwareInterface != 0`, `FilterInterface == 0` (prevents NDIS lightweight filter double-counting), `OperStatus == IfOperStatusUp`, `Type != IF_TYPE_SOFTWARE_LOOPBACK`, `Type != IF_TYPE_TUNNEL`, and `AccessType != NET_IF_ACCESS_LOOPBACK`.
- **Zero-Allocation Per-LUID Delta Aggregation (`IngestSample`)**:
  - Reuses three member buffers (`prevReadings_`, `currReadings_`, `pollScratch_`) across ticks.
  - Matches adapters by `InterfaceLuid.Value`: newly connected NICs are baselined without spiking; disconnecting one NIC does not interrupt deltas on remaining NICs.
  - Clamps rates to `0.0` when `elapsedSec <= 0.0`, `elapsedSec > 5.0` (sleep/hibernation), or `currOctets < prevOctets` (counter reset).
- **Formatting (`FormatSpeed`, `FormatSnapshot`)**:
  - Guards `!std::isfinite` / negative inputs, supports IEC (`B/s`–`GB/s`, base `1024`) and SI (`bps`–`Gbps`, `× 8`, base `1000`), and promotes values whose rounded display reaches the next threshold (e.g., `1023.99 KB/s` → `1.0 MB/s`).

### `TaskbarDocker` (`include/netspeed/taskbar/TaskbarDocker.h`)
- **Geometry & DPI Math**:
  - `ComputeScaledSize(dpi)`: scales base `88×36 px` @ 96 DPI with 96 DPI fallback.
  - `ComputeDockedGeometry(taskbarBounds, trayBounds, dpi)`: computes parent-relative (`Shell_TrayWnd`) coordinates for bottom/top horizontal and left/right vertical taskbars, thin-taskbar height clamping, negative multi-monitor coordinates, and empty-`TrayNotifyWnd` fallback.
  - `ComputeClampedFloatingPosition(...)`: clamps Floating coordinates inside the nearest monitor's `rcWork`.
  - `HasGeometryChanged(...)`: prevents redundant `SetWindowPos` calls when the tray edge has not moved.
- **Parenting & Recovery**:
  - Follows MSDN `SetParent` / `GWL_STYLE` ordering (`WS_POPUP → WS_CHILD` before `SetParent(hwnd, shellTray)`; `SetParent(hwnd, nullptr)` before `WS_CHILD → WS_POPUP`), and defensively hides the window + strips `WS_EX_LAYERED` before `SetParent` and re-applies `WS_EX_LAYERED` after `SetParent` so Win32/DWM allocates a fresh redirection surface.
  - Falls back automatically to Floating Mode if `Shell_TrayWnd` cannot be resolved (ADR-001).
  - Dynamically resolves `GetDpiForWindow` from `user32.dll` (MinGW/MSVC portable) and self-heals stale parents during `SyncPosition()`.

### `WidgetRenderer` (`include/netspeed/ui/WidgetRenderer.h`)
- **32-Bit Premultiplied ARGB Layered Rendering**:
  - Renders into cached top-down 32-bit ARGB & greyscale glyph-mask DIBs (`EnsureArgbSurfaces`) and pushes frames via `UpdateLayeredWindow(..., ULW_ALPHA)`.
  - Uses `alpha = 1` (`kDockedHitTestAlpha`) on Docked background pixels so the surface remains visually invisible over Mica/Acrylic taskbars while making **100% of the taskbar container hit-testable/clickable**.
  - Also maintains a cached `PaintToDc` back-buffer & brush fallback for `WM_PAINT` and headless DIB tests, with deterministic teardown in `Shutdown()`.
- **Typography & Layout**:
  - 9 pt `Segoe UI` Semibold with `ANTIALIASED_QUALITY` greyscale anti-aliasing composited via Porter-Duff source-over math.
  - Two-column `ComputeRowLayout` + `SplitSpeedRow` keeps `↓` / `↑` arrows stationary on the left in theme-tuned accent colours while speed values right-align cleanly.
- **Appearance & Theme**:
  - Reads `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize\SystemUsesLightTheme` for Light/Dark palettes.
  - Applies Windows 11 `DWMWA_WINDOW_CORNER_PREFERENCE` (`33` → `DWMWCP_ROUND`) and `DWMWA_USE_IMMERSIVE_DARK_MODE` (`20`) in Floating mode.

### `FlyoutMenu` (`include/netspeed/ui/FlyoutMenu.h`) & `TodoStore` (`include/netspeed/todo/TodoStore.h`)
- **Dual-Mode Win32 + DWM Dashboard (`Flyout` ↔ `AppWindow`)**:
  - Hosts either a compact borderless anchored **Widget Flyout** (`WS_POPUP | WS_CLIPCHILDREN`, `WS_EX_TOOLWINDOW | WS_EX_TOPMOST`, `304×336` @ 96 DPI, `WA_INACTIVE` auto-dismiss) or a full resizable **Application Window** (`WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN`, `WS_EX_APPWINDOW`, `520×420` default / `340×360` min via `WM_GETMINMAXINFO`, taskbar & Alt+Tab presence, native app icon via `WM_SETICON`, persistent bounds on `WM_EXITSIZEMOVE`/`WM_CLOSE`, and `WM_CLOSE` hide-without-quit).
  - Cleanly recreates the host `HWND` in `CreateHostWindow(DashboardMode)` on mode transitions (`ToggleDashboardMode` header button **`↗ Window`** / **`↙ Flyout`** or context menu `IDM_DASHBOARD_FLYOUT` / `IDM_DASHBOARD_APPWINDOW`), sharing 100% of live state, painting, hit-testing, and persisted `LastActiveTab`.
- **Network Tab**: Shares `cli::DashboardStats` (60-sample rolling ring) with `netspeed-ctl` to display live Download/Upload cards and a responsive dual-series 60-second GDI polyline graph (flexes vertically as the App Window resizes) plus quick toggles.
- **To-Do Tab**: Includes an **`Add+`** button opening a subclassed native Win32 `EDIT` control (`ES_AUTOHSCROLL`, 1,024-char limit, themed via `WM_CTLCOLOREDIT`), **`Enter` / `✔`** top-insertion into `TodoStore` (`%LOCALAPPDATA%\NetSpeedTaskbar\todos.tsv` escaped UTF-8 TSV), scrollable checkbox list (`WM_MOUSEWHEEL`) filling available vertical height, strikethrough completed items, hover delete (`×`), and **Clear Done**.
- **Pure Testable Helpers**: `ComputeAnchorPosition`, `ComputeAppWindowRect`, `ComputeLayout`, `ComputeTodoRows`, and `HitTest`, plus `WasJustDismissed()` Flyout click-toggle debounce.

### `ConfigManager` (`include/netspeed/config/ConfigManager.h`)
- **RAII & Isolation**: Wraps all `HKEY` handles in `RegKeyGuard` and accepts an optional Registry key override in its constructor (defaulting to `HKCU\Software\NetSpeedTaskbar`) for isolated unit testing.
- **Validation & Persistence**:
  - `Sanitize()` clamps `refreshIntervalMs` to `[250, 5000]` and normalizes invalid enum values while preserving signed negative multi-monitor coordinates via `int32_t` ↔ `DWORD` conversion.
  - `Equals()` enables diff-checked saves; `ResetToDefaults()` restores default preferences.
  - Contains zero `CurrentVersion\Run` startup registration code; boot launch is left to the user via `shell:startup` or Task Scheduler.

### `AppController` (`include/netspeed/app/AppController.h`)
- **Broadcast, Mode-Switch & Crash Resilience**:
  - Owns both `sentinelHwnd_` (invisible top-level `WS_POPUP`) and `windowState_.hwnd`.
  - Classifies `WM_DESTROY` into three states via `ClassifyWidgetDestroy(userRequestedExit, recreatingWidget)` (`WidgetDestroyAction::ExitApp`, `IgnoreForRecreate`, `RecoverExplorer`): cleanly shuts down on user exit (`IDM_EXIT`, `WM_CLOSE`, `WM_ENDSESSION`), ignores intentional mode-switch teardown, and survives `explorer.exe` crashes by recreating/re-docking via `TaskbarCreated` + 2-second fallback timer.
  - `RecreateWidgetWindowForMode()` destroys and recreates a fresh hidden widget `HWND` on **Floating ↔ Docked** transitions so Win32/DWM initializes a clean layered redirection surface (preventing blank docked containers caused by reparenting an already-composited top-level `WS_EX_LAYERED` window into `Shell_TrayWnd`), while `ReanchorFlyout()` smoothly moves an open Flyout Dashboard to the widget's new rect.
  - Handles `WM_POWERBROADCAST` (resets `TelemetryEngine`), `WM_QUERYENDSESSION`/`WM_ENDSESSION`, `WM_DPICHANGED`, `WM_DISPLAYCHANGE`, `WM_SETTINGCHANGE`, `WM_RBUTTONUP`, keyboard `WM_CONTEXTMENU`, and Floating-mode `WM_LBUTTONDOWN` drag + `WM_EXITSIZEMOVE` save.
- **Pure Reducer**: `ReduceCommand(commandId, config)` and `ResolveEffectiveMode(windowState)` isolate state transitions from Win32 UI calls, and `SaveConfigIfDirty()` avoids redundant Registry writes.

### `netspeed::cli` (`include/netspeed/cli/*.h`)
- `DashboardStats`: 60-sample rolling ring buffer, session peaks, rolling averages, cumulative byte totals, `FormatByteTotal`, `FormatUptime`.
- `SparklineRenderer`: 8-level UTF-8 (`▁`–`█`) / ASCII (`.:-=+*#%`) sparklines and single-flush ANSI frame renderer.
- `ConsoleSession`: RAII VT100/UTF-8 alternate-screen console session with `SetConsoleCtrlHandler` cleanup and `WaitForSingleObject` key polling.
- `CommandCenter`: CLI argument parser, interactive command-bar parser, JSON snapshot formatter, mutex status probe, and single-threaded TUI event loop.

---

## 3. Win32 Resources & Packaging (`resources/`)

| File | Purpose |
| :--- | :--- |
| `resources/resource.h` | Shared version numbers (auto-synced from `package.json`, currently `1.2.1.0`), `IDI_APP_ICON` (`101`), `CompanyName`, `ProductName`, `LegalCopyright`, `Comments`, and context-menu command IDs (`IDM_*`, including `IDM_DASHBOARD_FLYOUT` & `IDM_DASHBOARD_APPWINDOW`). |
| `resources/NetSpeedTaskbar.ico` | 7-size multi-resolution Windows 11 rounded-square app icon (`16`, `24`, `32`, `48`, `64`, `128`, `256` px, PNG-in-ICO). |
| `resources/NetSpeedTaskbar.manifest` | Declares `asInvoker` UAC execution level, Windows 10/11 OS compatibility GUID, and `PerMonitorV2` DPI awareness. |
| `resources/NetSpeedTaskbar.rc` | Embeds `NetSpeedTaskbar.ico` (`IDI_APP_ICON`), `NetSpeedTaskbar.manifest` (`1 24`), and full `VS_VERSION_INFO` into `NetSpeedTaskbar.exe` (with automatic `VS_FF_DEBUG` in debug builds). |
| `resources/netspeed-ctl.rc` | Embeds `NetSpeedTaskbar.ico` (`IDI_APP_ICON`) and full `VS_VERSION_INFO` into `netspeed-ctl.exe`. |

---

## 4. Testing Architecture (`tests/`)

Zero-dependency C++17 test runner (`build\vX.Y.Z\netspeed_tests.exe`, also registered via CTest as `NetSpeedUnitTests`) executing **279 assertions** across 8 focused suites:

| Suite File | Assertions | Coverage Highlights |
| :--- | :---: | :--- |
| `tests/test_telemetry.cpp` | 50 | Adapter filtering (physical, NDIS filter, loopback, VPN tunnel, down, virtual), clamped rates, multi-NIC per-LUID join/disconnect/sleep/reset state machine, speed formatting & rounding promotion, live `GetIfTable2` smoke test. |
| `tests/test_cli.cpp` | 38 | `DashboardStats` ring wrap-around/peaks/totals/reset, `SparklineRenderer` Unicode/ASCII scaling & full-frame assertions, CLI flag & interactive command parsing, JSON snapshot formatting. |
| `tests/test_taskbar.cpp` | 40 | DPI scaling (`96`–`192`), bottom/top/vertical/thin/negative-coordinate/empty-tray docked geometry, floating work-area clamping, change detection, ADR-001 fallback, read-only `Shell_TrayWnd` smoke check. |
| `tests/test_renderer.cpp` | 40 | Light/Dark palette invariants, DPI font heights, two-column row layout & text splitting, real 32-bit DIB pixel tests, back-buffer reuse, and `RenderArgbSurface` verifying Docked `alpha = 1` full-container clickability & text alpha. |
| `tests/test_flyout.cpp` | 46 | DPI scaling, bottom/top monitor work-area anchor clamping, `ComputeAppWindowRect` centering/min-size/work-area clamping, responsive App Window graph & list expansion, Network & To-Do tab hit-testing (`↗ Window`/`↙ Flyout`, `Add+`, `✔`, checkbox toggle, delete), Light/Dark palettes, and 32-bit DIB rendering for Flyout & App Window modes. |
| `tests/test_todo.cpp` | 21 | Whitespace trimming, empty rejection, top-insertion ordering, 300-char long-text & escaped-character serialization, disk save/load round-trip, toggle, delete, and `ClearCompleted`. |
| `tests/test_config.cpp` | 22 | `Sanitize` clamping/enum normalization (`LastActiveTab`, `DashboardMode`, `AppWindowWidth/Height`) & negative coordinates, `Equals` diff detection, isolated PID-scoped HKCU round-trip tests with RAII `RegDeleteTreeW` cleanup. |
| `tests/test_app.cpp` | 22 | `ReduceCommand` transitions & no-ops (including `IDM_DASHBOARD_FLYOUT`/`IDM_DASHBOARD_APPWINDOW`), `ResolveEffectiveMode`, `ShouldExitOnWidgetDestroy`, `ClassifyWidgetDestroy` (exit vs. mode-switch recreate vs. explorer recovery), and live Win32 single-instance named-mutex mutual exclusion. |
