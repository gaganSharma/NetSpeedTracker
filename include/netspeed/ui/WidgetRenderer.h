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
    COLORREF offlineColor       = RGB(255, 118, 118);
    COLORREF warningColor       = RGB(255, 196, 92);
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

// Manages DPI-scaled GDI fonts (ANTIALIASED_QUALITY), cached 32-bit premultiplied ARGB
// off-screen rendering for UpdateLayeredWindow (alpha=1 Docked background ensures 100%
// full-container clickability while staying visually transparent over Mica/Acrylic taskbars),
// Light/Dark theme palettes, and DWM styling.
class WidgetRenderer {
public:
    // Minimum non-zero alpha on Docked background pixels so Windows hit-tests the entire container.
    static constexpr uint8_t kDockedHitTestAlpha = 1;

    WidgetRenderer() = default;
    ~WidgetRenderer();

    WidgetRenderer(const WidgetRenderer&) = delete;
    WidgetRenderer& operator=(const WidgetRenderer&) = delete;

    // Initializes fonts and DWM styling for the layered widget window.
    bool Initialize(HWND hwnd, const model::DisplayContext& displayContext, model::DisplayMode mode);

    // Releases cached GDI font, ARGB surface, and mask resources deterministically.
    void Shutdown() noexcept;

    // Recreates DPI-scaled HFONT resources after WM_DPICHANGED / WM_DISPLAYCHANGE.
    bool UpdateDpi(int newDpi);

    // Updates DWM corner and theme attributes when theme or display mode changes.
    void UpdateAppearance(HWND hwnd, model::SystemTheme theme, model::DisplayMode mode);

    // Queries Windows registry for the current taskbar/system Light or Dark theme.
    static model::SystemTheme DetectSystemTheme();

    // Renders the widget into the cached 32-bit premultiplied ARGB surface and pushes it
    // to hwnd via UpdateLayeredWindow(..., ULW_ALPHA) so the full container is clickable.
    bool RenderLayered(HWND                            hwnd,
                       const model::WidgetWindowState& windowState,
                       const model::DisplayContext&    displayContext,
                       const model::FormattedSpeeds&   speeds,
                       model::DisplayMode              mode,
                       model::SpeedVisibility          visibility = model::SpeedVisibility::Both);

    // Renders formatted speed rows to targetDc (used for WM_PAINT fallback & headless tests).
    void Paint(HWND                            hwnd,
               HDC                             targetDc,
               const model::WidgetWindowState& windowState,
               const model::DisplayContext&    displayContext,
               const model::FormattedSpeeds&   speeds,
               model::DisplayMode              mode,
               model::SpeedVisibility          visibility = model::SpeedVisibility::Both);

    // Headless-testable rendering entry point painting directly onto targetDc at (width x height).
    bool PaintToDc(HDC                           targetDc,
                   int                           width,
                   int                           height,
                   const model::DisplayContext&  displayContext,
                   const model::FormattedSpeeds& speeds,
                   model::DisplayMode            mode,
                   model::SpeedVisibility        visibility = model::SpeedVisibility::Both);

    // Renders into the internal cached 32-bit premultiplied ARGB DIB (exposed for pixel alpha tests).
    bool RenderArgbSurface(int                           width,
                           int                           height,
                           const model::DisplayContext&  displayContext,
                           const model::FormattedSpeeds& speeds,
                           model::DisplayMode            mode,
                           model::SpeedVisibility        visibility = model::SpeedVisibility::Both);

    // Pure helpers (unit-testable without an HWND):
    static ThemePalette GetPaletteForTheme(model::SystemTheme theme,
                                           model::DisplayMode mode) noexcept;
    static int          ComputeFontHeightPx(int dpi) noexcept;
    static WidgetLayout ComputeRowLayout(
        int                    width,
        int                    height,
        int                    dpi,
        model::SpeedVisibility visibility = model::SpeedVisibility::Both) noexcept;
    static SplitRowText SplitSpeedRow(const std::wstring& formattedText);

    // Lightweight state/diagnostic accessors
    int             CurrentDpi() const noexcept;
    bool            HasFont() const noexcept;
    bool            HasBackBuffer() const noexcept;
    uint32_t        BackBufferAllocCount() const noexcept;
    const uint32_t* ArgbPixels() const noexcept;

private:
    bool CreateFontsForDpi(int dpi);
    void DestroyFonts() noexcept;

    bool EnsureArgbSurfaces(int width, int height);
    void DestroyArgbSurfaces() noexcept;

    bool EnsureBackBuffer(HDC targetDc, int width, int height);
    void DestroyBackBuffer() noexcept;

    void EnsureBrushes(const ThemePalette& palette);
    void DestroyBrushes() noexcept;

    void CompositeMaskedText(const std::wstring& text,
                             const RECT&         rect,
                             UINT                drawFlags,
                             COLORREF            color);

    HFONT    font_             = nullptr;
    int      currentDpi_       = constants::kBaseDpi;

    // Cached 32-bit premultiplied ARGB + greyscale glyph-mask DIBs for UpdateLayeredWindow
    HDC       argbDc_          = nullptr;
    HBITMAP   argbBmp_         = nullptr;
    HGDIOBJ   oldArgbBmp_      = nullptr;
    uint32_t* argbPixels_      = nullptr;
    HDC       maskDc_          = nullptr;
    HBITMAP   maskBmp_         = nullptr;
    HGDIOBJ   oldMaskBmp_      = nullptr;
    uint32_t* maskPixels_      = nullptr;
    int       argbWidth_       = 0;
    int       argbHeight_      = 0;

    // Cached compatible DC/bitmap for PaintToDc fallback & tests
    HDC      backBufferDc_      = nullptr;
    HBITMAP  backBufferBmp_     = nullptr;
    HGDIOBJ  oldBackBufferBmp_  = nullptr;
    int      backBufferWidth_   = 0;
    int      backBufferHeight_  = 0;
    uint32_t bufferAllocCount_  = 0;

    HBRUSH   bgBrush_           = nullptr;
    COLORREF cachedBgColor_     = CLR_INVALID;
    HBRUSH   borderBrush_       = nullptr;
    COLORREF cachedBorderColor_ = CLR_INVALID;
};

} // namespace netspeed::ui
