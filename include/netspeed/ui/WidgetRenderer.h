#pragma once

#include "netspeed/model/Types.h"

#include <cstdint>
#include <string>

namespace netspeed::ui {

struct ThemePalette {
    COLORREF backgroundColor    = constants::kTransparencyColorKey;
    COLORREF downloadColor      = RGB(248, 248, 248);
    COLORREF uploadColor        = RGB(196, 196, 196);
    COLORREF downloadArrowColor = RGB(120, 210, 255);
    COLORREF uploadArrowColor   = RGB(140, 225, 165);
    COLORREF borderColor        = RGB(72, 72, 72);
};

// Two-column geometry keeping arrows stationary on the left while numbers right-align.
struct WidgetLayout {
    RECT downloadArrow = {0, 0, 0, 0};
    RECT downloadValue = {0, 0, 0, 0};
    RECT uploadArrow   = {0, 0, 0, 0};
    RECT uploadValue   = {0, 0, 0, 0};
};

struct SplitRowText {
    std::wstring arrow;
    std::wstring value;
};

// Manages DPI-scaled GDI fonts (ANTIALIASED_QUALITY), cached off-screen double-buffering,
// cached brushes, WS_EX_LAYERED colour-key transparency, Light/Dark palettes, and DWM styling.
class WidgetRenderer {
public:
    WidgetRenderer() = default;
    ~WidgetRenderer();

    WidgetRenderer(const WidgetRenderer&) = delete;
    WidgetRenderer& operator=(const WidgetRenderer&) = delete;

    // Initializes fonts, layered window attributes, and DWM corner/theme styling.
    bool Initialize(HWND hwnd, const model::DisplayContext& displayContext, model::DisplayMode mode);

    // Releases cached GDI font, back-buffer, and brush handles deterministically.
    void Shutdown() noexcept;

    // Recreates DPI-scaled HFONT resources after WM_DPICHANGED / WM_DISPLAYCHANGE.
    bool UpdateDpi(int newDpi);

    // Updates layered attributes and DWM styling when theme or display mode changes.
    void UpdateAppearance(HWND hwnd, model::SystemTheme theme, model::DisplayMode mode);

    // Queries Windows registry for the current taskbar/system Light or Dark theme.
    static model::SystemTheme DetectSystemTheme();

    // Renders formatted speed rows to the cached off-screen memory DC and BitBlts to screen.
    void Paint(HWND                            hwnd,
               HDC                             targetDc,
               const model::WidgetWindowState& windowState,
               const model::DisplayContext&    displayContext,
               const model::FormattedSpeeds&   speeds,
               model::DisplayMode              mode);

    // Headless-testable rendering entry point painting directly onto targetDc at (width x height).
    bool PaintToDc(HDC                           targetDc,
                   int                           width,
                   int                           height,
                   const model::DisplayContext&  displayContext,
                   const model::FormattedSpeeds& speeds,
                   model::DisplayMode            mode);

    // Pure helpers (unit-testable without an HWND):
    static ThemePalette GetPaletteForTheme(model::SystemTheme theme,
                                           model::DisplayMode mode) noexcept;
    static int          ComputeFontHeightPx(int dpi) noexcept;
    static WidgetLayout ComputeRowLayout(int width, int height, int dpi) noexcept;
    static SplitRowText SplitSpeedRow(const std::wstring& formattedText);

    // Lightweight state/diagnostic accessors
    int      CurrentDpi() const noexcept;
    bool     HasFont() const noexcept;
    bool     HasBackBuffer() const noexcept;
    uint32_t BackBufferAllocCount() const noexcept;

private:
    bool CreateFontsForDpi(int dpi);
    void DestroyFonts() noexcept;

    bool EnsureBackBuffer(HDC targetDc, int width, int height);
    void DestroyBackBuffer() noexcept;

    void EnsureBrushes(const ThemePalette& palette);
    void DestroyBrushes() noexcept;

    HFONT    font_             = nullptr;
    int      currentDpi_       = constants::kBaseDpi;

    HDC      backBufferDc_     = nullptr;
    HBITMAP  backBufferBmp_    = nullptr;
    HGDIOBJ  oldBackBufferBmp_ = nullptr;
    int      backBufferWidth_  = 0;
    int      backBufferHeight_ = 0;
    uint32_t bufferAllocCount_ = 0;

    HBRUSH   bgBrush_          = nullptr;
    COLORREF cachedBgColor_    = CLR_INVALID;
    HBRUSH   borderBrush_      = nullptr;
    COLORREF cachedBorderColor_ = CLR_INVALID;
};

} // namespace netspeed::ui
