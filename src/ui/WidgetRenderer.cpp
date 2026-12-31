#include "netspeed/ui/WidgetRenderer.h"

#include "netspeed/core/Constants.h"

#include <algorithm>
#include <cstring>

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

uint32_t MakePremultipliedPixel(COLORREF color, uint8_t alpha) noexcept {
    const uint32_t a = alpha;
    const uint32_t r = (static_cast<uint32_t>(GetRValue(color)) * a + 127u) / 255u;
    const uint32_t g = (static_cast<uint32_t>(GetGValue(color)) * a + 127u) / 255u;
    const uint32_t b = (static_cast<uint32_t>(GetBValue(color)) * a + 127u) / 255u;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

bool CreateTopDownDib32(int width, int height, HDC& outDc, HBITMAP& outBmp, HGDIOBJ& outOld, uint32_t*& outPixels) {
    outDc = CreateCompatibleDC(nullptr);
    if (outDc == nullptr) {
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = width;
    bmi.bmiHeader.biHeight      = -height; // top-down
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    outBmp     = CreateDIBSection(outDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (outBmp == nullptr || bits == nullptr) {
        if (outBmp != nullptr) {
            DeleteObject(outBmp);
            outBmp = nullptr;
        }
        DeleteDC(outDc);
        outDc = nullptr;
        return false;
    }

    outOld    = SelectObject(outDc, outBmp);
    outPixels = static_cast<uint32_t*>(bits);
    return true;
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
    DestroyArgbSurfaces();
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

    // Note: layered transparency is driven exclusively by UpdateLayeredWindow(..., ULW_ALPHA)
    // so we intentionally do NOT call SetLayeredWindowAttributes (avoiding Win32 mode conflict).
    if (mode == model::DisplayMode::Docked) {
        const DWORD cornerPref = kDwmwcpDefault;
        DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &cornerPref, sizeof(cornerPref));
    } else {
        const DWORD cornerPref  = kDwmwcpRound;
        const BOOL  useDarkMode = (theme == model::SystemTheme::Dark) ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &cornerPref, sizeof(cornerPref));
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

bool WidgetRenderer::RenderArgbSurface(int                           width,
                                       int                           height,
                                       const model::DisplayContext&  displayContext,
                                       const model::FormattedSpeeds& speeds,
                                       model::DisplayMode            mode,
                                       model::SpeedVisibility        visibility) {
    if (width <= 0 || height <= 0) {
        return false;
    }

    const int effectiveDpi =
        (displayContext.dpiScale > 0) ? displayContext.dpiScale : constants::kBaseDpi;
    if (font_ == nullptr || effectiveDpi != currentDpi_) {
        CreateFontsForDpi(effectiveDpi);
    }

    if (!EnsureArgbSurfaces(width, height)) {
        return false;
    }

    const ThemePalette palette = GetPaletteForTheme(displayContext.systemTheme, mode);
    const size_t       totalPx = static_cast<size_t>(width) * static_cast<size_t>(height);

    // Fill premultiplied ARGB background:
    // - Docked mode uses alpha = 1 (0.39% opacity): visually invisible over Mica/Acrylic,
    //   yet 100% solid to Win32 mouse hit-testing across the ENTIRE container!
    // - Floating mode uses translucent themed surface (alpha = 230) + crisp 1px border.
    if (mode == model::DisplayMode::Docked) {
        const uint32_t bgPx = MakePremultipliedPixel(RGB(0, 0, 0), kDockedHitTestAlpha);
        std::fill(argbPixels_, argbPixels_ + totalPx, bgPx);
    } else {
        const uint32_t bgPx     = MakePremultipliedPixel(palette.backgroundColor,
                                                         constants::kFloatingOpacityAlpha);
        const uint32_t borderPx = MakePremultipliedPixel(palette.borderColor, 245);
        std::fill(argbPixels_, argbPixels_ + totalPx, bgPx);

        for (int x = 0; x < width; ++x) {
            argbPixels_[x]                                = borderPx;
            argbPixels_[(height - 1) * width + x]         = borderPx;
        }
        for (int y = 0; y < height; ++y) {
            argbPixels_[y * width]                        = borderPx;
            argbPixels_[y * width + (width - 1)]          = borderPx;
        }
    }

    const WidgetLayout layout = ComputeRowLayout(width, height, currentDpi_, visibility);

    const bool isOffline   = (speeds.connectionStatus == model::ConnectionStatus::Offline);
    const bool isLocalOnly = (speeds.connectionStatus == model::ConnectionStatus::LocalOnly);

    const std::wstring rawDown =
        speeds.downloadText.empty() ? std::wstring(L"\x2193 0 B/s") : speeds.downloadText;
    const std::wstring rawUp =
        speeds.uploadText.empty() ? std::wstring(L"\x2191 0 B/s") : speeds.uploadText;

    const SplitRowText downRow = SplitSpeedRow(rawDown);
    const SplitRowText upRow   = SplitSpeedRow(rawUp);

    constexpr UINT kArrowFlags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
    constexpr UINT kValueFlags = DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;

    const COLORREF downArrowCol =
        isOffline ? palette.offlineColor : (isLocalOnly ? palette.warningColor : palette.downloadArrowColor);
    const COLORREF downTextCol =
        isOffline ? palette.offlineColor : (isLocalOnly ? palette.warningColor : palette.downloadColor);
    const COLORREF upArrowCol =
        isOffline ? palette.offlineColor : (isLocalOnly ? palette.warningColor : palette.uploadArrowColor);
    const COLORREF upTextCol =
        isOffline ? palette.uploadColor : (isLocalOnly ? palette.uploadColor : palette.uploadColor);

    if (visibility != model::SpeedVisibility::UploadOnly) {
        if (!downRow.arrow.empty()) {
            CompositeMaskedText(downRow.arrow, layout.downloadArrow, kArrowFlags, downArrowCol);
        }
        CompositeMaskedText(downRow.value, layout.downloadValue, kValueFlags, downTextCol);
    }

    if (visibility != model::SpeedVisibility::DownloadOnly) {
        const SplitRowText& effectiveUp =
            (visibility == model::SpeedVisibility::UploadOnly && (isOffline || isLocalOnly))
                ? downRow
                : upRow;
        if (!effectiveUp.arrow.empty()) {
            CompositeMaskedText(effectiveUp.arrow, layout.uploadArrow, kArrowFlags, upArrowCol);
        }
        CompositeMaskedText(effectiveUp.value,
                            layout.uploadValue,
                            kValueFlags,
                            (visibility == model::SpeedVisibility::UploadOnly && (isOffline || isLocalOnly))
                                ? downTextCol
                                : upTextCol);
    }

    return true;
}

bool WidgetRenderer::RenderLayered(HWND                            hwnd,
                                   const model::WidgetWindowState& windowState,
                                   const model::DisplayContext&    displayContext,
                                   const model::FormattedSpeeds&   speeds,
                                   model::DisplayMode              mode,
                                   model::SpeedVisibility          visibility) {
    if (hwnd == nullptr || !IsWindow(hwnd)) {
        return false;
    }

    RECT clientRect{};
    int  width  = windowState.widthPx;
    int  height = windowState.heightPx;
    if (GetClientRect(hwnd, &clientRect) && (clientRect.right > clientRect.left) &&
        (clientRect.bottom > clientRect.top)) {
        width  = clientRect.right - clientRect.left;
        height = clientRect.bottom - clientRect.top;
    }

    if (!RenderArgbSurface(width, height, displayContext, speeds, mode, visibility)) {
        return false;
    }

    SIZE          wndSize{width, height};
    POINT         srcPt{0, 0};
    BLENDFUNCTION blend{};
    blend.BlendOp             = AC_SRC_OVER;
    blend.BlendFlags          = 0;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat         = AC_SRC_ALPHA;

    // Passing pptDst = nullptr updates only the layered surface without altering TaskbarDocker position.
    return UpdateLayeredWindow(
               hwnd, nullptr, nullptr, &wndSize, argbDc_, &srcPt, 0, &blend, ULW_ALPHA) != 0;
}

void WidgetRenderer::Paint(HWND                            hwnd,
                           HDC                             targetDc,
                           const model::WidgetWindowState& windowState,
                           const model::DisplayContext&    displayContext,
                           const model::FormattedSpeeds&   speeds,
                           model::DisplayMode              mode,
                           model::SpeedVisibility          visibility) {
    if (hwnd == nullptr || targetDc == nullptr) {
        return;
    }

    RECT clientRect{};
    if (!GetClientRect(hwnd, &clientRect)) {
        clientRect = {0, 0, windowState.widthPx, windowState.heightPx};
    }

    const int width  = clientRect.right - clientRect.left;
    const int height = clientRect.bottom - clientRect.top;
    PaintToDc(targetDc, width, height, displayContext, speeds, mode, visibility);
}

bool WidgetRenderer::PaintToDc(HDC                           targetDc,
                               int                           width,
                               int                           height,
                               const model::DisplayContext&  displayContext,
                               const model::FormattedSpeeds& speeds,
                               model::DisplayMode            mode,
                               model::SpeedVisibility        visibility) {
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

    WidgetLayout layout = ComputeRowLayout(width, height, currentDpi_, visibility);

    const bool isOffline   = (speeds.connectionStatus == model::ConnectionStatus::Offline);
    const bool isLocalOnly = (speeds.connectionStatus == model::ConnectionStatus::LocalOnly);

    const std::wstring rawDown =
        speeds.downloadText.empty() ? std::wstring(L"\x2193 0 B/s") : speeds.downloadText;
    const std::wstring rawUp =
        speeds.uploadText.empty() ? std::wstring(L"\x2191 0 B/s") : speeds.uploadText;

    const SplitRowText downRow = SplitSpeedRow(rawDown);
    const SplitRowText upRow   = SplitSpeedRow(rawUp);

    constexpr UINT kArrowFlags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
    constexpr UINT kValueFlags = DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;

    const COLORREF downArrowCol =
        isOffline ? palette.offlineColor : (isLocalOnly ? palette.warningColor : palette.downloadArrowColor);
    const COLORREF downTextCol =
        isOffline ? palette.offlineColor : (isLocalOnly ? palette.warningColor : palette.downloadColor);
    const COLORREF upArrowCol =
        isOffline ? palette.offlineColor : (isLocalOnly ? palette.warningColor : palette.uploadArrowColor);

    if (visibility != model::SpeedVisibility::UploadOnly) {
        if (!downRow.arrow.empty()) {
            SetTextColor(backBufferDc_, downArrowCol);
            DrawTextW(backBufferDc_,
                      downRow.arrow.c_str(),
                      static_cast<int>(downRow.arrow.size()),
                      &layout.downloadArrow,
                      kArrowFlags);
        }
        SetTextColor(backBufferDc_, downTextCol);
        DrawTextW(backBufferDc_,
                  downRow.value.c_str(),
                  static_cast<int>(downRow.value.size()),
                  &layout.downloadValue,
                  kValueFlags);
    }

    if (visibility != model::SpeedVisibility::DownloadOnly) {
        const SplitRowText& effectiveUp =
            (visibility == model::SpeedVisibility::UploadOnly && (isOffline || isLocalOnly))
                ? downRow
                : upRow;
        if (!effectiveUp.arrow.empty()) {
            SetTextColor(backBufferDc_, upArrowCol);
            DrawTextW(backBufferDc_,
                      effectiveUp.arrow.c_str(),
                      static_cast<int>(effectiveUp.arrow.size()),
                      &layout.uploadArrow,
                      kArrowFlags);
        }
        SetTextColor(backBufferDc_,
                     (visibility == model::SpeedVisibility::UploadOnly && (isOffline || isLocalOnly))
                         ? downTextCol
                         : palette.uploadColor);
        DrawTextW(backBufferDc_,
                  effectiveUp.value.c_str(),
                  static_cast<int>(effectiveUp.value.size()),
                  &layout.uploadValue,
                  kValueFlags);
    }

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
        palette.offlineColor       = RGB(196, 43, 28);
        palette.warningColor       = RGB(178, 108, 0);
        palette.borderColor        = RGB(205, 205, 205);
    } else {
        palette.downloadColor      = RGB(248, 248, 248);
        palette.uploadColor        = RGB(204, 204, 204);
        palette.downloadArrowColor = RGB(118, 205, 255);
        palette.uploadArrowColor   = RGB(130, 224, 158);
        palette.offlineColor       = RGB(255, 118, 118);
        palette.warningColor       = RGB(255, 196, 92);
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

WidgetLayout WidgetRenderer::ComputeRowLayout(int                    width,
                                              int                    height,
                                              int                    dpi,
                                              model::SpeedVisibility visibility) noexcept {
    WidgetLayout layout{};
    if (width <= 0 || height <= 0) {
        return layout;
    }

    const int padX       = std::min(std::max(ScaleByDpi(kBasePadXPx, dpi), 2), width / 4);
    const int padY       = std::min(std::max(ScaleByDpi(kBasePadYPx, dpi), 1), height / 4);
    const int innerLeft  = padX;
    const int innerRight = std::max(innerLeft, width - padX);
    const int innerWidth = innerRight - innerLeft;

    const int arrowWidth = std::min(std::max(ScaleByDpi(kBaseArrowWidthPx, dpi), 8), innerWidth / 3);
    const int valueLeft  = innerLeft + arrowWidth;

    const int topY    = padY;
    const int bottomY = std::max(topY, height - padY);
    const int midY    = topY + (bottomY - topY) / 2;

    if (visibility == model::SpeedVisibility::DownloadOnly) {
        layout.downloadArrow = {innerLeft, topY, valueLeft, bottomY};
        layout.downloadValue = {valueLeft, topY, innerRight, bottomY};
    } else if (visibility == model::SpeedVisibility::UploadOnly) {
        layout.uploadArrow = {innerLeft, topY, valueLeft, bottomY};
        layout.uploadValue = {valueLeft, topY, innerRight, bottomY};
    } else {
        layout.downloadArrow = {innerLeft, topY, valueLeft, midY};
        layout.downloadValue = {valueLeft, topY, innerRight, midY};
        layout.uploadArrow   = {innerLeft, midY, valueLeft, bottomY};
        layout.uploadValue   = {valueLeft, midY, innerRight, bottomY};
    }
    return layout;
}

SplitRowText WidgetRenderer::SplitSpeedRow(const std::wstring& formattedText) {
    SplitRowText split{};
    if (formattedText.empty()) {
        return split;
    }

    const wchar_t first = formattedText[0];
    if (first == L'\x2193' || first == L'\x2191' || first == L'\x00D7' || first == L'!') {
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
    return (backBufferDc_ != nullptr && backBufferBmp_ != nullptr) ||
           (argbDc_ != nullptr && argbBmp_ != nullptr);
}

uint32_t WidgetRenderer::BackBufferAllocCount() const noexcept {
    return bufferAllocCount_;
}

const uint32_t* WidgetRenderer::ArgbPixels() const noexcept {
    return argbPixels_;
}

bool WidgetRenderer::CreateFontsForDpi(int dpi) {
    DestroyFonts();
    currentDpi_ = (dpi > 0) ? dpi : constants::kBaseDpi;

    // 9 pt Segoe UI Semibold with greyscale ANTIALIASED_QUALITY (clean coverage mask & no fringes)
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

bool WidgetRenderer::EnsureArgbSurfaces(int width, int height) {
    if (argbDc_ != nullptr && maskDc_ != nullptr && argbWidth_ == width && argbHeight_ == height) {
        return true;
    }

    DestroyArgbSurfaces();

    if (!CreateTopDownDib32(width, height, argbDc_, argbBmp_, oldArgbBmp_, argbPixels_)) {
        return false;
    }
    if (!CreateTopDownDib32(width, height, maskDc_, maskBmp_, oldMaskBmp_, maskPixels_)) {
        DestroyArgbSurfaces();
        return false;
    }

    argbWidth_  = width;
    argbHeight_ = height;
    return true;
}

void WidgetRenderer::DestroyArgbSurfaces() noexcept {
    if (argbDc_ != nullptr) {
        if (oldArgbBmp_ != nullptr) {
            SelectObject(argbDc_, oldArgbBmp_);
            oldArgbBmp_ = nullptr;
        }
        if (argbBmp_ != nullptr) {
            DeleteObject(argbBmp_);
            argbBmp_ = nullptr;
        }
        DeleteDC(argbDc_);
        argbDc_ = nullptr;
    }
    if (maskDc_ != nullptr) {
        if (oldMaskBmp_ != nullptr) {
            SelectObject(maskDc_, oldMaskBmp_);
            oldMaskBmp_ = nullptr;
        }
        if (maskBmp_ != nullptr) {
            DeleteObject(maskBmp_);
            maskBmp_ = nullptr;
        }
        DeleteDC(maskDc_);
        maskDc_ = nullptr;
    }
    argbPixels_ = nullptr;
    maskPixels_ = nullptr;
    argbWidth_  = 0;
    argbHeight_ = 0;
}

void WidgetRenderer::CompositeMaskedText(const std::wstring& text,
                                         const RECT&         rect,
                                         UINT                drawFlags,
                                         COLORREF            color) {
    if (text.empty() || maskDc_ == nullptr || maskPixels_ == nullptr || argbPixels_ == nullptr) {
        return;
    }

    // Clear glyph coverage mask to pure black inside rect bounds
    const int x0 = std::clamp<int>(rect.left, 0, argbWidth_);
    const int y0 = std::clamp<int>(rect.top, 0, argbHeight_);
    const int x1 = std::clamp<int>(rect.right, 0, argbWidth_);
    const int y1 = std::clamp<int>(rect.bottom, 0, argbHeight_);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }

    for (int y = y0; y < y1; ++y) {
        std::memset(maskPixels_ + y * argbWidth_ + x0, 0, static_cast<size_t>(x1 - x0) * sizeof(uint32_t));
    }

    HGDIOBJ oldFont = (font_ != nullptr) ? SelectObject(maskDc_, font_) : nullptr;
    SetBkMode(maskDc_, TRANSPARENT);
    SetTextColor(maskDc_, RGB(255, 255, 255));
    RECT drawRect = rect;
    DrawTextW(maskDc_, text.c_str(), static_cast<int>(text.size()), &drawRect, drawFlags);
    if (oldFont != nullptr) {
        SelectObject(maskDc_, oldFont);
    }

    const uint32_t fgR = GetRValue(color);
    const uint32_t fgG = GetGValue(color);
    const uint32_t fgB = GetBValue(color);

    // Porter-Duff source-over compositing in premultiplied BGRA space
    for (int y = y0; y < y1; ++y) {
        uint32_t*       dstRow  = argbPixels_ + y * argbWidth_;
        const uint32_t* maskRow = maskPixels_ + y * argbWidth_;
        for (int x = x0; x < x1; ++x) {
            const uint32_t cov = (maskRow[x] >> 16) & 0xFFu;
            if (cov == 0u) {
                continue;
            }

            const uint32_t srcR = (fgR * cov + 127u) / 255u;
            const uint32_t srcG = (fgG * cov + 127u) / 255u;
            const uint32_t srcB = (fgB * cov + 127u) / 255u;
            const uint32_t invA = 255u - cov;

            const uint32_t dst  = dstRow[x];
            const uint32_t dstA = (dst >> 24) & 0xFFu;
            const uint32_t dstR = (dst >> 16) & 0xFFu;
            const uint32_t dstG = (dst >> 8) & 0xFFu;
            const uint32_t dstB = dst & 0xFFu;

            const uint32_t outA = std::min<uint32_t>(255u, cov + (dstA * invA + 127u) / 255u);
            const uint32_t outR = std::min<uint32_t>(255u, srcR + (dstR * invA + 127u) / 255u);
            const uint32_t outG = std::min<uint32_t>(255u, srcG + (dstG * invA + 127u) / 255u);
            const uint32_t outB = std::min<uint32_t>(255u, srcB + (dstB * invA + 127u) / 255u);

            dstRow[x] = (outA << 24) | (outR << 16) | (outG << 8) | outB;
        }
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
