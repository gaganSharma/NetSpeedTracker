#include "netspeed/ui/FlyoutMenu.h"

#include "netspeed/core/Constants.h"
#include "netspeed/telemetry/TelemetryEngine.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace netspeed::ui {

namespace {

constexpr int kBaseFlyoutWidth  = 288;
constexpr int kBaseFlyoutHeight = 284;
constexpr int kBaseAnchorGap    = 8;

constexpr DWORD kDwmwaUseImmersiveDarkMode   = 20;
constexpr DWORD kDwmwaWindowCornerPreference = 33;
constexpr DWORD kDwmwcpRound                 = 2;

int ScaleByDpi(int baseValue, int dpi) noexcept {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    return (baseValue * effectiveDpi + (constants::kBaseDpi / 2)) / constants::kBaseDpi;
}

bool PointInRect(int x, int y, const RECT& r) noexcept {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed =
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    return wide;
}

HFONT CreateUiFont(int pointSize, int dpi, int weight) {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    LOGFONTW  lf{};
    lf.lfHeight         = -((pointSize * effectiveDpi + 36) / 72);
    lf.lfWeight         = weight;
    lf.lfCharSet        = DEFAULT_CHARSET;
    lf.lfOutPrecision   = OUT_DEFAULT_PRECIS;
    lf.lfClipPrecision  = CLIP_DEFAULT_PRECIS;
    lf.lfQuality        = CLEARTYPE_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
    lstrcpynW(lf.lfFaceName, L"Segoe UI", LF_FACESIZE);
    return CreateFontIndirectW(&lf);
}

void DrawRoundedPanel(HDC      dc,
                      const RECT& r,
                      int      radius,
                      COLORREF fillColor,
                      COLORREF borderColor) {
    HBRUSH brush    = CreateSolidBrush(fillColor);
    HPEN   pen      = CreatePen(PS_SOLID, 1, borderColor);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen   = SelectObject(dc, pen);

    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);

    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
}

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

    const size_t count = samples.size();
    std::vector<POINT> pts;
    pts.reserve(count);

    for (size_t i = 0; i < count; ++i) {
        const double val   = (std::isfinite(samples[i]) && samples[i] > 0.0) ? samples[i] : 0.0;
        const double norm  = std::clamp(val / maxScale, 0.0, 1.0);
        const int    px    = plotRect.left +
                             static_cast<int>((static_cast<double>(i) / static_cast<double>(count - 1)) *
                                              static_cast<double>(plotW - 1));
        const int    py    = plotRect.bottom - 1 -
                             static_cast<int>(std::lround(norm * static_cast<double>(plotH - 2)));
        pts.push_back(POINT{px, py});
    }

    HPEN    pen    = CreatePen(PS_SOLID, penWidth, lineColor);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    Polyline(dc, pts.data(), static_cast<int>(pts.size()));
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

} // namespace

FlyoutMenu::~FlyoutMenu() {
    Shutdown();
}

bool FlyoutMenu::Initialize(HINSTANCE instance, ActionCallback onAction) {
    onAction_ = std::move(onAction);

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(WNDCLASSEXW);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = &FlyoutMenu::StaticWndProc;
    wc.hInstance     = instance;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = constants::kFlyoutWindowClassName;

    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    const FlyoutSize size = ComputeScaledSize(constants::kBaseDpi);
    hwnd_                 = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
                                            constants::kFlyoutWindowClassName,
                                            L"NetSpeedTaskbar Flyout",
                                            WS_POPUP,
                                            0,
                                            0,
                                            size.width,
                                            size.height,
                                            nullptr,
                                            nullptr,
                                            instance,
                                            this);
    return hwnd_ != nullptr;
}

void FlyoutMenu::Shutdown() noexcept {
    visible_ = false;
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
    DestroyFonts();
}

bool FlyoutMenu::ShowAnchored(const RECT& widgetScreenRect, const FlyoutViewModel& viewModel) {
    if (hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return false;
    }

    viewModel_         = viewModel;
    viewModel_.hovered = FlyoutAction::None;

    const int        dpi  = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    const FlyoutSize size = ComputeScaledSize(dpi);
    layout_               = ComputeLayout(size.width, size.height, dpi);

    EnsureFonts(dpi);
    ApplyDwmAppearance(viewModel_.theme);

    RECT     workArea{0, 0, 1920, 1040};
    POINT    anchorRef{(widgetScreenRect.left + widgetScreenRect.right) / 2,
                       (widgetScreenRect.top + widgetScreenRect.bottom) / 2};
    HMONITOR monitor = MonitorFromPoint(anchorRef, MONITOR_DEFAULTTONEAREST);
    if (monitor != nullptr) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(MONITORINFO);
        if (GetMonitorInfoW(monitor, &mi)) {
            workArea = mi.rcWork;
        }
    }

    const POINT pos = ComputeAnchorPosition(widgetScreenRect, workArea, size.width, size.height, dpi);

    SetWindowPos(hwnd_,
                 HWND_TOPMOST,
                 pos.x,
                 pos.y,
                 size.width,
                 size.height,
                 SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd_);
    visible_ = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void FlyoutMenu::Hide() noexcept {
    if (visible_) {
        lastHideTickMs_ = GetTickCount64();
    }
    visible_           = false;
    trackingMouse_     = false;
    viewModel_.hovered = FlyoutAction::None;
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        ShowWindow(hwnd_, SW_HIDE);
    }
}

void FlyoutMenu::UpdateState(const FlyoutViewModel& viewModel) {
    const FlyoutAction prevHover = viewModel_.hovered;
    const auto         prevTheme = viewModel_.theme;
    const int          prevDpi   = viewModel_.dpiScale;

    viewModel_         = viewModel;
    viewModel_.hovered = prevHover;

    if (!visible_ || hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }

    if (viewModel_.theme != prevTheme) {
        ApplyDwmAppearance(viewModel_.theme);
    }
    if (viewModel_.dpiScale > 0 && viewModel_.dpiScale != prevDpi) {
        EnsureFonts(viewModel_.dpiScale);
    }

    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool FlyoutMenu::IsVisible() const noexcept {
    return visible_ && hwnd_ != nullptr && IsWindowVisible(hwnd_) != 0;
}

bool FlyoutMenu::WasJustDismissed(uint64_t withinMs) const noexcept {
    if (lastHideTickMs_ == 0) {
        return false;
    }
    const uint64_t now = GetTickCount64();
    return (now >= lastHideTickMs_) && ((now - lastHideTickMs_) <= withinMs);
}

HWND FlyoutMenu::GetHwnd() const noexcept {
    return hwnd_;
}

FlyoutSize FlyoutMenu::ComputeScaledSize(int dpi) noexcept {
    return FlyoutSize{ScaleByDpi(kBaseFlyoutWidth, dpi), ScaleByDpi(kBaseFlyoutHeight, dpi)};
}

POINT FlyoutMenu::ComputeAnchorPosition(const RECT& widgetScreenRect,
                                        const RECT& workArea,
                                        int         flyoutWidth,
                                        int         flyoutHeight,
                                        int         dpi) noexcept {
    const int gap = ScaleByDpi(kBaseAnchorGap, dpi);

    // Horizontally center over the widget, then clamp cleanly inside monitor work area.
    const int widgetCenterX = (widgetScreenRect.left + widgetScreenRect.right) / 2;
    int       x             = widgetCenterX - (flyoutWidth / 2);

    // Prefer opening above the widget (bottom taskbar); open below if near the top edge.
    int y = widgetScreenRect.top - flyoutHeight - gap;
    if (y < workArea.top + gap) {
        y = widgetScreenRect.bottom + gap;
    }

    const int minX = workArea.left + gap;
    const int maxX = std::max<int>(minX, workArea.right - flyoutWidth - gap);
    const int minY = workArea.top + gap;
    const int maxY = std::max<int>(minY, workArea.bottom - flyoutHeight - gap);

    x = std::clamp<int>(x, minX, maxX);
    y = std::clamp<int>(y, minY, maxY);
    return POINT{x, y};
}

FlyoutLayout FlyoutMenu::ComputeLayout(int width, int height, int dpi) noexcept {
    FlyoutLayout layout{};
    if (width <= 0 || height <= 0) {
        return layout;
    }

    const int pad   = ScaleByDpi(12, dpi);
    const int gap   = ScaleByDpi(8, dpi);
    const int inner = std::max(width - 2 * pad, 40);

    // 1. Header bar
    const int headerH = ScaleByDpi(24, dpi);
    int       y       = pad;
    layout.headerRect = {pad, y, width - pad, y + headerH};
    y += headerH + gap;

    // 2. Two metric cards side by side (Download | Upload)
    const int cardW     = (inner - gap) / 2;
    const int cardH     = ScaleByDpi(68, dpi);
    layout.downloadCard = {pad, y, pad + cardW, y + cardH};
    layout.uploadCard   = {pad + cardW + gap, y, width - pad, y + cardH};
    y += cardH + gap;

    // 3. 60-second sparkline graph card
    const int graphH = ScaleByDpi(64, dpi);
    layout.graphCard = {pad, y, width - pad, y + graphH};
    const int plotPadX = ScaleByDpi(8, dpi);
    const int plotPadT = ScaleByDpi(18, dpi);
    const int plotPadB = ScaleByDpi(6, dpi);
    layout.graphPlotRect = {layout.graphCard.left + plotPadX,
                            layout.graphCard.top + plotPadT,
                            layout.graphCard.right - plotPadX,
                            layout.graphCard.bottom - plotPadB};
    y += graphH + gap;

    // 4. Segmented quick-toggle row: [Docked | Floating]   [B/s | bps]
    const int btnH     = ScaleByDpi(28, dpi);
    const int groupGap = ScaleByDpi(8, dpi);
    const int groupW   = (inner - groupGap) / 2;
    const int halfGrp  = (groupW - 2) / 2;

    layout.modeDockedBtn   = {pad, y, pad + halfGrp, y + btnH};
    layout.modeFloatingBtn = {pad + halfGrp + 2, y, pad + groupW, y + btnH};

    const int rightGroupX = pad + groupW + groupGap;
    const int rightGroupW = (width - pad) - rightGroupX;
    const int rightHalf   = (rightGroupW - 2) / 2;
    layout.unitBytesBtn   = {rightGroupX, y, rightGroupX + rightHalf, y + btnH};
    layout.unitBitsBtn    = {rightGroupX + rightHalf + 2, y, width - pad, y + btnH};
    y += btnH + gap;

    // 5. Footer action row: [Reset Stats]   [Exit]
    const int footerH = std::max(ScaleByDpi(28, dpi), std::min(height - y - pad, ScaleByDpi(32, dpi)));
    const int exitW   = ScaleByDpi(76, dpi);
    layout.resetBtn   = {pad, y, width - pad - exitW - gap, y + footerH};
    layout.exitBtn    = {width - pad - exitW, y, width - pad, y + footerH};

    return layout;
}

FlyoutAction FlyoutMenu::HitTest(int x, int y, const FlyoutLayout& layout) noexcept {
    if (PointInRect(x, y, layout.modeDockedBtn)) {
        return FlyoutAction::ModeDocked;
    }
    if (PointInRect(x, y, layout.modeFloatingBtn)) {
        return FlyoutAction::ModeFloating;
    }
    if (PointInRect(x, y, layout.unitBytesBtn)) {
        return FlyoutAction::UnitBytes;
    }
    if (PointInRect(x, y, layout.unitBitsBtn)) {
        return FlyoutAction::UnitBits;
    }
    if (PointInRect(x, y, layout.resetBtn)) {
        return FlyoutAction::ResetStats;
    }
    if (PointInRect(x, y, layout.exitBtn)) {
        return FlyoutAction::Exit;
    }
    return FlyoutAction::None;
}

FlyoutPalette FlyoutMenu::GetPaletteForTheme(model::SystemTheme theme) noexcept {
    FlyoutPalette p{};
    if (theme == model::SystemTheme::Light) {
        p.background     = RGB(243, 243, 243);
        p.cardBackground = RGB(255, 255, 255);
        p.cardBorder     = RGB(224, 224, 224);
        p.windowBorder   = RGB(200, 200, 200);
        p.textPrimary    = RGB(24, 24, 24);
        p.textSecondary  = RGB(96, 96, 96);
        p.downloadAccent = RGB(0, 103, 192);
        p.uploadAccent   = RGB(16, 124, 65);
        p.buttonBg       = RGB(234, 234, 234);
        p.buttonHover    = RGB(220, 220, 220);
        p.buttonActive   = RGB(0, 103, 192);
        p.buttonActiveTx = RGB(255, 255, 255);
        p.dangerHover    = RGB(196, 43, 28);
        p.gridLine       = RGB(230, 230, 230);
    }
    return p;
}

bool FlyoutMenu::PaintToDc(HDC                    targetDc,
                           int                    width,
                           int                    height,
                           const FlyoutViewModel& viewModel) {
    if (targetDc == nullptr || width <= 0 || height <= 0) {
        return false;
    }

    const int dpi = (viewModel.dpiScale > 0) ? viewModel.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);

    HDC memDc = CreateCompatibleDC(targetDc);
    if (memDc == nullptr) {
        return false;
    }

    HBITMAP memBmp = CreateCompatibleBitmap(targetDc, width, height);
    if (memBmp == nullptr) {
        DeleteDC(memDc);
        return false;
    }

    HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

    const FlyoutPalette pal    = GetPaletteForTheme(viewModel.theme);
    const FlyoutLayout  layout = ComputeLayout(width, height, dpi);
    const int           radius = ScaleByDpi(8, dpi);
    const int           btnRad = ScaleByDpi(6, dpi);

    // Background & outer border
    const RECT fullRect{0, 0, width, height};
    HBRUSH     bgBrush = CreateSolidBrush(pal.background);
    FillRect(memDc, &fullRect, bgBrush);
    DeleteObject(bgBrush);

    HBRUSH borderBrush = CreateSolidBrush(pal.windowBorder);
    FrameRect(memDc, &fullRect, borderBrush);
    DeleteObject(borderBrush);

    SetBkMode(memDc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(memDc, titleFont_);

    const cli::DashboardStats emptyStats{};
    const cli::DashboardStats& stats = (viewModel.stats != nullptr) ? *viewModel.stats : emptyStats;

    // 1. Header: title on left, uptime + mode on right
    {
        RECT leftRect = layout.headerRect;
        SetTextColor(memDc, pal.textPrimary);
        DrawTextW(memDc,
                  L"NetSpeedTaskbar",
                  -1,
                  &leftRect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        SelectObject(memDc, smallFont_);
        SetTextColor(memDc, pal.textSecondary);
        const std::wstring uptimeW =
            Utf8ToWide(cli::DashboardStats::FormatUptime(stats.UptimeSeconds()));
        RECT rightRect = layout.headerRect;
        DrawTextW(memDc,
                  uptimeW.c_str(),
                  static_cast<int>(uptimeW.size()),
                  &rightRect,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    // Helper for drawing Download / Upload cards
    auto drawMetricCard = [&](const RECT&         cardRect,
                              const std::wstring& title,
                              COLORREF            accent,
                              double              currBps,
                              double              peakBps,
                              uint64_t            totalBytes) {
        DrawRoundedPanel(memDc, cardRect, radius, pal.cardBackground, pal.cardBorder);

        const int insetX = ScaleByDpi(10, dpi);
        const int insetY = ScaleByDpi(6, dpi);
        const int row1H  = ScaleByDpi(16, dpi);
        const int row2H  = ScaleByDpi(24, dpi);

        RECT rTitle{cardRect.left + insetX,
                    cardRect.top + insetY,
                    cardRect.right - insetX,
                    cardRect.top + insetY + row1H};
        SelectObject(memDc, smallFont_);
        SetTextColor(memDc, accent);
        DrawTextW(memDc,
                  title.c_str(),
                  static_cast<int>(title.size()),
                  &rTitle,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        const std::wstring currStr =
            telemetry::TelemetryEngine::FormatSpeed(currBps, viewModel.speedUnit);
        RECT rVal{cardRect.left + insetX, rTitle.bottom, cardRect.right - insetX, rTitle.bottom + row2H};
        SelectObject(memDc, valueFont_);
        SetTextColor(memDc, pal.textPrimary);
        DrawTextW(memDc,
                  currStr.c_str(),
                  static_cast<int>(currStr.size()),
                  &rVal,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        const std::wstring peakStr =
            telemetry::TelemetryEngine::FormatSpeed(peakBps, viewModel.speedUnit);
        const std::wstring totStr = Utf8ToWide(cli::DashboardStats::FormatByteTotal(totalBytes));
        const std::wstring subStr = L"Pk " + peakStr + L" \x00B7 " + totStr;

        RECT rSub{cardRect.left + insetX, rVal.bottom, cardRect.right - insetX, cardRect.bottom - insetY};
        SelectObject(memDc, smallFont_);
        SetTextColor(memDc, pal.textSecondary);
        DrawTextW(memDc,
                  subStr.c_str(),
                  static_cast<int>(subStr.size()),
                  &rSub,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    };

    drawMetricCard(layout.downloadCard,
                   L"\x2193 DOWNLOAD",
                   pal.downloadAccent,
                   stats.LatestDownloadBps(),
                   stats.PeakDownloadBps(),
                   stats.TotalDownloadedBytes());

    drawMetricCard(layout.uploadCard,
                   L"\x2191 UPLOAD",
                   pal.uploadAccent,
                   stats.LatestUploadBps(),
                   stats.PeakUploadBps(),
                   stats.TotalUploadedBytes());

    // 3. 60-second sparkline graph card
    {
        DrawRoundedPanel(memDc, layout.graphCard, radius, pal.cardBackground, pal.cardBorder);

        const int insetX = ScaleByDpi(8, dpi);
        const int insetY = ScaleByDpi(3, dpi);
        RECT      rLbl{layout.graphCard.left + insetX,
                       layout.graphCard.top + insetY,
                       layout.graphCard.right - insetX,
                       layout.graphPlotRect.top};

        const auto downHist = stats.DownloadHistory();
        const auto upHist   = stats.UploadHistory();

        double maxScale = 1024.0;
        for (double v : downHist) {
            if (std::isfinite(v) && v > maxScale) {
                maxScale = v;
            }
        }
        for (double v : upHist) {
            if (std::isfinite(v) && v > maxScale) {
                maxScale = v;
            }
        }

        SelectObject(memDc, smallFont_);
        SetTextColor(memDc, pal.textSecondary);
        DrawTextW(memDc,
                  L"Live Activity (60s)",
                  -1,
                  &rLbl,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        const std::wstring scaleLbl =
            L"Max " + telemetry::TelemetryEngine::FormatSpeed(maxScale, viewModel.speedUnit);
        DrawTextW(memDc,
                  scaleLbl.c_str(),
                  static_cast<int>(scaleLbl.size()),
                  &rLbl,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        // Midline & baseline grid
        HPEN    gridPen = CreatePen(PS_SOLID, 1, pal.gridLine);
        HGDIOBJ oldPen  = SelectObject(memDc, gridPen);
        const int midY  = (layout.graphPlotRect.top + layout.graphPlotRect.bottom) / 2;
        MoveToEx(memDc, layout.graphPlotRect.left, midY, nullptr);
        LineTo(memDc, layout.graphPlotRect.right, midY);
        MoveToEx(memDc, layout.graphPlotRect.left, layout.graphPlotRect.bottom - 1, nullptr);
        LineTo(memDc, layout.graphPlotRect.right, layout.graphPlotRect.bottom - 1);
        SelectObject(memDc, oldPen);
        DeleteObject(gridPen);

        const int lineW = std::max(ScaleByDpi(2, dpi), 1);
        DrawSparklineSeries(memDc, layout.graphPlotRect, upHist, maxScale, pal.uploadAccent, 1);
        DrawSparklineSeries(memDc, layout.graphPlotRect, downHist, maxScale, pal.downloadAccent, lineW);
    }

    // Helper for drawing interactive buttons
    auto drawButton = [&](const RECT&         r,
                          const std::wstring& text,
                          bool                isActive,
                          bool                isHovered,
                          bool                isDanger) {
        COLORREF fill = pal.buttonBg;
        COLORREF tx   = pal.textPrimary;
        if (isActive) {
            fill = pal.buttonActive;
            tx   = pal.buttonActiveTx;
        } else if (isHovered) {
            fill = isDanger ? pal.dangerHover : pal.buttonHover;
            tx   = isDanger ? RGB(255, 255, 255) : pal.textPrimary;
        }

        DrawRoundedPanel(memDc, r, btnRad, fill, isActive ? fill : pal.cardBorder);
        SelectObject(memDc, labelFont_);
        SetTextColor(memDc, tx);
        RECT textRect = r;
        DrawTextW(memDc,
                  text.c_str(),
                  static_cast<int>(text.size()),
                  &textRect,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    };

    drawButton(layout.modeDockedBtn,
               L"Docked",
               viewModel.displayMode == model::DisplayMode::Docked,
               viewModel.hovered == FlyoutAction::ModeDocked,
               false);
    drawButton(layout.modeFloatingBtn,
               L"Floating",
               viewModel.displayMode == model::DisplayMode::Floating,
               viewModel.hovered == FlyoutAction::ModeFloating,
               false);
    drawButton(layout.unitBytesBtn,
               L"B/s",
               viewModel.speedUnit == model::SpeedUnit::BytesPerSec,
               viewModel.hovered == FlyoutAction::UnitBytes,
               false);
    drawButton(layout.unitBitsBtn,
               L"bps",
               viewModel.speedUnit == model::SpeedUnit::BitsPerSec,
               viewModel.hovered == FlyoutAction::UnitBits,
               false);
    drawButton(layout.resetBtn,
               L"Reset Stats",
               false,
               viewModel.hovered == FlyoutAction::ResetStats,
               false);
    drawButton(layout.exitBtn,
               L"Exit",
               false,
               viewModel.hovered == FlyoutAction::Exit,
               true);

    SelectObject(memDc, oldFont);

    const bool ok = BitBlt(targetDc, 0, 0, width, height, memDc, 0, 0, SRCCOPY) != 0;

    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);
    return ok;
}

bool FlyoutMenu::EnsureFonts(int dpi) {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    if (fontDpi_ == effectiveDpi && titleFont_ != nullptr) {
        return true;
    }

    DestroyFonts();
    fontDpi_   = effectiveDpi;
    titleFont_ = CreateUiFont(10, effectiveDpi, FW_SEMIBOLD);
    valueFont_ = CreateUiFont(12, effectiveDpi, FW_BOLD);
    labelFont_ = CreateUiFont(9, effectiveDpi, FW_SEMIBOLD);
    smallFont_ = CreateUiFont(8, effectiveDpi, FW_NORMAL);
    return titleFont_ != nullptr && valueFont_ != nullptr && labelFont_ != nullptr &&
           smallFont_ != nullptr;
}

void FlyoutMenu::DestroyFonts() noexcept {
    auto del = [](HFONT& f) {
        if (f != nullptr) {
            DeleteObject(f);
            f = nullptr;
        }
    };
    del(titleFont_);
    del(valueFont_);
    del(labelFont_);
    del(smallFont_);
    fontDpi_ = 0;
}

void FlyoutMenu::ApplyDwmAppearance(model::SystemTheme theme) const {
    if (hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }
    const DWORD cornerPref  = kDwmwcpRound;
    const BOOL  useDarkMode = (theme == model::SystemTheme::Dark) ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd_, kDwmwaWindowCornerPreference, &cornerPref, sizeof(cornerPref));
    DwmSetWindowAttribute(hwnd_, kDwmwaUseImmersiveDarkMode, &useDarkMode, sizeof(useDarkMode));
}

void FlyoutMenu::UpdateHover(int x, int y) {
    const FlyoutAction hit = HitTest(x, y, layout_);
    if (hit != viewModel_.hovered) {
        viewModel_.hovered = hit;
        if (hwnd_ != nullptr && IsWindow(hwnd_)) {
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
}

LRESULT CALLBACK FlyoutMenu::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    FlyoutMenu* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self     = static_cast<FlyoutMenu*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) {
            self->hwnd_ = hwnd;
        }
    } else {
        self = reinterpret_cast<FlyoutMenu*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT FlyoutMenu::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC         dc = BeginPaint(hwnd, &ps);
            if (dc != nullptr) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                PaintToDc(dc, rc.right - rc.left, rc.bottom - rc.top, viewModel_);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }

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

        case WM_LBUTTONUP: {
            const int          x      = static_cast<short>(LOWORD(lParam));
            const int          y      = static_cast<short>(HIWORD(lParam));
            const FlyoutAction action = HitTest(x, y, layout_);
            if (action != FlyoutAction::None && onAction_) {
                onAction_(action);
            }
            return 0;
        }

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                Hide();
                return 0;
            }
            break;

        case WM_ACTIVATE:
            // Auto-dismiss when the user clicks anywhere outside the flyout.
            if (LOWORD(wParam) == WA_INACTIVE) {
                Hide();
                return 0;
            }
            break;

        default:
            break;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace netspeed::ui
