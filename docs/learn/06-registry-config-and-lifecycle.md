# Chapter 6: Registry Persistence & App Lifecycle

> **Previous**: [Chapter 5: In-App Flyout Dashboard UI](05-in-app-flyout-dashboard.md) · **Next**: [Chapter 7: CLI Command Center & ANSI TUI](07-cli-tui-and-ansi-dashboard.md)

## Learning Objectives
- Persist user settings safely in `HKCU` using RAII (`RegKeyGuard`), enum sanitization, and signed negative coordinate bit-casting (`int32_t` ↔ `DWORD`).
- Master the classic C++ Win32 pattern for binding a C `WndProc` callback to a C++ class instance (`WM_NCCREATE` + `GWLP_USERDATA`).
- Enforce single-instance execution using a named kernel mutex (`CreateMutexW` + `ERROR_ALREADY_EXISTS`).
- Understand the **Hidden Top-Level Sentinel Window** pattern that lets a `WS_CHILD` taskbar widget survive `explorer.exe` crashes and catch `TaskbarCreated`, `WM_POWERBROADCAST`, and `WM_ENDSESSION`.

## Files Covered
- `include/netspeed/config/ConfigManager.h` & `src/config/ConfigManager.cpp`
- `include/netspeed/app/AppController.h` & `src/app/AppController.cpp`
- `tests/test_config.cpp` & `tests/test_app.cpp`

---

## Architecture & Mental Model

Why does `AppController` create **two** windows at startup (`sentinelHwnd_` and `windowState_.hwnd`)?

```mermaid
flowchart TD
    OS["Windows OS Broadcasts:<br/>TaskbarCreated, WM_POWERBROADCAST,<br/>WM_DISPLAYCHANGE, WM_ENDSESSION"] --> Sentinel["sentinelHwnd_<br/>(Invisible Top-Level WS_POPUP)<br/>Never destroyed when explorer.exe crashes!"]
    Explorer["explorer.exe restarts<br/>destroys Shell_TrayWnd"] -->|"Kills child windows!"| Widget["windowState_.hwnd<br/>(Docked WS_CHILD)<br/>Receives WM_DESTROY"]
    Widget -->|"userRequestedExit_ == false"| KeepAlive["Do NOT call PostQuitMessage(0)!<br/>Start 2s kRecoveryTimerId on sentinelHwnd_"]
    Sentinel -->|"TaskbarCreated OR 2s Recovery Timer"| Recreate["RecreateWidgetAfterExplorerRestart()<br/>CreateWidgetWindow -> ApplyDisplayMode -> ShowWindow"]
```

---

## Annotated Code Walkthrough

### 1. Safe HKCU Persistence (`ConfigManager.cpp`)

**RAII Registry Handle (`RegKeyGuard`):**
```cpp
struct RegKeyGuard {
    HKEY key = nullptr;

    RegKeyGuard() = default;
    ~RegKeyGuard() {
        if (key != nullptr) {
            RegCloseKey(key);
        }
    }

    RegKeyGuard(const RegKeyGuard&) = delete;
    RegKeyGuard& operator=(const RegKeyGuard&) = delete;
};
```
Just like `MibTableGuard` in Chapter 2, `RegKeyGuard` guarantees `RegCloseKey` is never skipped on early error returns.

**Negative Multi-Monitor Coordinates & Sentinel Defaults in `REG_DWORD`:**
Windows Registry stores integer values as unsigned 32-bit `DWORD`s (`REG_DWORD`), yet a monitor positioned to the left of the primary display has negative X coordinates (e.g., `floatingPosX = -1280` or `appWindowX = -900`), and `kUnsetWindowCoord = INT32_MIN` signals "center the App Window on first open".
```cpp
// Writing:
static_cast<DWORD>(static_cast<int32_t>(clean.floatingPosX))

// Reading:
config.floatingPosX = static_cast<int>(static_cast<int32_t>(val));
```
Going through fixed-width `int32_t` explicitly preserves two's-complement bit patterns across write and read, so negative coordinates and `kUnsetWindowCoord` round-trip identically! `ConfigManager` also persists `SpeedVisibility` (`0` = Both, `1` = DownloadOnly, `2` = UploadOnly), `LastActiveTab` (`0` = Network, `1` = To-Do, `2` = Settings), `DashboardMode` (`Flyout` / `AppWindow`), and clamps `AppWindowWidth` (`[520, 2400]`, default `700`) and `AppWindowHeight` (`[440, 1600]`, default `540`) in `Sanitize()`.

**Why no `CurrentVersion\Run` code?**
By design, `ConfigManager` strictly reads/writes only `HKCU\Software\NetSpeedTaskbar` and never modifies Windows' `Run` keys; users opt into boot launch via `shell:startup` or Task Scheduler.

### 2. Bridging Win32 C Callbacks to a C++ `AppController` Instance

Win32's `WNDCLASSEXW::lpfnWndProc` expects a plain C function pointer (`LRESULT CALLBACK(HWND, UINT, WPARAM, LPARAM)`), which has no `this` pointer. Here is the canonical Win32 C++ trampoline used in both `AppController` and `FlyoutMenu`:

```cpp
// Pass `this` as the final lpParam argument of CreateWindowExW(..., this);

LRESULT CALLBACK AppController::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AppController* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* createStruct = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self               = static_cast<AppController*>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) {
            self->windowState_.hwnd = hwnd;
        }
    } else {
        self = reinterpret_cast<AppController*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
```
**Key detail**: `WM_NCCREATE` is one of the very first messages sent inside `CreateWindowExW`. Storing `this` into `GWLP_USERDATA` on `WM_NCCREATE` ensures every subsequent message (`WM_CREATE`, `WM_PAINT`, `WM_TIMER`, `WM_DESTROY`) routes straight into `this->HandleMessage(...)` with zero global singleton pointers!

### 3. Single-Instance Named Mutex (`AcquireSingleInstanceMutex`)

```cpp
bool AppController::AcquireSingleInstanceMutex() {
    if (singleInstanceMutex_ != nullptr) {
        return true;
    }
    singleInstanceMutex_ = CreateMutexW(nullptr, TRUE, mutexName_.c_str());
    if (!singleInstanceMutex_) {
        return false;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        ReleaseSingleInstanceMutex();
        return false;
    }
    return true;
}
```
- The `Local\` prefix scopes the mutex to the current user's logon session (so two different users logged into Fast User Switching can each run their own widget cleanly).
- Note a classic Win32 subtlety: when a mutex already exists, `CreateMutexW` STILL returns a valid non-null `HANDLE`—you **must** check `GetLastError() == ERROR_ALREADY_EXISTS`, and immediately close the duplicate handle before exiting!

### 4. Surviving `explorer.exe` Crashes & Intentional Mode Recreation (`WidgetDestroyAction` + `OnWidgetDestroy`)

A `WM_DESTROY` message on `windowState_.hwnd` can happen for **three** completely different reasons—so `AppController` classifies it with a pure, unit-testable helper:

```cpp
WidgetDestroyAction AppController::ClassifyWidgetDestroy(bool userRequestedExit,
                                                         bool recreatingWidget) noexcept {
    if (userRequestedExit) {
        return WidgetDestroyAction::ExitApp;
    }
    if (recreatingWidget) {
        return WidgetDestroyAction::IgnoreForRecreate;
    }
    return WidgetDestroyAction::RecoverExplorer;
}
```

Inside `OnWidgetDestroy()`:
```cpp
void AppController::OnWidgetDestroy() {
    StopTelemetryTimer();

    const WidgetDestroyAction action = ClassifyWidgetDestroy(userRequestedExit_, recreatingWidget_);
    if (action == WidgetDestroyAction::IgnoreForRecreate) {
        // Intentional Floating <-> Docked HWND swap: keep the app and open flyout alive!
        windowState_.hwnd                = nullptr;
        windowState_.parentHwnd          = nullptr;
        windowState_.isAttachedToTaskbar = false;
        return;
    }

    flyoutMenu_.Hide();

    if (action == WidgetDestroyAction::ExitApp) {
        // Clean user-requested shutdown (IDM_EXIT, WM_CLOSE, WM_ENDSESSION)
        StopRecoveryTimer();
        if (!windowState_.isAttachedToTaskbar) {
            taskbarDocker_.CaptureFloatingPosition(windowState_, config_);
        }
        SaveConfigIfDirty();
        flyoutMenu_.Shutdown();
        if (sentinelHwnd_ != nullptr && IsWindow(sentinelHwnd_)) {
            DestroyWindow(sentinelHwnd_);
            sentinelHwnd_ = nullptr;
        }
        PostQuitMessage(0);
        return;
    }

    // Unexpected child-window destruction (e.g., explorer.exe crash/restart):
    // stay alive via sentinelHwnd_ and recover automatically when Shell_TrayWnd returns.
    renderer_.Shutdown();
    windowState_.hwnd                = nullptr;
    windowState_.parentHwnd          = nullptr;
    windowState_.isAttachedToTaskbar = false;
    StartRecoveryTimer();
}
```

**Why `sentinelHwnd_` must be a top-level `WS_POPUP` (NOT `HWND_MESSAGE`):**
Windows' `HWND_BROADCAST` mechanism (used by `explorer.exe` to broadcast `RegisterWindowMessageW(L"TaskbarCreated")` and by the kernel for `WM_POWERBROADCAST`) **only delivers messages to top-level windows**, skipping both `WS_CHILD` windows and `HWND_MESSAGE` message-only windows! Creating `sentinelHwnd_` as a `0×0`, unshown `WS_POPUP` with `WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE` makes it completely invisible to the user and Alt+Tab while reliably catching every system broadcast.

### 5. Clean `HWND` Recreation on Floating ↔ Docked Switches

When switching from **Floating (`WS_POPUP | WS_EX_LAYERED`)** to **Docked (`WS_CHILD` inside `Shell_TrayWnd`)** at runtime, mutating the live `HWND` in-place leaves DWM with a stale top-level `UpdateLayeredWindow` redirection sprite and stale top-level DWM attributes (`DWMWA_WINDOW_CORNER_PREFERENCE = DWMWCP_ROUND`), causing the docked taskbar container to render **completely blank**.

`AppController::RecreateWidgetWindowForMode()` solves this permanently by running the exact same clean initialization path as fresh startup:
```cpp
bool AppController::RecreateWidgetWindowForMode() {
    if (userRequestedExit_ || instance_ == nullptr) {
        return false;
    }

    StopTelemetryTimer();
    if (windowState_.hwnd != nullptr && IsWindow(windowState_.hwnd)) {
        recreatingWidget_ = true;
        DestroyWindow(windowState_.hwnd); // OnWidgetDestroy sees IgnoreForRecreate
        recreatingWidget_ = false;
    }

    if (!CreateWidgetWindow(instance_)) {
        StartRecoveryTimer();
        return false;
    }

    taskbarDocker_.RefreshTaskbarGeometry(displayContext_);
    taskbarDocker_.ApplyDisplayMode(windowState_, displayContext_, config_);
    renderer_.UpdateAppearance(
        windowState_.hwnd, displayContext_.systemTheme, ResolveEffectiveMode(windowState_));
    RenderWidget();

    ShowWindow(windowState_.hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(windowState_.hwnd);
    StartTelemetryTimer();
    return true;
}
```
Notice how `recreatingWidget_` prevents `DestroyWindow` from triggering either app exit or explorer-crash recovery, and how `ApplyDisplayMode` attaches the brand-new hidden `HWND` *before* its very first `UpdateLayeredWindow` call!

### 6. Pure Command Reducer, On-Demand Activity Polling & Diff-Checked Saves (`ReduceCommand` & `SaveConfigIfDirty`)

By moving menu state transitions into `static CommandOutcome ReduceCommand(UINT commandId, model::UserConfiguration& config) noexcept`:
- Clicking `Docked` while already `Docked` (or `App Window` / `Download Only` while already active) returns `configChanged = false` (zero wasted Registry writes or repaints).
- `SaveConfigIfDirty()` compares `config_` against `lastSavedConfig_` via `ConfigManager::Equals()` so exiting or releasing a zero-movement drag skips touching the Registry altogether.
- `tests/test_app.cpp` verifies every transition (`IDM_MODE_*`, `IDM_UNIT_*`, `IDM_DASHBOARD_FLYOUT`, `IDM_DASHBOARD_APPWINDOW`, `IDM_VIS_BOTH`, `IDM_VIS_DOWNLOAD`, `IDM_VIS_UPLOAD`, `IDM_EXIT`) without opening a single popup menu!
- **On-Demand Activity Polling (`v1.5.0`–`v1.6.0`)**: Inside `OnTelemetryTick()`, `AppController` calls `networkMonitor_.Poll()` **strictly when** `flyoutMenu_.IsVisible() && config_.dashboardMode == DashboardMode::AppWindow && config_.lastActiveTab == DashboardTab::Network` (plus an immediate poll when opening or switching to that tab), ensuring zero socket-table enumeration overhead during normal taskbar operation. `OnFlyoutAction` routes `FlyoutAction::ClearHostCache` to `networkMonitor_.ClearLookupCache()`, and clean shutdown calls `networkMonitor_.Shutdown()` to flush `host_lookup.tsv` and join the reverse-DNS worker thread.

---

## Pitfalls & "Why Not the Naive Way?"

| Pitfall | What Goes Wrong | How `AppController` / `ConfigManager` Prevents It |
| :--- | :--- | :--- |
| **Unconditional `PostQuitMessage(0)` in `WM_DESTROY`** | Restarting `explorer.exe` (or recreating the widget on mode switch) silently kills `NetSpeedTaskbar.exe`. | Uses `ClassifyWidgetDestroy(userRequestedExit_, recreatingWidget_)` to separate exit, intentional mode recreation, and explorer recovery via `sentinelHwnd_`. |
| **Reparenting an already-composited Floating `HWND` into `Shell_TrayWnd`** | DWM fails to migrate the live top-level `UpdateLayeredWindow` sprite across processes, leaving a blank taskbar box. | `RecreateWidgetWindowForMode()` destroys and recreates a fresh hidden `HWND` so `SetParent` runs before the first `UpdateLayeredWindow` call. |
| **Forgetting `SetForegroundWindow` + `PostMessage(WM_NULL)` around `TrackPopupMenu`** | Clicking outside a taskbar popup menu fails to dismiss it (famous MSDN Q135788 bug!). | `OnContextMenu` calls `SetForegroundWindow(hwnd)` before `TrackPopupMenu` and `PostMessageW(hwnd, WM_NULL, 0, 0)` after. |
| **Ignoring `WM_POWERBROADCAST`** | First tick after laptop resume can compute a corrupted rate if counters reset during sleep. | `sentinelHwnd_` catches `PBT_APMSUSPEND` / `PBT_APMRESUMEAUTOMATIC` and resets `TelemetryEngine`. |

---

## Hands-On Exercises

1. **Test Explorer Crash Recovery Live**: While `NetSpeedTaskbar.exe` is docked in your taskbar, open Task Manager → restart **Windows Explorer** → watch `NetSpeedTaskbar` survive and automatically re-dock itself once the new taskbar loads!
2. **Trace `SaveConfigIfDirty`**: Follow what happens when you right-click → click **Bits/sec** twice in a row. How many times is `RegCreateKeyExW` called?
3. **Add a Refresh-Rate Menu Submenu**: Sketch how you would add `IDM_RATE_500MS` and `IDM_RATE_1000MS` to `resource.h`, `ReduceCommand`, `OnCommand` (restarting `SetTimer`), and `tests/test_app.cpp`.
