# Chapter 3: Taskbar Docking & HiDPI Geometry

> **Previous**: [Chapter 2: Kernel Telemetry Engine](02-kernel-telemetry-engine.md) · **Next**: [Chapter 4: GDI Double-Buffered Rendering & DWM](04-gdi-rendering-and-dwm.md)

## Learning Objectives
- Navigate Windows' live shell window tree (`Shell_TrayWnd` and `TrayNotifyWnd`).
- Master the strict MSDN ordering rules when switching a window between `WS_POPUP` (top-level) and `WS_CHILD` (embedded child) with `SetParent`.
- Learn safe dynamic Win32 API lookup (`GetProcAddress` + `std::memcpy`) for MinGW/MSVC portability.
- Understand Per-Monitor DPI scaling math, parent-relative vs. screen coordinates, negative multi-monitor coordinates, and focus-free `SetWindowPos(..., SWP_NOACTIVATE)`.

## Files Covered
- `include/netspeed/taskbar/TaskbarDocker.h`
- `src/taskbar/TaskbarDocker.cpp`
- `tests/test_taskbar.cpp`

---

## Architecture & Mental Model

Why does `NetSpeedTaskbar` use `WS_CHILD` parenting instead of a COM DeskBand or explorer.exe DLL injection (ADR-001)?
- **COM DeskBands (`IDeskBand2`)** were removed in Windows 11.
- **DLL Injection** into `explorer.exe` breaks across Windows updates and looks identical to malware to antivirus software.
- **`WS_CHILD` Parenting** stays 100% in user space inside our own process while visually embedding our window inside `Shell_TrayWnd` right beside `TrayNotifyWnd`—with an automatic **Floating Mode (`WS_POPUP`)** fallback if `Shell_TrayWnd` is unavailable.

```mermaid
flowchart TD
    Screen["Windows Desktop Screen Coords"] --> Shell["Shell_TrayWnd<br/>(Taskbar RECT: 0, 1032, 1920, 1080)"]
    Shell --> Tray["TrayNotifyWnd<br/>(System Tray RECT: 1720, 1032, 1920, 1080)"]
    Shell --> Widget["NetSpeedTaskbarWidgetWnd (WS_CHILD)<br/>Parent-Relative Coords:<br/>x = tray.left - width - gap - taskbar.left<br/>y = (taskbarHeight - height) / 2"]
```

---

## Annotated Code Walkthrough

### 1. Safe Dynamic Win32 API Resolution (`QueryWindowDpi`)

Windows 10 (1607+) introduced `GetDpiForWindow(HWND)` in `user32.dll`, but older MinGW import libraries (`libuser32.a`) may not export it at link time. Resolving it dynamically at runtime guarantees compatibility across TDM-GCC 10.3.0 and MSVC:

```cpp
int TaskbarDocker::QueryWindowDpi(HWND hwnd) noexcept {
    if (hwnd != nullptr && IsWindow(hwnd)) {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        HMODULE user32          = GetModuleHandleW(L"user32.dll");
        if (user32 != nullptr) {
            FARPROC proc = GetProcAddress(user32, "GetDpiForWindow");
            if (proc != nullptr) {
                GetDpiForWindowFn getDpi = nullptr;
                static_assert(sizeof(getDpi) == sizeof(proc), "Function pointer size mismatch");
                std::memcpy(&getDpi, &proc, sizeof(getDpi));
                const UINT dpi = getDpi(hwnd);
                if (dpi > 0) {
                    return static_cast<int>(dpi);
                }
            }
        }
    }
    return constants::kBaseDpi;
}
```

**Why `std::memcpy(&getDpi, &proc, sizeof(getDpi))` instead of `reinterpret_cast<GetDpiForWindowFn>(proc)`?**
Under GCC `-Wall -Wextra`, directly casting `FARPROC` (which is `INT_PTR (WINAPI*)()`) to a typed function pointer triggers `-Wcast-function-type`. Copying the pointer bytes with `std::memcpy` (protected by `static_assert`) compiles cleanly with **zero warnings** under both GCC and MSVC.

### 2. Pure Docked Geometry Math (`ComputeDockedGeometry`)

All layout geometry lives in a `static ... noexcept` helper that takes plain `RECT`s and an `int dpi`—making it 100% testable without touching a real taskbar!

```cpp
int ScaleByDpi(int baseValue, int dpi) noexcept {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    return (baseValue * effectiveDpi + (constants::kBaseDpi / 2)) / constants::kBaseDpi;
}
```
Notice the `+ (kBaseDpi / 2)` before integer division: that performs proper **round-to-nearest** scaling (matching Win32's `MulDiv`) instead of truncating downward! At 120 DPI (125%): `(88 * 120 + 48) / 96 = 110 px`.

Inside `ComputeDockedGeometry`:
```cpp
    const bool isHorizontal = (taskbarWidth >= taskbarHeight);
    if (isHorizontal) {
        const int maxH = std::max(taskbarHeight - 2, kMinWidgetExtent);
        const int maxW = std::max(taskbarWidth - 2 * gapPx, kMinWidgetExtent);
        result.height  = std::min(scaled.height, maxH);
        result.width   = std::min(scaled.width, maxW);

        const int anchorRight =
            IsRectNonEmpty(trayBounds) ? trayBounds.left : taskbarBounds.right;
        const int desiredScreenX = anchorRight - result.width - gapPx;
        const int minScreenX     = taskbarBounds.left + gapPx;
        const int maxScreenX     = std::max<int>(minScreenX, taskbarBounds.right - result.width - gapPx);
        const int screenX        = std::clamp(desiredScreenX, minScreenX, maxScreenX);
        const int screenY        = taskbarBounds.top + (taskbarHeight - result.height) / 2;

        result.x = screenX - taskbarBounds.left;
        result.y = screenY - taskbarBounds.top;
    }
```

**Three subtle details to notice here:**
1. **Screen → Parent-Relative Conversion**: `GetWindowRect` returns screen coordinates (which can even be **negative** when a monitor sits to the left of the primary display, e.g., `taskbarBounds.left = -1920`). Subtracting `taskbarBounds.left` and `taskbarBounds.top` converts cleanly into `Shell_TrayWnd`'s local child coordinates (`result.x = 1628`, `result.y = 6`)!
2. **`std::max<int>(...)`**: Win32's `RECT::right` has type `LONG` (`long int` on MinGW x64), while `minScreenX` is `int`. Explicitly specifying `<int>` avoids C++ template argument deduction failure (`deduced conflicting types 'int' and 'long int'`).
3. **Vertical Taskbars & Thin Taskbars**: When `taskbarHeight > taskbarWidth` (Windows 10 left/right taskbar), the `else` branch anchors the widget *above* `trayBounds.top` and clamps width to `taskbarWidth - 4`.

### 3. MSDN `SetParent` + `GWL_STYLE` & `WS_EX_LAYERED` Reset Rules

Microsoft's `SetParent` documentation warns of a critical ordering rule when changing a window between top-level (`WS_POPUP`) and child (`WS_CHILD`)—and on Windows 10/11 there is an equally important **DWM layered-surface rule**: if a visible window already has `WS_EX_LAYERED` (with an active `UpdateLayeredWindow` sprite), reparenting it across processes into `Shell_TrayWnd` without tearing down `WS_EX_LAYERED` leaves the layered sprite orphaned/blank!

**Attaching (`WS_POPUP` → `WS_CHILD` in `AttachToTaskbar`):**
```cpp
    // 1. Hide and clear WS_EX_LAYERED BEFORE cross-process SetParent so Win32/DWM tears down
    //    any existing top-level layered redirection sprite cleanly.
    if (IsWindowVisible(windowState.hwnd) != FALSE) {
        ShowWindow(windowState.hwnd, SW_HIDE);
    }
    LONG_PTR exStyle = GetWindowLongPtrW(windowState.hwnd, GWL_EXSTYLE);
    if ((exStyle & static_cast<LONG_PTR>(WS_EX_LAYERED)) != 0) {
        SetWindowLongPtrW(
            windowState.hwnd, GWL_EXSTYLE, exStyle & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
    }

    // 2. Switch WS_POPUP -> WS_CHILD BEFORE SetParent (MSDN rule)
    LONG_PTR style = GetWindowLongPtrW(windowState.hwnd, GWL_STYLE);
    style          = (style & ~static_cast<LONG_PTR>(WS_POPUP)) |
                     static_cast<LONG_PTR>(WS_CHILD | WS_CLIPSIBLINGS);
    SetWindowLongPtrW(windowState.hwnd, GWL_STYLE, style);

    // 3. Parent into Shell_TrayWnd and confirm attachment
    SetParent(windowState.hwnd, shellTray);
    if (GetParent(windowState.hwnd) != shellTray) {
        return false; // triggers ADR-001 Floating Mode fallback!
    }

    // 4. Re-apply WS_EX_LAYERED AFTER SetParent so UpdateLayeredWindow binds a fresh child sprite
    exStyle = GetWindowLongPtrW(windowState.hwnd, GWL_EXSTYLE);
    exStyle = (exStyle & ~static_cast<LONG_PTR>(WS_EX_TOPMOST)) |
              static_cast<LONG_PTR>(WS_EX_LAYERED | WS_EX_TOOLWINDOW);
    SetWindowLongPtrW(windowState.hwnd, GWL_EXSTYLE, exStyle);
```

**Detaching (`WS_CHILD` → `WS_POPUP` in `DetachToFloating`):**
```cpp
    // 1. Hide and strip WS_EX_LAYERED before detaching from Shell_TrayWnd
    if (IsWindowVisible(windowState.hwnd) != FALSE) {
        ShowWindow(windowState.hwnd, SW_HIDE);
    }
    LONG_PTR exStyle = GetWindowLongPtrW(windowState.hwnd, GWL_EXSTYLE);
    if ((exStyle & static_cast<LONG_PTR>(WS_EX_LAYERED)) != 0) {
        SetWindowLongPtrW(
            windowState.hwnd, GWL_EXSTYLE, exStyle & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
    }

    // 2. Detach from parent FIRST, then switch WS_CHILD -> WS_POPUP AFTER SetParent(nullptr)
    SetParent(windowState.hwnd, nullptr);
    LONG_PTR style = GetWindowLongPtrW(windowState.hwnd, GWL_STYLE);
    style          = (style & ~static_cast<LONG_PTR>(WS_CHILD | WS_CLIPSIBLINGS)) |
                     static_cast<LONG_PTR>(WS_POPUP);
    SetWindowLongPtrW(windowState.hwnd, GWL_STYLE, style);

    // 3. Re-apply WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST after becoming top-level
    exStyle = GetWindowLongPtrW(windowState.hwnd, GWL_EXSTYLE);
    exStyle |= static_cast<LONG_PTR>(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST);
    SetWindowLongPtrW(windowState.hwnd, GWL_EXSTYLE, exStyle);
```

- Always follow `SetWindowLongPtrW(GWL_STYLE/GWL_EXSTYLE)` with `SetWindowPos(..., SWP_FRAMECHANGED | SWP_NOACTIVATE)` so Windows flushes its cached window-style frame data immediately without stealing keyboard focus!
- On user-initiated **Floating ↔ Docked** toggles, `AppController::RecreateWidgetWindowForMode()` goes one step further (see [Chapter 6](06-registry-config-and-lifecycle.md#5-clean-hwnd-recreation-on-floating--docked-switches)) by creating a brand-new `HWND`, guaranteeing zero leftover DWM top-level attributes (`DWMWA_WINDOW_CORNER_PREFERENCE`).

### 4. Zero-Flicker `SyncPosition` & Stale-Parent Self-Healing

On every 1 Hz tick in Docked mode, `SyncPosition` runs two smart optimizations:
1. **Stale-Parent Self-Healing**: If `FindWindowW(L"Shell_TrayWnd", nullptr)` returns a new `HWND` different from `windowState.parentHwnd` (for example, `explorer.exe` restarted), `SyncPosition` immediately re-runs `AttachToTaskbar`.
2. **Change-Only `SetWindowPos`**: Calls `HasGeometryChanged(windowState, target)` first—if tray icons haven't shifted, it returns `true` without calling `SetWindowPos`, eliminating unnecessary taskbar redraws.

---

## Pitfalls & "Why Not the Naive Way?"

| Pitfall | What Goes Wrong | How `TaskbarDocker` Prevents It |
| :--- | :--- | :--- |
| **Calling `SetWindowPos` without `SWP_NOACTIVATE`** | Every time a tray icon appears, the widget steals focus from your active app or minimizes fullscreen games! | Every `SetWindowPos` call passes `SWP_NOACTIVATE`. |
| **Restoring raw saved `floatingPosX/Y`** | Unplugging a second monitor leaves the Floating pill stranded at `x = 2400` off-screen where you can never reach it. | `DetachToFloating` clamps coordinates into the nearest monitor's `MONITORINFO::rcWork` via `ComputeClampedFloatingPosition`. |
| **Wrong `SetParent` / `WS_CHILD` order** | Leaves stale Z-order/activation state, causing ghost taskbar buttons or broken mouse clicks. | Strictly changes style before `SetParent(shellTray)` and after `SetParent(nullptr)`, followed by `SWP_FRAMECHANGED`. |
| **Keeping `WS_EX_LAYERED` active across cross-process `SetParent`** | Reparenting a visible, `UpdateLayeredWindow`-backed top-level `WS_POPUP` into `Shell_TrayWnd` orphans its DWM layered sprite, leaving the docked taskbar container **completely blank**! | `TaskbarDocker` hides the window and strips `WS_EX_LAYERED` before `SetParent` (re-applying after), and `AppController::RecreateWidgetWindowForMode()` allocates a fresh `HWND` on every Floating ↔ Docked switch. |

---

## Hands-On Exercises

1. **Trace a 4K Monitor**: Calculate by hand what `ComputeDockedGeometry` returns for a 3840×2160 monitor at 144 DPI (150% scale) with a 72 px bottom taskbar and `trayBounds.left = 3500`, then compare your numbers against `tests/test_taskbar.cpp` lines 69–79!
2. **Add a Configurable Gap**: Notice `kBaseGapPx = 4` in `TaskbarDocker.cpp`. What happens to `result.x` on a 1920×1080 display at 96 DPI vs. 192 DPI if you increase `kBaseGapPx` to `8`?
3. **Inspect Multi-Monitor Math**: Trace `DockedGeometry_NegativeMonitorRelativeX` in `tests/test_taskbar.cpp` to verify why negative screen coordinates still produce a positive `result.x`.
