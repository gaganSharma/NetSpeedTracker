#include "netspeed/ui/WidgetRenderer.h"

#include "netspeed/core/Constants.h"

#include <algorithm>

namespace netspeed::ui {

namespace {

// Windows 11 DWM attributes defined locally for MinGW-w64 & older SDK portability.
constexpr DWORD kDwmwaUseImmersiveDarkMode   = 20;
constexpr DWORD kDwmwaWindowCornerPreference = 33;
constexpr DWORD kDwmwcpDefault               = 0;
constexpr DWORD kDwmwcpRound                 = 2;

constexpr int kBaseFontPointSize = 9;
constexpr int kBasePadXPx        = 5;
constexpr int kBasePadYPx        = 2;
constexpr int kBaseArrowWidthPx  = 11;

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
    DestroyBrushes();
    DestroyBackBuffer();
    DestroyFonts();
}

bool WidgetRenderer::UpdateDpi(int newDpi) {
    if (newDpi <= 0) {
        return false;
    }
    if (newDpi == currentDpi_ && font_ != nullptr) {
        return true;
    }
    return CreateFontsForDpi(newDpi);
}

void WidgetRenderer::UpdateAppearance(HWND               hwnd,
                                      model::SystemTheme theme,
                                      model::DisplayMode mode) {
    if (hwnd == nullptr || !IsWindow(hwnd)) {
        return;
    }

    if (mode == model::DisplayMode::Docked) {
        // ADR-002: colour-key transparency over Mica/Acrylic taskbar
        SetLayeredWindowAttributes(hwnd, constants::kTransparencyColorKey, 255, LWA_COLORKEY);
        const DWORD cornerPref = kDwmwcpDefault;
        DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &cornerPref, sizeof(cornerPref));
    } else {
        // Floating pill: translucent background + native Windows 11 rounded corners & dark-mode border
        SetLayeredWindowAttributes(hwnd, 0, constants::kFloatingOpacityAlpha, LWA_ALPHA);
        const DWORD cornerPref = kDwmwcpRound;
        DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &cornerPref, sizeof(cornerPref));

        const BOOL useDarkMode = (theme == model::SystemTheme::Dark) ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &useDarkMode, sizeof(useDarkMode));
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
    PaintToDc(targetDc, width, height, displayContext, speeds, mode);
}

bool WidgetRenderer::PaintToDc(HDC                           targetDc,
                               int                           width,
                               int                           height,
                               const model::DisplayContext&  displayContext,
                               const model::FormattedSpeeds& speeds,
                               model::DisplayMode            mode) {
    if (targetDc == nullptr || width <= 0 || height <= 0) {
        return false;
    }

    const int effectiveDpi =
        (displayContext.dpiScale > 0) ? displayContext.dpiScale : constants::kBaseDpi;
    if (font_ == nullptr || effectiveDpi != currentDpi_) {
        CreateFontsForDpi(effectiveDpi);
    }

    if (!EnsureBackBuffer(targetDc, width, height)) {
        return false;
    }

    const ThemePalette palette = GetPaletteForTheme(displayContext.systemTheme, mode);
    EnsureBrushes(palette);

    const RECT fullRect{0, 0, width, height};
    if (bgBrush_ != nullptr) {
        FillRect(backBufferDc_, &fullRect, bgBrush_);
    }

    if (mode == model::DisplayMode::Floating && borderBrush_ != nullptr) {
        FrameRect(backBufferDc_, &fullRect, borderBrush_);
    }

    HGDIOBJ oldFont = (font_ != nullptr) ? SelectObject(backBufferDc_, font_) : nullptr;
    SetBkMode(backBufferDc_, TRANSPARENT);

    WidgetLayout layout = ComputeRowLayout(width, height, currentDpi_);

    const std::wstring rawDown =
        speeds.downloadText.empty() ? std::wstring(L"\x2193 0 B/s") : speeds.downloadText;
    const std::wstring rawUp =
        speeds.uploadText.empty() ? std::wstring(L"\x2191 0 B/s") : speeds.uploadText;

    const SplitRowText downRow = SplitSpeedRow(rawDown);
    const SplitRowText upRow   = SplitSpeedRow(rawUp);

    constexpr UINT kArrowFlags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
    constexpr UINT kValueFlags = DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;

    if (!downRow.arrow.empty()) {
        SetTextColor(backBufferDc_, palette.downloadArrowColor);
        DrawTextW(backBufferDc_,
                  downRow.arrow.c_str(),
                  static_cast<int>(downRow.arrow.size()),
                  &layout.downloadArrow,
                  kArrowFlags);
    }
    SetTextColor(backBufferDc_, palette.downloadColor);
    DrawTextW(backBufferDc_,
              downRow.value.c_str(),
              static_cast<int>(downRow.value.size()),
              &layout.downloadValue,
              kValueFlags);

    if (!upRow.arrow.empty()) {
        SetTextColor(backBufferDc_, palette.uploadArrowColor);
        DrawTextW(backBufferDc_,
                  upRow.arrow.c_str(),
                  static_cast<int>(upRow.arrow.size()),
                  &layout.uploadArrow,
                  kArrowFlags);
    }
    SetTextColor(backBufferDc_, palette.uploadColor);
    DrawTextW(backBufferDc_,
              upRow.value.c_str(),
              static_cast<int>(upRow.value.size()),
              &layout.uploadValue,
              kValueFlags);

    if (oldFont != nullptr) {
        SelectObject(backBufferDc_, oldFont);
    }

    // Single flicker-free BitBlt from cached off-screen buffer to target DC
    return BitBlt(targetDc, 0, 0, width, height, backBufferDc_, 0, 0, SRCCOPY) != 0;
}

ThemePalette WidgetRenderer::GetPaletteForTheme(model::SystemTheme theme,
                                                model::DisplayMode mode) noexcept {
    ThemePalette palette{};
    if (theme == model::SystemTheme::Light) {
        palette.downloadColor      = RGB(20, 20, 20);
        palette.uploadColor        = RGB(68, 68, 68);
        palette.downloadArrowColor = RGB(0, 103, 192);
        palette.uploadArrowColor   = RGB(16, 124, 65);
        palette.borderColor        = RGB(205, 205, 205);
    } else {
        palette.downloadColor      = RGB(248, 248, 248);
        palette.uploadColor        = RGB(204, 204, 204);
        palette.downloadArrowColor = RGB(118, 205, 255);
        palette.uploadArrowColor   = RGB(130, 224, 158);
        palette.borderColor        = RGB(72, 72, 72);
    }
    palette.backgroundColor = (mode == model::DisplayMode::Docked)
                                  ? constants::kTransparencyColorKey
                                  : ((theme == model::SystemTheme::Light) ? RGB(243, 243, 243)
                                                                          : RGB(32, 32, 32));
    return palette;
}

int WidgetRenderer::ComputeFontHeightPx(int dpi) noexcept {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    return -((kBaseFontPointSize * effectiveDpi + 36) / 72);
}

WidgetLayout WidgetRenderer::ComputeRowLayout(int width, int height, int dpi) noexcept {
    WidgetLayout layout{};
    if (width <= 0 || height <= 0) {
        return layout;
    }

    const int padX      = std::min(std::max(ScaleByDpi(kBasePadXPx, dpi), 2), width / 4);
    const int padY      = std::min(std::max(ScaleByDpi(kBasePadYPx, dpi), 1), height / 4);
    const int innerLeft = padX;
    const int innerRight = std::max(innerLeft, width - padX);
    const int innerWidth = innerRight - innerLeft;

    const int arrowWidth = std::min(std::max(ScaleByDpi(kBaseArrowWidthPx, dpi), 8), innerWidth / 3);
    const int valueLeft  = innerLeft + arrowWidth;

    const int topY    = padY;
    const int bottomY = std::max(topY, height - padY);
    const int midY    = topY + (bottomY - topY) / 2;

    layout.downloadArrow = {innerLeft, topY, valueLeft, midY};
    layout.downloadValue = {valueLeft, topY, innerRight, midY};
    layout.uploadArrow   = {innerLeft, midY, valueLeft, bottomY};
    layout.uploadValue   = {valueLeft, midY, innerRight, bottomY};
    return layout;
}

SplitRowText WidgetRenderer::SplitSpeedRow(const std::wstring& formattedText) {
    SplitRowText split{};
    if (formattedText.empty()) {
        return split;
    }

    const wchar_t first = formattedText[0];
    if (first == L'\x2193' || first == L'\x2191') {
        split.arrow = formattedText.substr(0, 1);
        size_t pos  = 1;
        while (pos < formattedText.size() && formattedText[pos] == L' ') {
            ++pos;
        }
        split.value = formattedText.substr(pos);
        return split;
    }

    split.value = formattedText;
    return split;
}

int WidgetRenderer::CurrentDpi() const noexcept {
    return currentDpi_;
}

bool WidgetRenderer::HasFont() const noexcept {
    return font_ != nullptr;
}

bool WidgetRenderer::HasBackBuffer() const noexcept {
    return backBufferDc_ != nullptr && backBufferBmp_ != nullptr;
}

uint32_t WidgetRenderer::BackBufferAllocCount() const noexcept {
    return bufferAllocCount_;
}

bool WidgetRenderer::CreateFontsForDpi(int dpi) {
    DestroyFonts();
    currentDpi_ = (dpi > 0) ? dpi : constants::kBaseDpi;

    // 9 pt Segoe UI Semibold with greyscale ANTIALIASED_QUALITY (ADR-002: no ClearType colour fringes)
    LOGFONTW lf{};
    lf.lfHeight         = ComputeFontHeightPx(currentDpi_);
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

bool WidgetRenderer::EnsureBackBuffer(HDC targetDc, int width, int height) {
    if (backBufferDc_ != nullptr && backBufferBmp_ != nullptr &&
        backBufferWidth_ == width && backBufferHeight_ == height) {
        return true;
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

void WidgetRenderer::DestroyBackBuffer() noexcept {
    if (backBufferDc_ != nullptr) {
        if (oldBackBufferBmp_ != nullptr) {
            SelectObject(backBufferDc_, oldBackBufferBmp_);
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

void WidgetRenderer::EnsureBrushes(const ThemePalette& palette) {
    if (bgBrush_ == nullptr || cachedBgColor_ != palette.backgroundColor) {
        if (bgBrush_ != nullptr) {
            DeleteObject(bgBrush_);
        }
        bgBrush_       = CreateSolidBrush(palette.backgroundColor);
        cachedBgColor_ = palette.backgroundColor;
    }

    if (borderBrush_ == nullptr || cachedBorderColor_ != palette.borderColor) {
        if (borderBrush_ != nullptr) {
            DeleteObject(borderBrush_);
        }
        borderBrush_       = CreateSolidBrush(palette.borderColor);
        cachedBorderColor_ = palette.borderColor;
    }
}

void WidgetRenderer::DestroyBrushes() noexcept {
    if (bgBrush_ != nullptr) {
        DeleteObject(bgBrush_);
        bgBrush_       = nullptr;
        cachedBgColor_ = CLR_INVALID;
    }
    if (borderBrush_ != nullptr) {
        DeleteObject(borderBrush_);
        borderBrush_       = nullptr;
        cachedBorderColor_ = CLR_INVALID;
    }
}

} // namespace netspeed::ui
