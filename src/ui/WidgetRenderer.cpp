#include "netspeed/ui/WidgetRenderer.h"

namespace netspeed::ui {

WidgetRenderer::~WidgetRenderer() {
    Shutdown();
}

bool WidgetRenderer::Initialize(HWND                         hwnd,
                                const model::DisplayContext& displayContext,
                                model::DisplayMode           mode) {
    if (!CreateFontsForDpi(displayContext.dpiScale)) {
        return false;
    }
    UpdateAppearance(hwnd, displayContext.systemTheme, mode);
    return true;
}

void WidgetRenderer::Shutdown() noexcept {
    DestroyFonts();
}

bool WidgetRenderer::UpdateDpi(int newDpi) {
    if (newDpi <= 0) {
        return false;
    }
    return CreateFontsForDpi(newDpi);
}

void WidgetRenderer::UpdateAppearance(HWND               hwnd,
                                      model::SystemTheme theme,
                                      model::DisplayMode mode) {
    // TODO: Configure SetLayeredWindowAttributes (LWA_COLORKEY in Docked mode, LWA_ALPHA in Floating)
    // and DwmSetWindowAttribute (DWMWA_WINDOW_CORNER_PREFERENCE) for rounded Floating corners.
    (void)hwnd;
    (void)theme;
    (void)mode;
}

model::SystemTheme WidgetRenderer::DetectSystemTheme() {
    // TODO: Read HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize
    // (SystemUsesLightTheme REG_DWORD) to determine Light vs Dark taskbar theme.
    return model::SystemTheme::Dark;
}

void WidgetRenderer::Paint(HWND                            hwnd,
                           HDC                             targetDc,
                           const model::WidgetWindowState& windowState,
                           const model::DisplayContext&    displayContext,
                           const model::FormattedSpeeds&   speeds,
                           model::DisplayMode              mode) {
    // TODO: Render colour-key background (RGB(1, 1, 1)) and formatted speed strings onto an
    // off-screen memory DC (CreateCompatibleDC + CreateCompatibleBitmap), then BitBlt to targetDc.
    (void)hwnd;
    (void)targetDc;
    (void)windowState;
    (void)displayContext;
    (void)speeds;
    (void)mode;
}

bool WidgetRenderer::CreateFontsForDpi(int dpi) {
    DestroyFonts();
    currentDpi_ = dpi;

    // TODO: Create DPI-scaled Segoe UI HFONT with ANTIALIASED_QUALITY (ADR-002).
    return true;
}

void WidgetRenderer::DestroyFonts() noexcept {
    if (font_) {
        DeleteObject(font_);
        font_ = nullptr;
    }
}

ThemePalette WidgetRenderer::GetPaletteForTheme(model::SystemTheme theme,
                                                model::DisplayMode mode) noexcept {
    ThemePalette palette{};
    if (theme == model::SystemTheme::Light) {
        palette.downloadColor = RGB(24, 24, 24);
        palette.uploadColor   = RGB(64, 64, 64);
    } else {
        palette.downloadColor = RGB(245, 245, 245);
        palette.uploadColor   = RGB(200, 200, 200);
    }
    palette.backgroundColor = (mode == model::DisplayMode::Docked)
                                  ? constants::kTransparencyColorKey
                                  : ((theme == model::SystemTheme::Light) ? RGB(243, 243, 243)
                                                                          : RGB(32, 32, 32));
    return palette;
}

} // namespace netspeed::ui
