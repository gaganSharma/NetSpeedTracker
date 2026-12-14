#include "netspeed/ui/WidgetRenderer.h"

#include "netspeed/core/Constants.h"

#include <algorithm>

namespace netspeed::ui {

namespace {

// Windows 11 DWM rounded-corner attributes (defined locally for MinGW-w64 & older SDK portability).
constexpr DWORD kDwmwaWindowCornerPreference = 33;
constexpr DWORD kDwmwcpDefault               = 0;
constexpr DWORD kDwmwcpRound                 = 2;

int ScaleByDpi(int baseValue, int dpi) noexcept {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    return (baseValue * effectiveDpi + (constants::kBaseDpi / 2)) / constants::kBaseDpi;
}

} // namespace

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
    (void)theme;
    if (hwnd == nullptr || !IsWindow(hwnd)) {
        return;
    }

    if (mode == model::DisplayMode::Docked) {
        // ADR-002: colour-key transparency over Mica/Acrylic taskbar
        SetLayeredWindowAttributes(hwnd, constants::kTransparencyColorKey, 255, LWA_COLORKEY);
        const DWORD cornerPref = kDwmwcpDefault;
        DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &cornerPref, sizeof(cornerPref));
    } else {
        // Floating pill: translucent background + native Windows 11 rounded corners
        SetLayeredWindowAttributes(hwnd, 0, constants::kFloatingOpacityAlpha, LWA_ALPHA);
        const DWORD cornerPref = kDwmwcpRound;
        DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &cornerPref, sizeof(cornerPref));
    }
}

model::SystemTheme WidgetRenderer::DetectSystemTheme() {
    HKEY key = nullptr;
    const LSTATUS status = RegOpenKeyExW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        0,
        KEY_READ,
        &key);
    if (status != ERROR_SUCCESS || key == nullptr) {
        return model::SystemTheme::Dark;
    }

    DWORD value     = 0;
    DWORD valueSize = sizeof(value);
    DWORD valueType = 0;
    const LSTATUS queryStatus = RegQueryValueExW(
        key,
        L"SystemUsesLightTheme",
        nullptr,
        &valueType,
        reinterpret_cast<LPBYTE>(&value),
        &valueSize);
    RegCloseKey(key);

    if (queryStatus == ERROR_SUCCESS && valueType == REG_DWORD && value != 0) {
        return model::SystemTheme::Light;
    }
    return model::SystemTheme::Dark;
}

void WidgetRenderer::Paint(HWND                            hwnd,
                           HDC                             targetDc,
                           const model::WidgetWindowState& windowState,
                           const model::DisplayContext&    displayContext,
                           const model::FormattedSpeeds&   speeds,
                           model::DisplayMode              mode) {
    if (hwnd == nullptr || targetDc == nullptr) {
        return;
    }

    RECT clientRect{};
    if (!GetClientRect(hwnd, &clientRect)) {
        clientRect = {0, 0, windowState.widthPx, windowState.heightPx};
    }

    const int width  = clientRect.right - clientRect.left;
    const int height = clientRect.bottom - clientRect.top;
    if (width <= 0 || height <= 0) {
        return;
    }

    if (font_ == nullptr) {
        CreateFontsForDpi(displayContext.dpiScale);
    }

    // Off-screen double-buffered memory DC (eliminates flicker)
    HDC memDc = CreateCompatibleDC(targetDc);
    if (memDc == nullptr) {
        return;
    }

    HBITMAP memBmp = CreateCompatibleBitmap(targetDc, width, height);
    if (memBmp == nullptr) {
        DeleteDC(memDc);
        return;
    }

    HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

    const ThemePalette palette = GetPaletteForTheme(displayContext.systemTheme, mode);

    // Fill background (RGB(1, 1, 1) colour-key in Docked mode, themed surface in Floating mode)
    HBRUSH bgBrush = CreateSolidBrush(palette.backgroundColor);
    if (bgBrush != nullptr) {
        FillRect(memDc, &clientRect, bgBrush);
        DeleteObject(bgBrush);
    }

    // Subtle 1px frame border in Floating mode
    if (mode == model::DisplayMode::Floating) {
        HBRUSH borderBrush = CreateSolidBrush(palette.borderColor);
        if (borderBrush != nullptr) {
            FrameRect(memDc, &clientRect, borderBrush);
            DeleteObject(borderBrush);
        }
    }

    HGDIOBJ oldFont = (font_ != nullptr) ? SelectObject(memDc, font_) : nullptr;
    SetBkMode(memDc, TRANSPARENT);

    const int padX = std::max(ScaleByDpi(4, currentDpi_), 2);
    const int padY = std::max(ScaleByDpi(2, currentDpi_), 1);
    const int midY = height / 2;

    RECT downloadRect{padX, padY, std::max(padX, width - padX), midY};
    RECT uploadRect{padX, midY, std::max(padX, width - padX), std::max(midY, height - padY)};

    const std::wstring& downText =
        speeds.downloadText.empty() ? std::wstring(L"\x2193 0 B/s") : speeds.downloadText;
    const std::wstring& upText =
        speeds.uploadText.empty() ? std::wstring(L"\x2191 0 B/s") : speeds.uploadText;

    constexpr UINT kTextFlags = DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;

    SetTextColor(memDc, palette.downloadColor);
    DrawTextW(memDc, downText.c_str(), static_cast<int>(downText.size()), &downloadRect, kTextFlags);

    SetTextColor(memDc, palette.uploadColor);
    DrawTextW(memDc, upText.c_str(), static_cast<int>(upText.size()), &uploadRect, kTextFlags);

    if (oldFont != nullptr) {
        SelectObject(memDc, oldFont);
    }

    // Single BitBlt copy from off-screen buffer to screen
    BitBlt(targetDc, 0, 0, width, height, memDc, 0, 0, SRCCOPY);

    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);
}

bool WidgetRenderer::CreateFontsForDpi(int dpi) {
    DestroyFonts();
    currentDpi_ = (dpi > 0) ? dpi : constants::kBaseDpi;

    // 9 pt Segoe UI Semibold with greyscale ANTIALIASED_QUALITY (ADR-002: no ClearType colour fringes)
    const int fontHeight = -MulDiv(9, currentDpi_, 72);

    LOGFONTW lf{};
    lf.lfHeight         = fontHeight;
    lf.lfWeight         = FW_SEMIBOLD;
    lf.lfCharSet        = DEFAULT_CHARSET;
    lf.lfOutPrecision   = OUT_DEFAULT_PRECIS;
    lf.lfClipPrecision  = CLIP_DEFAULT_PRECIS;
    lf.lfQuality        = ANTIALIASED_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
    lstrcpynW(lf.lfFaceName, L"Segoe UI", LF_FACESIZE);

    font_ = CreateFontIndirectW(&lf);
    return font_ != nullptr;
}

void WidgetRenderer::DestroyFonts() noexcept {
    if (font_ != nullptr) {
        DeleteObject(font_);
        font_ = nullptr;
    }
}

ThemePalette WidgetRenderer::GetPaletteForTheme(model::SystemTheme theme,
                                                model::DisplayMode mode) noexcept {
    ThemePalette palette{};
    if (theme == model::SystemTheme::Light) {
        palette.downloadColor = RGB(20, 20, 20);
        palette.uploadColor   = RGB(70, 70, 70);
        palette.borderColor   = RGB(205, 205, 205);
    } else {
        palette.downloadColor = RGB(248, 248, 248);
        palette.uploadColor   = RGB(196, 196, 196);
        palette.borderColor   = RGB(72, 72, 72);
    }
    palette.backgroundColor = (mode == model::DisplayMode::Docked)
                                  ? constants::kTransparencyColorKey
                                  : ((theme == model::SystemTheme::Light) ? RGB(243, 243, 243)
                                                                          : RGB(32, 32, 32));
    return palette;
}

} // namespace netspeed::ui
