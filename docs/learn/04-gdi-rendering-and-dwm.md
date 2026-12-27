# Chapter 4: GDI Double-Buffered Rendering & DWM

> **Previous**: [Chapter 3: Taskbar Docking & HiDPI Geometry](03-taskbar-docking-and-dpi.md) · **Next**: [Chapter 5: In-App Flyout Dashboard UI](05-in-app-flyout-dashboard.md)

## Learning Objectives
- Understand Win32 GDI resource ownership (`SelectObject` save/restore and avoiding GDI object leaks).
- Learn why caching the off-screen back-buffer DC/bitmap and brushes eliminates per-second allocations and screen flicker.
- Master **ADR-002**: why `LWA_COLORKEY` (`RGB(1, 1, 1)`) + `ANTIALIASED_QUALITY` (greyscale) prevents ClearType colour fringes over translucent taskbars.
- Learn how to detect Windows Light/Dark themes and apply Windows 11 DWM attributes (`DWMWA_WINDOW_CORNER_PREFERENCE`, `DWMWA_USE_IMMERSIVE_DARK_MODE`).

## Files Covered
- `include/netspeed/ui/WidgetRenderer.h`
- `src/ui/WidgetRenderer.cpp`
- `tests/test_renderer.cpp`

---

## Architecture & Mental Model

```mermaid
flowchart LR
    Paint["WM_PAINT -> WidgetRenderer::Paint()"] --> ToDc["PaintToDc(targetDc, w, h, ...)"]
    ToDc --> Font["Ensure DPI Font<br/>(9pt Segoe UI Semibold,<br/>ANTIALIASED_QUALITY)"]
    Font --> Buffer["EnsureBackBuffer()<br/>Reuse cached memDC + HBITMAP<br/>(reallocate ONLY on resize)"]
    Buffer --> Brush["EnsureBrushes()<br/>Reuse cached bg/border HBRUSH<br/>(reallocate ONLY on color change)"]
    Brush --> Draw["1. FillRect (RGB(1,1,1) or surface)<br/>2. Optional 1px Floating FrameRect<br/>3. Two-Column DrawTextW (Arrow | Value)"]
    Draw --> Blit["Single BitBlt(targetDc, ..., SRCCOPY)<br/>Zero flicker!"]
```

---

## Annotated Code Walkthrough

### 1. Why `LWA_COLORKEY` + `ANTIALIASED_QUALITY` Beats ClearType (ADR-002)

When a `WS_EX_LAYERED` window uses `SetLayeredWindowAttributes(hwnd, RGB(1, 1, 1), 255, LWA_COLORKEY)`:
- Every pixel whose exact RGB value is `(1, 1, 1)` becomes **100% transparent**, revealing the live Windows 10/11 Mica or Acrylic taskbar behind it.
- Every other pixel is drawn opaque.

**What happens if you use `CLEARTYPE_QUALITY` fonts on a colour-keyed window?**
ClearType blends red, green, and blue sub-pixels with the background `(1, 1, 1)`, leaving ugly tinted halos around every letter because those slightly dark tinted pixels are *not* `(1, 1, 1)`, so Windows draws them opaque!

Switching to `ANTIALIASED_QUALITY` (greyscale anti-aliasing) in `CreateFontsForDpi` solves this cleanly:
```cpp
LOGFONTW lf{};
lf.lfHeight         = ComputeFontHeightPx(currentDpi_);
lf.lfWeight         = FW_SEMIBOLD;
lf.lfQuality        = ANTIALIASED_QUALITY;
lstrcpynW(lf.lfFaceName, L"Segoe UI", LF_FACESIZE);
font_ = CreateFontIndirectW(&lf);
```
And notice the **negative** height in `ComputeFontHeightPx`:
```cpp
int WidgetRenderer::ComputeFontHeightPx(int dpi) noexcept {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    return -((kBaseFontPointSize * effectiveDpi + 36) / 72);
}
```
In Win32 `LOGFONTW`, a **negative** `lfHeight` specifies the *character height* (em-height, matching standard typography point sizes: 9 pt @ 96 DPI = `-12 px`), whereas a positive `lfHeight` specifies the taller cell height including internal leading.

### 2. Zero Per-Tick GDI Allocations (`EnsureBackBuffer` & `DestroyBackBuffer`)

A classic beginner GDI mistake is calling `CreateCompatibleDC` + `CreateCompatibleBitmap` + `CreateSolidBrush` inside `WM_PAINT` on every tick—or worse, forgetting to `SelectObject` the old bitmap back before calling `DeleteObject(bmp)` (which silently leaks the bitmap in Windows' 10,000-handle per-process GDI table!).

Look at how `WidgetRenderer` manages the cached back-buffer cleanly:
```cpp
bool WidgetRenderer::EnsureBackBuffer(HDC targetDc, int width, int height) {
    if (backBufferDc_ != nullptr && backBufferBmp_ != nullptr &&
        backBufferWidth_ == width && backBufferHeight_ == height) {
        return true; // Steady-state fast path: ZERO allocations!
    }

    DestroyBackBuffer();

    backBufferDc_ = CreateCompatibleDC(targetDc);
    if (backBufferDc_ == nullptr) {
        return false;
    }

    backBufferBmp_ = CreateCompatibleBitmap(targetDc, width, height);
    if (backBufferBmp_ == nullptr) {
        DeleteDC(backBufferDc_);
        backBufferDc_ = nullptr;
        return false;
    }

    oldBackBufferBmp_ = SelectObject(backBufferDc_, backBufferBmp_);
    backBufferWidth_  = width;
    backBufferHeight_ = height;
    ++bufferAllocCount_;
    return true;
}
```

And in `DestroyBackBuffer()` (called on resize and in `Shutdown()` / `~WidgetRenderer()`):
```cpp
void WidgetRenderer::DestroyBackBuffer() noexcept {
    if (backBufferDc_ != nullptr) {
        if (oldBackBufferBmp_ != nullptr) {
            SelectObject(backBufferDc_, oldBackBufferBmp_); // MUST restore original bitmap first!
            oldBackBufferBmp_ = nullptr;
        }
        if (backBufferBmp_ != nullptr) {
            DeleteObject(backBufferBmp_);
            backBufferBmp_ = nullptr;
        }
        DeleteDC(backBufferDc_);
        backBufferDc_ = nullptr;
    }
    backBufferWidth_  = 0;
    backBufferHeight_ = 0;
}
```
**Golden Rule of Win32 GDI**: Never call `DeleteObject` on a `HBITMAP`, `HFONT`, `HPEN`, or `HBRUSH` while it is still selected into an `HDC`! Always restore the previous handle returned by `SelectObject` first.

### 3. Two-Column Typography (`ComputeRowLayout` & `SplitSpeedRow`)

If you draw `"↓ 8 B/s"` and `"↓ 124.5 MB/s"` as single right-aligned strings, the `↓` arrow jumps left and right every second. Splitting each row into two columns fixes the arrow cleanly at the left edge while numbers stay right-aligned:

```cpp
    layout.downloadArrow = {innerLeft, topY, valueLeft, midY};
    layout.downloadValue = {valueLeft, topY, innerRight, midY};
    layout.uploadArrow   = {innerLeft, midY, valueLeft, bottomY};
    layout.uploadValue   = {valueLeft, midY, innerRight, bottomY};
```
This also lets us colour the `↓` arrow in crisp cyan/blue (`downloadArrowColor`) and the `↑` arrow in green (`uploadArrowColor`), making download vs. upload immediately recognizable at a glance.

### 4. Windows 11 DWM Styling & Theme Detection (`UpdateAppearance` & `DetectSystemTheme`)

```cpp
constexpr DWORD kDwmwaUseImmersiveDarkMode   = 20;
constexpr DWORD kDwmwaWindowCornerPreference = 33;
constexpr DWORD kDwmwcpDefault               = 0;
constexpr DWORD kDwmwcpRound                 = 2;
```
Why define these integer constants locally instead of relying on `<dwmapi.h>` enum names?
Because TDM-GCC 10.3.0's `<dwmapi.h>` predates Windows 11! Passing the official documented attribute IDs (`20` and `33`) compiles on **every** Windows SDK and MinGW toolchain—on Windows 11 DWM applies native rounded corners and dark/light borders, and on Windows 10 `DwmSetWindowAttribute` harmlessly returns an error code that we safely ignore.

---

## Pitfalls & "Why Not the Naive Way?"

| Pitfall | What Goes Wrong | How `WidgetRenderer` Prevents It |
| :--- | :--- | :--- |
| **Drawing directly to `BeginPaint` DC** | Background erase + text draw causes visible flashing on 1 Hz ticks. | `AppController` returns `1` on `WM_ERASEBKGND`, and `WidgetRenderer` draws off-screen and copies with one `BitBlt`. |
| **Using `RGB(0, 0, 0)` as colour key** | Pure black text or dark anti-aliased pixels punch transparent holes through the letters! | Uses `RGB(1, 1, 1)` as `kTransparencyColorKey` and enforces in `test_renderer.cpp` that no foreground/border colour equals `RGB(1, 1, 1)`. |
| **Deleting a selected GDI object** | Leaks GDI handles until the app stops painting after ~10,000 ticks (~2.7 hours). | Caches back-buffer & brushes and restores `oldBackBufferBmp_` / `oldFont` before every `DeleteObject`. |

---

## Upgrade Notes (`v1.1.0`–`v1.4.0`): Premultiplied ARGB (`UpdateLayeredWindow`) & `SpeedVisibility`

- **Full-Container Clickability (`v1.1.0`)**: `WidgetRenderer` added `RenderArgbSurface()` + `RenderLayered()` using **`UpdateLayeredWindow(..., ULW_ALPHA)`**. Under `LWA_COLORKEY`, Windows treats every `RGB(1, 1, 1)` pixel as click-through, so clicking empty padding inside the taskbar container passed straight through to `Shell_TrayWnd`. Filling Docked background pixels with premultiplied `alpha = 1` (`0x01000000`, `0.39%` opacity—visually indistinguishable from transparent over Mica/Acrylic) makes **100% of the `88×36` taskbar container hit-testable**, while `CompositeMaskedText` composites greyscale `ANTIALIASED_QUALITY` glyphs onto the 32-bit ARGB DIB using Porter-Duff `source-over` math.
- **Important `UpdateLayeredWindow` + `SetParent` Rule (`v1.1.1`)**: Once `UpdateLayeredWindow` has been called on a top-level `WS_POPUP` `HWND`, Windows ignores `WM_PAINT` and does not migrate that top-level layered sprite across a cross-process `SetParent` into `Shell_TrayWnd` (which caused the docked container to go blank when switching Floating → Docked). Recreating the widget `HWND` on mode switches ([Chapter 6](06-registry-config-and-lifecycle.md#5-clean-hwnd-recreation-on-floating--docked-switches)) and resetting `WS_EX_LAYERED` around `SetParent` ([Chapter 3](03-taskbar-docking-and-dpi.md#3-msdn-setparent--gwl_style--ws_ex_layered-reset-rules)) ensures `RenderLayered()` always binds to a fresh redirection surface.
- **Configurable Speed Visibility (`v1.4.0`)**: `ComputeRowLayout(..., SpeedVisibility)` supports `Both` (two stacked rows `↓` / `↑`), `DownloadOnly`, and `UploadOnly`. In single-row modes, the active row is **vertically centered** inside the widget rect (`rowH = (innerHeight + 1) / 2`, `topY = padY + (innerHeight - rowH) / 2`) while the hidden row collapses to an empty `RECT`, verified in `tests/test_renderer.cpp` via both layout and DIB pixel assertions.

## Hands-On Exercises

1. **Inspect GDI Handle Count**: Open Task Manager → Details tab → right-click column headers → enable **GDI objects**. Watch `NetSpeedTaskbar.exe` over 60 seconds and verify its GDI handle count stays completely flat!
2. **Customize the Theme Palette**: Edit `GetPaletteForTheme` in `WidgetRenderer.cpp` to give Light mode a different download/upload arrow tint, rebuild, and verify `tests/test_renderer.cpp` still passes `Palette_NoForegroundColorKeyCollision`.
3. **Read `PaintToDc`**: Trace why extracting `PaintToDc(HDC, width, height, ...)` from `Paint(HWND, ...)` enabled real 32-bit DIB pixel assertions in `tests/test_renderer.cpp`.
