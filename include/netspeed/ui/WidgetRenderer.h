#pragma once

#include "netspeed/model/Types.h"

namespace netspeed::ui {

struct ThemePalette {
    COLORREF backgroundColor = constants::kTransparencyColorKey;
    COLORREF downloadColor   = RGB(255, 255, 255);
    COLORREF uploadColor     = RGB(200, 200, 200);
    COLORREF borderColor     = RGB(64, 64, 64);
};

// Manages DPI-scaled GDI fonts (ANTIALIASED_QUALITY), off-screen double-buffering,
// WS_EX_LAYERED colour-key transparency, Light/Dark theme palettes, and DWM corners.
class WidgetRenderer {
public:
    WidgetRenderer() = default;
    ~WidgetRenderer();

    WidgetRenderer(const WidgetRenderer&) = delete;
    WidgetRenderer& operator=(const WidgetRenderer&) = delete;

    // Initializes fonts, layered window attributes, and DWM corner styling.
    bool Initialize(HWND hwnd, const model::DisplayContext& displayContext, model::DisplayMode mode);

    // Releases cached GDI font handles and off-screen resources.
    void Shutdown() noexcept;

    // Recreates DPI-scaled HFONT resources after WM_DPICHANGED / WM_DISPLAYCHANGE.
    bool UpdateDpi(int newDpi);

    // Updates colour palette and layered attributes when theme or display mode changes.
    void UpdateAppearance(HWND hwnd, model::SystemTheme theme, model::DisplayMode mode);

    // Queries Windows registry for the current taskbar/system Light or Dark theme.
    static model::SystemTheme DetectSystemTheme();

    // Renders formatted speed rows to an off-screen memory DC and BitBlts to screen.
    void Paint(HWND                          hwnd,
               HDC                           targetDc,
               const model::WidgetWindowState& windowState,
               const model::DisplayContext&    displayContext,
               const model::FormattedSpeeds&   speeds,
               model::DisplayMode              mode);

private:
    bool CreateFontsForDpi(int dpi);
    void DestroyFonts() noexcept;
    static ThemePalette GetPaletteForTheme(model::SystemTheme theme, model::DisplayMode mode) noexcept;

    HFONT font_       = nullptr;
    int   currentDpi_ = constants::kBaseDpi;
};

} // namespace netspeed::ui
