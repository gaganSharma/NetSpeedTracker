# Chapter 5: In-App Flyout Dashboard UI

> **Previous**: [Chapter 4: GDI Double-Buffered Rendering & DWM](04-gdi-rendering-and-dwm.md) · **Next**: [Chapter 6: Registry Persistence & App Lifecycle](06-registry-config-and-lifecycle.md)

## Learning Objectives
- Build a modern, Windows 11-style custom owner-drawn popup panel using pure Win32 GDI + DWM (zero UI framework bloat).
- Implement hoverable custom buttons with `TrackMouseEvent(TME_LEAVE)` and a pure `HitTest` function.
- Draw a live dual-series 60-second sparkline graph with Win32 `Polyline`.
- Solve two classic Win32 desktop UX problems: **popup toggle bounce** (`WasJustDismissed`) and **click-vs-drag on borderless floating windows** (`DragDetect`).

## Files Covered
- `include/netspeed/ui/FlyoutMenu.h`
- `src/ui/FlyoutMenu.cpp`
- `src/app/AppController.cpp` (`BuildFlyoutViewModel`, `ToggleFlyout`, `OnFlyoutAction`, `WM_LBUTTONDOWN`)
- `tests/test_flyout.cpp`

---

## Architecture & Mental Model

`FlyoutMenu` does **not** own telemetry or configuration directly—it receives a read-only `FlyoutViewModel` snapshot from `AppController` and emits high-level `FlyoutAction` events back through a callback (`std::function<void(FlyoutAction)>`). That keeps UI rendering 100% decoupled from application state!

```mermaid
sequenceDiagram
    participant User
    participant Widget as Widget HWND (AppController)
    participant Flyout as FlyoutMenu HWND

    User->>Widget: Left-Click
    Widget->>Flyout: ShowAnchored(widgetRect, BuildFlyoutViewModel())
    Flyout->>Flyout: ComputeAnchorPosition + SetForegroundWindow + PaintToDc
    loop Every 1 Hz WM_TIMER while visible
        Widget->>Flyout: UpdateState(BuildFlyoutViewModel())
        Flyout->>Flyout: InvalidateRect -> repaint cards & 60s Polyline graph
    end
    User->>Flyout: Click "bps" button
    Flyout->>Flyout: HitTest(x, y) == FlyoutAction::UnitBits
    Flyout->>Widget: onAction_(FlyoutAction::UnitBits)
    Widget->>Widget: OnCommand(IDM_UNIT_BITS) -> SaveConfigIfDirty()
    Widget->>Flyout: UpdateState(updated ViewModel)
    User->>Flyout: Click outside / press Esc
    Flyout->>Flyout: WM_ACTIVATE(WA_INACTIVE) -> Hide() + record lastHideTickMs_
```

---

## Annotated Code Walkthrough

### 1. Pure Layout & Hit-Testing (`ComputeLayout` & `HitTest`)

Instead of scattering magic pixel coordinates across both `WM_PAINT` and `WM_LBUTTONUP` (where button drawings and click targets inevitably drift out of sync!), `FlyoutMenu` computes **one single `FlyoutLayout` struct** containing every `RECT`:

```cpp
struct FlyoutLayout {
    RECT headerRect;
    RECT downloadCard;
    RECT uploadCard;
    RECT graphCard;
    RECT graphPlotRect;
    RECT modeDockedBtn;
    RECT modeFloatingBtn;
    RECT unitBytesBtn;
    RECT unitBitsBtn;
    RECT resetBtn;
    RECT exitBtn;
};
```

Both `PaintToDc()` and `HitTest(x, y, layout_)` consume that exact same `FlyoutLayout`:
```cpp
FlyoutAction FlyoutMenu::HitTest(int x, int y, const FlyoutLayout& layout) noexcept {
    if (PointInRect(x, y, layout.modeDockedBtn))   return FlyoutAction::ModeDocked;
    if (PointInRect(x, y, layout.modeFloatingBtn)) return FlyoutAction::ModeFloating;
    if (PointInRect(x, y, layout.unitBytesBtn))    return FlyoutAction::UnitBytes;
    if (PointInRect(x, y, layout.unitBitsBtn))     return FlyoutAction::UnitBits;
    if (PointInRect(x, y, layout.resetBtn))        return FlyoutAction::ResetStats;
    if (PointInRect(x, y, layout.exitBtn))         return FlyoutAction::Exit;
    return FlyoutAction::None;
}
```
Notice the bonus: because `FlyoutMenu` is a solid opaque window (no `LWA_COLORKEY` needed!), it uses crisp `CLEARTYPE_QUALITY` fonts (`CreateUiFont`) for razor-sharp UI labels and numbers inside the flyout!

### 2. Drawing the 60-Second Dual-Series Sparkline Graph (`DrawSparklineSeries`)

```cpp
void DrawSparklineSeries(HDC                        dc,
                         const RECT&                plotRect,
                         const std::vector<double>& samples,
                         double                     maxScale,
                         COLORREF                   lineColor,
                         int                        penWidth) {
    const int plotW = plotRect.right - plotRect.left;
    const int plotH = plotRect.bottom - plotRect.top;
    if (samples.size() < 2 || plotW <= 4 || plotH <= 4 || maxScale <= 0.0) {
        return;
    }

    const size_t       count = samples.size();
    std::vector<POINT> pts;
    pts.reserve(count);

    for (size_t i = 0; i < count; ++i) {
        const double val  = (std::isfinite(samples[i]) && samples[i] > 0.0) ? samples[i] : 0.0;
        const double norm = std::clamp(val / maxScale, 0.0, 1.0);
        const int    px   = plotRect.left +
                            static_cast<int>((static_cast<double>(i) / static_cast<double>(count - 1)) *
                                             static_cast<double>(plotW - 1));
        const int    py   = plotRect.bottom - 1 -
                            static_cast<int>(std::lround(norm * static_cast<double>(plotH - 2)));
        pts.push_back(POINT{px, py});
    }

    HPEN    pen    = CreatePen(PS_SOLID, penWidth, lineColor);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    Polyline(dc, pts.data(), static_cast<int>(pts.size()));
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}
```
- **Remember Win32 Y-axis inversion**: `y = 0` is at the **top** of the screen, so higher speeds map toward `plotRect.top` via `plotRect.bottom - 1 - scaledHeight`!
- Both Upload (1 px green) and Download (2 px cyan/blue, drawn second so it stays prominent) share the same `maxScale = max(allSamples, 1024.0)` so their relative heights are visually truthful.

### 3. Solving Hover Leave Events (`TrackMouseEvent`)

Win32 does **not** send `WM_MOUSELEAVE` by default! If a user hovers over `Exit` and swiftly moves the mouse outside the flyout window, `Exit` would stay stuck red unless you explicitly arm `TrackMouseEvent` once per enter:
```cpp
case WM_MOUSEMOVE: {
    if (!trackingMouse_) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize    = sizeof(tme);
        tme.dwFlags   = TME_LEAVE;
        tme.hwndTrack = hwnd;
        TrackMouseEvent(&tme);
        trackingMouse_ = true;
    }
    const int x = static_cast<short>(LOWORD(lParam));
    const int y = static_cast<short>(HIWORD(lParam));
    UpdateHover(x, y);
    return 0;
}
case WM_MOUSELEAVE:
    trackingMouse_ = false;
    UpdateHover(-1, -1);
    return 0;
```
Also note `static_cast<short>(LOWORD(lParam))` instead of plain `LOWORD(lParam)`: mouse coordinates can be negative during capture/drag on multi-monitor setups, so sign-extending via `short` (same as Win32 `GET_X_LPARAM` / `GET_Y_LPARAM`) is essential!

### 4. Two Classic Win32 UX Tricks (`WasJustDismissed` & `DragDetect`)

**Trick A — Click-Widget-to-Close Bounce (`FlyoutMenu::WasJustDismissed`):**
When the flyout is open and the user clicks the taskbar widget to close it:
1. Windows sends `WM_ACTIVATE(WA_INACTIVE)` to `FlyoutMenu`, which calls `Hide()` and stamps `lastHideTickMs_ = GetTickCount64()`.
2. A few milliseconds later, Windows sends `WM_LBUTTONUP` to the widget, which calls `ToggleFlyout()`.
3. Without a debounce check, `ToggleFlyout()` would see `IsVisible() == false` and **immediately reopen the flyout!**
Checking `if (flyoutMenu_.WasJustDismissed()) return;` (250 ms window) makes clicking the widget cleanly toggle open → close → open!

**Trick B — Click vs. Drag in Floating Mode (`AppController.cpp`):**
In Floating mode, left-click must do **two** things: dragging moves the pill, while a quick click opens the flyout!
```cpp
case WM_LBUTTONDOWN:
    if (!windowState_.isAttachedToTaskbar) {
        POINT pt{};
        GetCursorPos(&pt);
        if (DragDetect(hwnd, pt)) {
            flyoutMenu_.Hide();
            ReleaseCapture();
            SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        } else {
            ToggleFlyout();
        }
        return 0;
    }
    return 0;
```
Win32's built-in `DragDetect(hwnd, pt)` captures the mouse momentarily and watches whether the pointer moves beyond the user's system drag threshold (`SM_CXDRAG` / `SM_CYDRAG`) before releasing the button—returning `TRUE` for a drag and `FALSE` for a crisp click!

---

## Pitfalls & "Why Not the Naive Way?"

| Pitfall | What Goes Wrong | How `FlyoutMenu` Prevents It |
| :--- | :--- | :--- |
| **Hardcoding flyout above `widgetRect.top`** | On a top-docked taskbar, the flyout spawns off the top of the monitor (`y < 0`). | `ComputeAnchorPosition` flips to `widgetRect.bottom + gap` whenever `y < workArea.top + gap`, then clamps inside `workArea`. |
| **Using `WS_EX_NOACTIVATE` on the flyout** | Flyout never receives `WA_INACTIVE` or `Esc` key presses, so clicking outside won't dismiss it! | Calls `SetForegroundWindow(hwnd_)` on open so clicking anywhere outside immediately fires `WM_ACTIVATE(WA_INACTIVE)`. |
| **Duplicating stats logic for GUI vs. CLI** | Drift between taskbar flyout totals and `netspeed-ctl` totals. | Both link against `netspeed_core` and share the exact same `cli::DashboardStats` ring buffer class. |

---

## Upgrade Note (`v1.1.0`–`v1.1.1`): Tabbed To-Do Dashboard, Subclassed Native `EDIT` Input & Flyout Re-Anchoring

In `v1.1.0`, `FlyoutMenu` expanded from a single Network panel into a **2-tab dashboard (`Network` | `To-Do`)** backed by `TodoStore` (`include/netspeed/todo/TodoStore.h` / `src/todo/TodoStore.cpp`):
- **Persisted Last Active Tab**: Switching tabs updates `UserConfiguration::lastActiveTab` and saves `LastActiveTab` (`REG_DWORD`) to `HKCU\Software\NetSpeedTaskbar` so the next popup restores your active tab.
- **Native Long-Text Input**: Clicking **`Add+`** reveals a child Win32 `EDIT` control (`ES_AUTOHSCROLL`, 1,024-char limit) subclassed via `EditSubclassProc` so `Enter` commits the task to the **top** of `TodoStore` (same as clicking **`✔`**) and `Esc` cancels without closing the flyout. `WM_CTLCOLOREDIT` styles the textbox to match Dark/Light themes seamlessly.
- **Scrollable Checkbox List**: `ComputeTodoRows()` computes clipped row/checkbox/delete rects adjusted by `WM_MOUSEWHEEL`, rendering wrapped 2-line long task text and strikethrough fonts (`strikeFont_`) for completed items.
- **Smooth Re-Anchoring on Mode Switch (`v1.1.1`)**: Clicking **Docked** or **Floating** inside the flyout invokes `AppController::ReanchorFlyout()` after recreating the widget `HWND`, immediately re-anchoring the open flyout above the widget's new taskbar or floating coordinates instead of leaving it stranded at the old location.

## Hands-On Exercises

1. **Add a Pause Button**: Add `FlyoutAction::TogglePause` to `FlyoutMenu.h`, wire it into `ComputeLayout`, `HitTest`, `PaintToDc`, and `AppController::OnFlyoutAction`, and add a hit-test assertion in `tests/test_flyout.cpp`.
2. **Inspect Anchor Clamping**: Read `TestFlyoutScalingAndAnchor()` in `tests/test_flyout.cpp` and trace how `ComputeAnchorPosition` handles a widget parked at the far-right corner `(1830, 1038)`.
3. **Add Shaded Fill Under the Graph**: In `DrawSparklineSeries`, experiment with closing `pts` along `plotRect.bottom - 1` to see how GDI `Polygon` compares to `Polyline`.
