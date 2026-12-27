# NetSpeedTaskbar — Technical Module & Testing Reference

Engineering reference for the implemented C++17 modules, runtime architecture, Win32 packaging, and 377-assertion test suite across 10 suites (`v1.6.0`).
For the original design specification, ERD, and Architecture Decision Records, see [NetSpeedTaskbar — Software Architecture & Design Document (SADD).md](NetSpeedTaskbar%20%E2%80%94%20Software%20Architecture%20%26%20Design%20Document%20%28SADD%29.md).

---

## 1. Runtime Architecture & Event Flow

NetSpeedTaskbar runs its Win32 UI and 1 Hz throughput polling on a **single Win32 UI thread** with **zero external runtime dependencies** (spawning one low-priority background reverse-DNS worker thread strictly on-demand while Window mode's Network Activity Monitor is active), pairing the visible widget window with a hidden top-level sentinel window so shell and power broadcasts are never missed when docked as a `WS_CHILD`.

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
    Poll --> Activity["On-Demand NetworkActivityMonitor::Poll<br/>(Window Mode Network Tab Only + HostLookupStore)"]
    Activity --> Sync["TaskbarDocker::SyncPosition<br/>(Change-Only SWP_NOACTIVATE)"]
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

### `NetworkActivityMonitor` (`include/netspeed/telemetry/NetworkActivityMonitor.h`)
- **On-Demand Standard-User Socket Enumeration**:
  - Polled by `AppController` **only** while the dashboard is open in `DashboardMode::AppWindow` on `DashboardTab::Network` (zero steady-state overhead when closed or in Flyout mode).
  - Enumerates active TCP IPv4/IPv6 (`GetExtendedTcpTable` with `TCP_TABLE_OWNER_PID_ALL`) and UDP IPv4/IPv6 (`GetExtendedUdpTable` with `UDP_TABLE_OWNER_PID_ALL`) sockets into a reusable `tableScratch_` buffer.
- **Process Classification & Direction Inference**:
  - Resolves owning `.exe` names via `OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION)` + `QueryFullProcessImageNameW` (cached by PID) and detects visible top-level windows via `EnumWindows` to classify every socket as `Browser` (`Web`), `App`, or `Background` (`BG`).
  - Infers `Outbound` vs. `Inbound` direction via `InferDirection(localPort, remotePort, tcpState)` and tags common ports (`HTTPS`, `HTTP`, `QUIC`, `DNS`, `SSH`, etc.) via `FormatPortTag`.
- **Zero-Wire Local DNS & Async Reverse DNS**:
  - Dynamically loads `dnsapi.dll` (`DnsGetCacheDataTable` + `DnsQuery_W(..., DNS_QUERY_NO_WIRE_QUERY)`) to harvest exact OS-cached A/AAAA domain mappings without emitting network packets.
  - Feeds newly discovered foreground browser tabs (matched by browser `.exe` name to support Chromium's multi-process Network Service architecture) and a low-priority background `getnameinfo` worker thread (`ws2_32`) directly into `HostLookupStore`.

### `HostLookupStore` (`include/netspeed/telemetry/HostLookupStore.h`)
- **Thread-Safe Persistent IP-to-Website Lookup Table**:
  - Stores up to `500` LRU-pruned entries (30-day TTL) in escaped UTF-8 TSV at `%LOCALAPPDATA%\NetSpeedTaskbar\host_lookup.tsv` (throttled 10 s saves via `SaveIfDirty()` plus final flush on `Shutdown()`). Accepts an optional custom path in its constructor for isolated unit tests.
- **4-Tier Resolution Priority (`Resolve`)**:
  1. **Exact Local DNS** (`HostSource::LocalDns`) — highest confidence domain from Windows' DNS cache.
  2. **Learned Foreground Browser Tab** (`HostSource::BrowserTab`) — extracts site names via `ExtractSiteLabelFromBrowserTitle` (stripping browser suffixes such as `- Google Chrome`, `- Personal - Microsoft Edge`, `— Mozilla Firefox`, etc.) and sets `isSharedCdn = true` once an IP accumulates `>= 3` distinct site labels so shared anycast IPs never misattribute unrelated domains.
  3. **Cleaned PTR Hostname / CIDR Provider** (`HostSource::ReverseDns`) — `CleanReverseDnsHostname` + `InferProviderFromIp` map infrastructure hostnames and well-known IPv4 CIDRs to readable labels (`github.com`, `Google (1e100.net)`, `Cloudflare CDN`, `AWS CloudFront`, `AWS Cloud`, `Akamai CDN`, `Microsoft / Azure`, `Meta / Facebook`, `Fastly CDN`, `Discord / Cloudflare`).
  4. **Raw IP Fallback** — returns the original IP string if no signal is available.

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
- **Typography & Layout (`SpeedVisibility`)**:
  - 9 pt `Segoe UI` Semibold with `ANTIALIASED_QUALITY` greyscale anti-aliasing composited via Porter-Duff source-over math.
  - Two-column `ComputeRowLayout(..., SpeedVisibility)` + `SplitSpeedRow` keeps `↓` / `↑` arrows stationary on the left in theme-tuned accent colours while speed values right-align cleanly, and vertically centers the active row when configured to `SpeedVisibility::DownloadOnly` or `SpeedVisibility::UploadOnly`.
- **Appearance & Theme**:
  - Reads `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize\SystemUsesLightTheme` for Light/Dark palettes.
  - Applies Windows 11 `DWMWA_WINDOW_CORNER_PREFERENCE` (`33` → `DWMWCP_ROUND`) and `DWMWA_USE_IMMERSIVE_DARK_MODE` (`20`) in Floating mode.

### `FlyoutMenu` (`include/netspeed/ui/FlyoutMenu.h`) & `TodoStore` (`include/netspeed/todo/TodoStore.h`)
- **Dual-Mode Win32 + DWM Dashboard (`Flyout` ↔ `AppWindow`)**:
  - **Minimalist Widget Flyout (`DashboardMode::Flyout`)**: Compact borderless popup (`WS_POPUP | WS_CLIPCHILDREN`, `WS_EX_TOOLWINDOW | WS_EX_TOPMOST`, `304×336` @ 96 DPI, `WA_INACTIVE` auto-dismiss) displaying only the Header (`NetSpeedTaskbar`, uptime, `↗ Window`), two top tabs (`Network` | `To-Do`), live Network cards + full-height 60 s graph, and a clean read/toggle-only To-Do checklist (no Settings tab, no extra Network/To-Do buttons, no global Exit button; switching from Window Settings → Flyout falls back cleanly to Network).
  - **Resizable Sidebar Application Window (`DashboardMode::AppWindow`)**: Native `WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN` (`WS_EX_APPWINDOW`, `700×540` default / `520×440` min via `WM_GETMINMAXINFO`, taskbar & Alt+Tab presence, native app icon via `WM_SETICON`, persistent bounds on `WM_EXITSIZEMOVE`/`WM_CLOSE`, and `WM_CLOSE` hide-without-quit) with a `176 px` left navigation sidebar holding top workspace tabs (`Network`, `To-Do (N)`), contextual expandable **`▾ To-Do Options`** (`+ Add Task`, `Clear Done`), and a bottom-pinned utility group (`Settings`, `↙ Flyout`, `Exit`).
  - Cleanly recreates the host `HWND` in `CreateHostWindow(DashboardMode)` on mode transitions (`ToggleDashboardMode` or context menu `IDM_DASHBOARD_FLYOUT` / `IDM_DASHBOARD_APPWINDOW`), sharing live state, painting, hit-testing, and persisted `LastActiveTab`.
- **Network Tab (with Live Activity Monitor in Window Mode)**: Shares `cli::DashboardStats` (60-sample rolling ring) with `netspeed-ctl` to display live Download/Upload cards and a dual-series 60-second GDI polyline graph. In **App Window** mode, renders a scrollable **Network Activity** card below the graph with **`By App` | `Conns`** view pills and **`All` | `Web` | `BG`** filter pills (`WM_MOUSEWHEEL` scrollable).
- **To-Do Tab**: In **App Window** mode, displays an always-visible single-line native Win32 `EDIT` control (`ES_AUTOHSCROLL`, 1,024-char limit, themed via `WM_CTLCOLOREDIT`, subclassed by `EditSubclassProc`) + green **`✔`** button above the checklist, keeping focus on `Enter` for rapid multi-task entry while `SyncEditControlVisibility()` skips redundant `SetWindowPos`/`WM_SETFONT` calls on 1 Hz ticks to eliminate typing flicker. Backed by `TodoStore` (`%LOCALAPPDATA%\NetSpeedTaskbar\todos.tsv` escaped UTF-8 TSV) with top-insertion, scrollable checkbox rows, strikethrough completed items, hover delete (`×`), and **Clear Done**.
- **Settings Tab *(Window Mode Only)***: Dedicated preference cards for **Widget Placement** (`Docked` | `Floating`), **Speed Units** (`Bytes/s` | `Bits/s`), **Widget Speed Display** (`Both` | `↓ Download` | `↑ Upload`), and **Session Telemetry & IP Lookup Table** (`Clear Stats` | `Clear IP Cache`).
- **Pure Testable Helpers**: `ComputeAnchorPosition`, `ComputeAppWindowRect`, `ComputeLayout`, `ComputeTodoRows`, and `HitTest`, plus `WasJustDismissed()` Flyout click-toggle debounce.

### `ConfigManager` (`include/netspeed/config/ConfigManager.h`)
- **RAII & Isolation**: Wraps all `HKEY` handles in `RegKeyGuard` and accepts an optional Registry key override in its constructor (defaulting to `HKCU\Software\NetSpeedTaskbar`) for isolated unit testing.
- **Validation & Persistence**:
  - `Sanitize()` clamps `refreshIntervalMs` to `[250, 5000]`, clamps `appWindowWidth` to `[520, 2400]` (default `700`) and `appWindowHeight` to `[440, 1600]` (default `540`), and normalizes invalid enum values (`DisplayMode`, `SpeedUnit`, `SpeedVisibility`, `LastActiveTab` `0–2`, `DashboardMode`) while preserving signed negative multi-monitor coordinates via `int32_t` ↔ `DWORD` conversion.
  - `Equals()` enables diff-checked saves; `ResetToDefaults()` restores default preferences.
  - Contains zero `CurrentVersion\Run` startup registration code; boot launch is left to the user via `shell:startup` or Task Scheduler.

### `AppController` (`include/netspeed/app/AppController.h`)
- **Broadcast, Mode-Switch & Crash Resilience**:
  - Owns both `sentinelHwnd_` (invisible top-level `WS_POPUP`) and `windowState_.hwnd`.
  - Classifies `WM_DESTROY` into three states via `ClassifyWidgetDestroy(userRequestedExit, recreatingWidget)` (`WidgetDestroyAction::ExitApp`, `IgnoreForRecreate`, `RecoverExplorer`): cleanly shuts down on user exit (`IDM_EXIT`, `WM_CLOSE`, `WM_ENDSESSION`), ignores intentional mode-switch teardown, and survives `explorer.exe` crashes by recreating/re-docking via `TaskbarCreated` + 2-second fallback timer.
  - `RecreateWidgetWindowForMode()` destroys and recreates a fresh hidden widget `HWND` on **Floating ↔ Docked** transitions so Win32/DWM initializes a clean layered redirection surface (preventing blank docked containers caused by reparenting an already-composited top-level `WS_EX_LAYERED` window into `Shell_TrayWnd`), while `ReanchorFlyout()` smoothly moves an open Flyout Dashboard to the widget's new rect.
  - Handles `WM_POWERBROADCAST` (resets `TelemetryEngine`), `WM_QUERYENDSESSION`/`WM_ENDSESSION`, `WM_DPICHANGED`, `WM_DISPLAYCHANGE`, `WM_SETTINGCHANGE`, `WM_RBUTTONUP`, keyboard `WM_CONTEXTMENU`, and Floating-mode `WM_LBUTTONDOWN` drag + `WM_EXITSIZEMOVE` save.
  - Coordinates on-demand `networkMonitor_.Poll()` strictly while `AppWindow` + `Network` tab is visible, handles `FlyoutAction::ClearHostCache` and `IDM_VIS_BOTH`/`IDM_VIS_DOWNLOAD`/`IDM_VIS_UPLOAD`, and shuts down the background rDNS worker cleanly on exit.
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
| `resources/resource.h` | Shared version numbers (auto-synced from `package.json`, currently `1.6.0.0`), `IDI_APP_ICON` (`101`), `CompanyName`, `ProductName`, `LegalCopyright`, `Comments`, and context-menu command IDs (`IDM_*`, including `IDM_DASHBOARD_FLYOUT`, `IDM_DASHBOARD_APPWINDOW`, `IDM_VIS_BOTH`, `IDM_VIS_DOWNLOAD`, & `IDM_VIS_UPLOAD`). |
| `resources/NetSpeedTaskbar.ico` | 7-size multi-resolution Windows 11 rounded-square app icon (`16`, `24`, `32`, `48`, `64`, `128`, `256` px, PNG-in-ICO). |
| `resources/NetSpeedTaskbar.manifest` | Declares `asInvoker` UAC execution level, Windows 10/11 OS compatibility GUID, and `PerMonitorV2` DPI awareness. |
| `resources/NetSpeedTaskbar.rc` | Embeds `NetSpeedTaskbar.ico` (`IDI_APP_ICON`), `NetSpeedTaskbar.manifest` (`1 24`), and full `VS_VERSION_INFO` into `NetSpeedTaskbar.exe` (with automatic `VS_FF_DEBUG` in debug builds). |
| `resources/netspeed-ctl.rc` | Embeds `NetSpeedTaskbar.ico` (`IDI_APP_ICON`) and full `VS_VERSION_INFO` into `netspeed-ctl.exe`. |

---

## 4. Testing Architecture (`tests/`)

Zero-dependency C++17 test runner (`build\vX.Y.Z\netspeed_tests.exe`, also registered via CTest as `NetSpeedUnitTests`) executing **377 assertions** across 10 focused suites:

| Suite File | Assertions | Coverage Highlights |
| :--- | :---: | :--- |
| `tests/test_telemetry.cpp` | 50 | Adapter filtering (physical, NDIS filter, loopback, VPN tunnel, down, virtual), clamped rates, multi-NIC per-LUID join/disconnect/sleep/reset state machine, speed formatting & rounding promotion, live `GetIfTable2` smoke test. |
| `tests/test_host_lookup.cpp` | 29 | Browser window-title site extraction (Chrome, Edge profile suffixes, Firefox, Brave, Arc), 4-tier priority resolution (Local DNS > Browser Tab > Cleaned PTR/Provider > Raw IP), shared-CDN collision protection (`>= 3` distinct sites), CIDR provider inference, TSV save/load round-trip, `Clear()`, and LRU eviction. |
| `tests/test_network_activity.cpp` | 26 | Process categorization (`Browser`, `App`, `Background`), `Outbound`/`Inbound` direction inference, loopback/unspecified IP filtering, protocol/port tag formatting, `All`/`Web`/`BG` filtering, per-app aggregation & top-host deduplication, and live `GetExtendedTcpTable`/`GetExtendedUdpTable` smoke test. |
| `tests/test_cli.cpp` | 40 | `DashboardStats` ring wrap-around/peaks/totals/reset, `SparklineRenderer` Unicode/ASCII scaling & full-frame assertions, CLI flag & interactive command parsing, JSON snapshot formatting. |
| `tests/test_taskbar.cpp` | 42 | DPI scaling (`96`–`192`), bottom/top/vertical/thin/negative-coordinate/empty-tray docked geometry, floating work-area clamping, change detection, ADR-001 fallback, read-only `Shell_TrayWnd` smoke check. |
| `tests/test_renderer.cpp` | 44 | Light/Dark palette invariants, DPI font heights, two-column & single-row centered `SpeedVisibility` (`Both`/`DownloadOnly`/`UploadOnly`) layout & text splitting, real 32-bit DIB pixel tests, back-buffer reuse, and `RenderArgbSurface` verifying Docked `alpha = 1` full-container clickability & text alpha. |
| `tests/test_flyout.cpp` | 71 | DPI scaling, bottom/top monitor work-area anchor clamping, `ComputeAppWindowRect` centering/min-size (`520×440`)/work-area clamping, minimalist Flyout layout (no Settings/Exit/To-Do buttons), Window Sidebar (`Network`, `To-Do`, expandable `To-Do Options`, bottom-pinned `Settings`/`↙ Flyout`/`Exit`), direct always-visible To-Do input, Settings tab (`SpeedVisibility` & `Clear IP Cache`), Network Activity card (`By App`/`Conns`, `All`/`Web`/`BG`), Light/Dark palettes, and 32-bit DIB rendering across modes. |
| `tests/test_todo.cpp` | 21 | Whitespace trimming, empty rejection, top-insertion ordering, 300-char long-text & escaped-character serialization, disk save/load round-trip, toggle, delete, and `ClearCompleted`. |
| `tests/test_config.cpp` | 28 | `Sanitize` clamping/enum normalization (`SpeedVisibility`, `LastActiveTab` `0–2`, `DashboardMode`, `AppWindowWidth/Height` `520–2400`/`440–1600`) & negative coordinates, `Equals` diff detection, isolated PID-scoped HKCU round-trip tests with RAII `RegDeleteTreeW` cleanup. |
| `tests/test_app.cpp` | 26 | `ReduceCommand` transitions & no-ops (including `IDM_DASHBOARD_*` and `IDM_VIS_*`), `ResolveEffectiveMode`, `ShouldExitOnWidgetDestroy`, `ClassifyWidgetDestroy` (exit vs. mode-switch recreate vs. explorer recovery), and live Win32 single-instance named-mutex mutual exclusion. |
