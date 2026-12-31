#include "netspeed/ui/FlyoutMenu.h"

#include "netspeed/core/Constants.h"
#include "netspeed/telemetry/NetworkActivityMonitor.h"
#include "netspeed/telemetry/TelemetryEngine.h"
#include "resource.h"

#include <algorithm>
#include <cmath>

namespace netspeed::ui {

namespace {

constexpr int   kBaseFlyoutWidth        = 304;
constexpr int   kBaseFlyoutHeight       = 312;
constexpr int   kBaseSidebarWidth       = 176;
constexpr int   kBaseAnchorGap          = 8;
constexpr int   kBaseActivityDomainRowH = 28;
constexpr int   kBaseActivityAppRowH    = 46;
constexpr int   kBaseActivityConnRowH   = 26;
constexpr int   kBaseSectionHeaderH     = 20;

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

void DrawRoundedPanel(HDC         dc,
                      const RECT& r,
                      int         radius,
                      COLORREF    fillColor,
                      COLORREF    borderColor) {
    HBRUSH  brush    = CreateSolidBrush(fillColor);
    HPEN    pen      = CreatePen(PS_SOLID, 1, borderColor);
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

} // namespace

FlyoutMenu::~FlyoutMenu() {
    Shutdown();
}

bool FlyoutMenu::Initialize(HINSTANCE             instance,
                            ActionCallback        onAction,
                            BoundsChangedCallback onBoundsChanged,
                            model::DashboardMode  initialMode) {
    instance_        = instance;
    onAction_        = std::move(onAction);
    onBoundsChanged_ = std::move(onBoundsChanged);

    auto* appIconBig = static_cast<HICON>(LoadImageW(instance,
                                                     MAKEINTRESOURCEW(IDI_APP_ICON),
                                                     IMAGE_ICON,
                                                     GetSystemMetrics(SM_CXICON),
                                                     GetSystemMetrics(SM_CYICON),
                                                     LR_SHARED));
    auto* appIconSmall = static_cast<HICON>(LoadImageW(instance,
                                                       MAKEINTRESOURCEW(IDI_APP_ICON),
                                                       IMAGE_ICON,
                                                       GetSystemMetrics(SM_CXSMICON),
                                                       GetSystemMetrics(SM_CYSMICON),
                                                       LR_SHARED));

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(WNDCLASSEXW);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = &FlyoutMenu::StaticWndProc;
    wc.hInstance     = instance;
    wc.hIcon         = appIconBig;
    wc.hIconSm       = appIconSmall;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = constants::kFlyoutWindowClassName;

    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    return CreateHostWindow(initialMode);
}

bool FlyoutMenu::CreateHostWindow(model::DashboardMode mode) {
    if (instance_ == nullptr) {
        return false;
    }

    if (windowMode_ == model::DashboardMode::AppWindow) {
        NotifyAppWindowBounds();
    }
    DestroyHostWindow();

    const bool  isAppWindow = (mode == model::DashboardMode::AppWindow);
    const DWORD exStyle =
        isAppWindow ? WS_EX_APPWINDOW : (WS_EX_TOOLWINDOW | WS_EX_TOPMOST);
    const DWORD style =
        isAppWindow ? (WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN) : (WS_POPUP | WS_CLIPCHILDREN);
    const wchar_t* title =
        isAppWindow ? L"NetSpeedTaskbar \x2014 Network Dashboard" : L"NetSpeedTaskbar Flyout";

    const FlyoutSize size = isAppWindow
                                ? FlyoutSize{constants::kDefaultAppWindowWidth,
                                             constants::kDefaultAppWindowHeight}
                                : ComputeScaledSize(constants::kBaseDpi);

    windowMode_ = mode;
    hwnd_       = CreateWindowExW(exStyle,
                                  constants::kFlyoutWindowClassName,
                                  title,
                                  style,
                                  0,
                                  0,
                                  size.width,
                                  size.height,
                                  nullptr,
                                  nullptr,
                                  instance_,
                                  this);
    if (hwnd_ == nullptr) {
        return false;
    }

    if (isAppWindow) {
        auto* iconBig = static_cast<HICON>(LoadImageW(instance_,
                                                      MAKEINTRESOURCEW(IDI_APP_ICON),
                                                      IMAGE_ICON,
                                                      GetSystemMetrics(SM_CXICON),
                                                      GetSystemMetrics(SM_CYICON),
                                                      LR_SHARED));
        auto* iconSmall = static_cast<HICON>(LoadImageW(instance_,
                                                        MAKEINTRESOURCEW(IDI_APP_ICON),
                                                        IMAGE_ICON,
                                                        GetSystemMetrics(SM_CXSMICON),
                                                        GetSystemMetrics(SM_CYSMICON),
                                                        LR_SHARED));
        if (iconBig != nullptr) {
            SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(iconBig));
        }
        if (iconSmall != nullptr) {
            SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(iconSmall));
        }
    }

    return true;
}

void FlyoutMenu::DestroyHostWindow() noexcept {
    trackingMouse_ = false;
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

void FlyoutMenu::Shutdown() noexcept {
    visible_ = false;
    DestroyHostWindow();
    DestroyFonts();
}

bool FlyoutMenu::ShowAnchored(const RECT& widgetScreenRect, const FlyoutViewModel& viewModel) {
    FlyoutViewModel flyoutVm = viewModel;
    flyoutVm.dashboardMode   = model::DashboardMode::Flyout;
    return ShowForMode(widgetScreenRect, flyoutVm, AppWindowBounds{});
}

bool FlyoutMenu::ShowForMode(const RECT&            widgetScreenRect,
                             const FlyoutViewModel& viewModel,
                             const AppWindowBounds& savedAppBounds) {
    if (hwnd_ == nullptr || !IsWindow(hwnd_) || windowMode_ != viewModel.dashboardMode) {
        if (!CreateHostWindow(viewModel.dashboardMode)) {
            return false;
        }
    }

    const model::ActivityViewMode prevActView = viewModel_.activityView;
    const model::ActivityFilter   prevActFlt  = viewModel_.activityFilter;
    viewModel_                                = viewModel;
    if (viewModel_.dashboardMode == model::DashboardMode::Flyout) {
        viewModel_.activeTab = model::DashboardTab::Network;
    }
    viewModel_.hovered        = {};
    viewModel_.activityView   = prevActView;
    viewModel_.activityFilter = prevActFlt;
    viewModel_.activityScroll = 0;

    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);
    ApplyDwmAppearance(viewModel_.theme);

    RECT  workArea{0, 0, 1920, 1040};
    POINT anchorRef{(widgetScreenRect.left + widgetScreenRect.right) / 2,
                    (widgetScreenRect.top + widgetScreenRect.bottom) / 2};
    if (viewModel_.dashboardMode == model::DashboardMode::AppWindow &&
        savedAppBounds.x != constants::kUnsetWindowCoord &&
        savedAppBounds.y != constants::kUnsetWindowCoord) {
        anchorRef = POINT{savedAppBounds.x, savedAppBounds.y};
    }

    HMONITOR monitor = MonitorFromPoint(anchorRef, MONITOR_DEFAULTTONEAREST);
    if (monitor != nullptr) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(MONITORINFO);
        if (GetMonitorInfoW(monitor, &mi)) {
            workArea = mi.rcWork;
        }
    }

    if (viewModel_.dashboardMode == model::DashboardMode::AppWindow) {
        const RECT appRect = ComputeAppWindowRect(savedAppBounds, workArea, dpi);
        SetWindowPos(hwnd_,
                     HWND_NOTOPMOST,
                     appRect.left,
                     appRect.top,
                     appRect.right - appRect.left,
                     appRect.bottom - appRect.top,
                     SWP_SHOWWINDOW);
        if (IsIconic(hwnd_) != FALSE) {
            ShowWindow(hwnd_, SW_RESTORE);
        }
    } else {
        const FlyoutSize size = ComputeScaledSize(dpi);
        const POINT      pos =
            ComputeAnchorPosition(widgetScreenRect, workArea, size.width, size.height, dpi);
        SetWindowPos(hwnd_, HWND_TOPMOST, pos.x, pos.y, size.width, size.height, SWP_SHOWWINDOW);
    }

    RecalculateLayoutFromClient();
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
    viewModel_.hovered = {};
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        ShowWindow(hwnd_, SW_HIDE);
    }
}

void FlyoutMenu::UpdateState(const FlyoutViewModel& viewModel) {
    const FlyoutHitResult         prevHover     = viewModel_.hovered;
    const auto                    prevTheme     = viewModel_.theme;
    const int                     prevDpi       = viewModel_.dpiScale;
    const auto                    prevTab       = viewModel_.activeTab;
    const model::ActivityViewMode prevActView   = viewModel_.activityView;
    const model::ActivityFilter   prevActFilter = viewModel_.activityFilter;
    const int                     prevActScroll = viewModel_.activityScroll;

    viewModel_                = viewModel;
    viewModel_.hovered        = prevHover;
    viewModel_.activityView   = prevActView;
    viewModel_.activityFilter = prevActFilter;
    viewModel_.activityScroll = (viewModel_.activeTab == prevTab) ? prevActScroll : 0;

    if (!visible_ || hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }

    if (viewModel_.theme != prevTheme) {
        ApplyDwmAppearance(viewModel_.theme);
    }
    if (viewModel_.dpiScale > 0 && viewModel_.dpiScale != prevDpi) {
        EnsureFonts(viewModel_.dpiScale);
    }

    RecalculateLayoutFromClient();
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

model::DashboardMode FlyoutMenu::CurrentMode() const noexcept {
    return windowMode_;
}

RECT FlyoutMenu::ComputeAppWindowRect(const AppWindowBounds& desired,
                                      const RECT&            workArea,
                                      int                    dpi) noexcept {
    const int minW  = ScaleByDpi(constants::kMinAppWindowWidth, dpi);
    const int minH  = ScaleByDpi(constants::kMinAppWindowHeight, dpi);
    const int workW = std::max<int>(workArea.right - workArea.left, minW);
    const int workH = std::max<int>(workArea.bottom - workArea.top, minH);

    const bool unset = (desired.x == constants::kUnsetWindowCoord ||
                        desired.y == constants::kUnsetWindowCoord);

    int w = unset ? ScaleByDpi(desired.width, dpi) : desired.width;
    int h = unset ? ScaleByDpi(desired.height, dpi) : desired.height;
    w     = std::clamp<int>(w, minW, workW);
    h     = std::clamp<int>(h, minH, workH);

    int x = unset ? (workArea.left + (workW - w) / 2) : desired.x;
    int y = unset ? (workArea.top + (workH - h) / 2) : desired.y;

    const int maxX = std::max<int>(workArea.left, workArea.right - w);
    const int maxY = std::max<int>(workArea.top, workArea.bottom - h);
    x              = std::clamp<int>(x, workArea.left, maxX);
    y              = std::clamp<int>(y, workArea.top, maxY);

    return RECT{x, y, x + w, y + h};
}

FlyoutSize FlyoutMenu::ComputeScaledSize(int dpi) noexcept {
    return FlyoutSize{ScaleByDpi(kBaseFlyoutWidth, dpi), ScaleByDpi(kBaseFlyoutHeight, dpi)};
}

POINT FlyoutMenu::ComputeAnchorPosition(const RECT& widgetScreenRect,
                                        const RECT& workArea,
                                        int         flyoutWidth,
                                        int         flyoutHeight,
                                        int         dpi) noexcept {
    const int gap           = ScaleByDpi(kBaseAnchorGap, dpi);
    const int widgetCenterX = (widgetScreenRect.left + widgetScreenRect.right) / 2;
    int       x             = widgetCenterX - (flyoutWidth / 2);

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

FlyoutLayout FlyoutMenu::ComputeLayout(int                  width,
                                       int                  height,
                                       int                  dpi,
                                       model::DashboardMode dashboardMode,
                                       model::DashboardTab  activeTab) noexcept {
    FlyoutLayout layout{};
    if (width <= 0 || height <= 0) {
        return layout;
    }

    if (dashboardMode == model::DashboardMode::AppWindow) {
        const int pad      = ScaleByDpi(12, dpi);
        const int sGap     = ScaleByDpi(6, dpi);
        const int cPad     = ScaleByDpi(14, dpi);
        const int cGap     = ScaleByDpi(10, dpi);
        const int maxSideW = std::max(ScaleByDpi(120, dpi), width / 3);
        const int sidebarW = std::min(ScaleByDpi(kBaseSidebarWidth, dpi), maxSideW);

        layout.sidebarRect = {0, 0, sidebarW, height};
        layout.contentRect = {sidebarW + 1, 0, width, height};

        const int sLeft  = pad;
        const int sRight = std::max(sLeft + 40, sidebarW - pad);

        // Bottom-pinned sidebar utility group: [Settings], [<- Flyout], and [Exit]
        const int footBtnH    = ScaleByDpi(26, dpi);
        const int exitTop     = std::max(pad, height - pad - footBtnH);
        layout.exitBtn        = {sLeft, exitTop, sRight, exitTop + footBtnH};
        const int switchTop   = std::max(pad, exitTop - sGap - footBtnH);
        layout.modeSwitchBtn  = {sLeft, switchTop, sRight, switchTop + footBtnH};
        const int settingsTop = std::max(pad, switchTop - sGap - footBtnH);
        layout.tabSettingsBtn = {sLeft, settingsTop, sRight, settingsTop + footBtnH};

        // Top sidebar branding & Network tab
        int       sy            = pad;
        const int brandH        = ScaleByDpi(22, dpi);
        layout.sidebarTitleRect = {sLeft, sy, sRight, sy + brandH};
        sy += brandH + ScaleByDpi(8, dpi);

        const int navBtnH    = ScaleByDpi(28, dpi);
        layout.tabNetworkBtn = {sLeft, sy, sRight, sy + navBtnH};

        // Right Main Content Pane
        const int cLeft  = layout.contentRect.left + cPad;
        const int cRight = std::max(cLeft + 60, width - cPad);
        const int cInner = cRight - cLeft;

        int       cy      = cPad;
        const int hdrH    = ScaleByDpi(24, dpi);
        layout.headerRect = {cLeft, cy, cRight, cy + hdrH};
        cy += hdrH + cGap;

        const int contentBottom = std::max(cy + ScaleByDpi(48, dpi), height - cPad);

        if (activeTab == model::DashboardTab::Network) {
            int       ny        = cy;
            const int cardW     = (cInner - cGap) / 2;
            const int cardH     = ScaleByDpi(60, dpi);
            layout.downloadCard = {cLeft, ny, cLeft + cardW, ny + cardH};
            layout.uploadCard   = {cLeft + cardW + cGap, ny, cRight, ny + cardH};
            ny += cardH + cGap;

            const int remainingH = std::max(ScaleByDpi(180, dpi), contentBottom - ny);
            const int graphH     = std::clamp(
                (remainingH * 24) / 100, ScaleByDpi(72, dpi), ScaleByDpi(108, dpi));
            layout.graphCard = {cLeft, ny, cRight, ny + graphH};

            const int plotPadX   = ScaleByDpi(10, dpi);
            const int plotPadT   = ScaleByDpi(20, dpi);
            const int plotPadB   = ScaleByDpi(8, dpi);
            layout.graphPlotRect = {layout.graphCard.left + plotPadX,
                                    layout.graphCard.top + plotPadT,
                                    layout.graphCard.right - plotPadX,
                                    layout.graphCard.bottom - plotPadB};
            ny += graphH + cGap;

            // Readjusted Live Network Activity card: spacious 2-row toolbar + prioritized list
            const int actBottom = std::max(ny + ScaleByDpi(120, dpi), contentBottom);
            layout.activityCard = {cLeft, ny, cRight, actBottom};

            const int actPad  = ScaleByDpi(8, dpi);
            const int row1H   = ScaleByDpi(22, dpi);
            const int row2H   = ScaleByDpi(22, dpi);
            const int pillH   = ScaleByDpi(20, dpi);
            const int pillGap = ScaleByDpi(4, dpi);
            const int hdrTop  = ny + ScaleByDpi(6, dpi);
            const int pill1Y  = hdrTop + (row1H - pillH) / 2;

            // Row 1 right: View Mode segmented pills [Domains | By App | Conns]
            int       rx     = cRight - actPad;
            const int connsW = ScaleByDpi(48, dpi);
            const int byAppW = ScaleByDpi(50, dpi);
            const int domW   = ScaleByDpi(58, dpi);

            layout.activityViewConnsBtn = {rx - connsW, pill1Y, rx, pill1Y + pillH};
            rx -= connsW + pillGap;
            layout.activityViewAppBtn = {rx - byAppW, pill1Y, rx, pill1Y + pillH};
            rx -= byAppW + pillGap;
            layout.activityViewDomBtn = {rx - domW, pill1Y, rx, pill1Y + pillH};
            rx -= domW + ScaleByDpi(6, dpi);

            layout.activityHeaderRect = {
                cLeft + actPad, hdrTop, std::max(cLeft + actPad + 40, rx), hdrTop + row1H};

            // Row 2 left: Clean Filter strip [Browsers | All | Apps | BG]
            const int row2Top  = hdrTop + row1H + ScaleByDpi(4, dpi);
            const int pill2Y   = row2Top + (row2H - pillH) / 2;
            int       fx       = cLeft + actPad;
            const int fBrowW   = ScaleByDpi(66, dpi);
            const int fAllW    = ScaleByDpi(34, dpi);
            const int fAppsW   = ScaleByDpi(44, dpi);
            const int fBgW     = ScaleByDpi(34, dpi);

            layout.activityFilterWebBtn = {fx, pill2Y, fx + fBrowW, pill2Y + pillH};
            fx += fBrowW + pillGap;
            layout.activityFilterAllBtn = {fx, pill2Y, fx + fAllW, pill2Y + pillH};
            fx += fAllW + pillGap;
            layout.activityFilterAppsBtn = {fx, pill2Y, fx + fAppsW, pill2Y + pillH};
            fx += fAppsW + pillGap;
            layout.activityFilterBgBtn = {fx, pill2Y, fx + fBgW, pill2Y + pillH};

            layout.activityListRect = {cLeft + actPad,
                                       row2Top + row2H + ScaleByDpi(6, dpi),
                                       cRight - actPad,
                                       actBottom - ScaleByDpi(6, dpi)};
        } else {
            // Settings tab content
            int       sty     = cy;
            const int cardPad = ScaleByDpi(10, dpi);
            const int lblH    = ScaleByDpi(16, dpi);
            const int btnH    = ScaleByDpi(28, dpi);
            const int cardH   = cardPad + lblH + ScaleByDpi(6, dpi) + btnH + cardPad;
            const int cardGap = ScaleByDpi(8, dpi);
            const int inL     = cLeft + cardPad;
            const int inR     = cRight - cardPad;
            const int inW     = std::max(60, inR - inL);
            const int halfW   = (inW - ScaleByDpi(6, dpi)) / 2;
            const int thirdW  = (inW - 2 * ScaleByDpi(6, dpi)) / 3;

            layout.settingsPlacementCard = {cLeft, sty, cRight, sty + cardH};
            layout.settingsPlacementLbl  = {inL, sty + cardPad, inR, sty + cardPad + lblH};
            const int b1Y                = layout.settingsPlacementLbl.bottom + ScaleByDpi(6, dpi);
            layout.modeDockedBtn         = {inL, b1Y, inL + halfW, b1Y + btnH};
            layout.modeFloatingBtn       = {inL + halfW + ScaleByDpi(6, dpi), b1Y, inR, b1Y + btnH};
            sty += cardH + cardGap;

            layout.settingsUnitsCard = {cLeft, sty, cRight, sty + cardH};
            layout.settingsUnitsLbl  = {inL, sty + cardPad, inR, sty + cardPad + lblH};
            const int b2Y            = layout.settingsUnitsLbl.bottom + ScaleByDpi(6, dpi);
            layout.unitBytesBtn      = {inL, b2Y, inL + halfW, b2Y + btnH};
            layout.unitBitsBtn       = {inL + halfW + ScaleByDpi(6, dpi), b2Y, inR, b2Y + btnH};
            sty += cardH + cardGap;

            layout.settingsVisCard = {cLeft, sty, cRight, sty + cardH};
            layout.settingsVisLbl  = {inL, sty + cardPad, inR, sty + cardPad + lblH};
            const int b3Y          = layout.settingsVisLbl.bottom + ScaleByDpi(6, dpi);
            const int visGap       = ScaleByDpi(6, dpi);
            layout.visBothBtn      = {inL, b3Y, inL + thirdW, b3Y + btnH};
            layout.visDownBtn      = {inL + thirdW + visGap, b3Y, inL + 2 * thirdW + visGap, b3Y + btnH};
            layout.visUpBtn        = {inL + 2 * thirdW + 2 * visGap, b3Y, inR, b3Y + btnH};
            sty += cardH + cardGap;

            layout.settingsStatsCard = {cLeft, sty, cRight, sty + cardH};
            layout.settingsStatsLbl  = {inL, sty + cardPad, inR, sty + cardPad + lblH};
            const int b4Y            = layout.settingsStatsLbl.bottom + ScaleByDpi(6, dpi);
            layout.resetBtn          = {inL, b4Y, inL + halfW, b4Y + btnH};
            layout.clearHostCacheBtn = {inL + halfW + ScaleByDpi(6, dpi), b4Y, inR, b4Y + btnH};
        }

        return layout;
    }

    // --- Compact Widget Flyout Mode Layout (pure single-view live Network card) ---
    (void)activeTab;
    layout.contentRect = {0, 0, width, height};
    const int pad      = ScaleByDpi(12, dpi);
    const int gap      = ScaleByDpi(8, dpi);
    const int inner    = std::max(width - 2 * pad, 60);

    const int headerH    = ScaleByDpi(24, dpi);
    const int switchW    = ScaleByDpi(74, dpi);
    int       y          = pad;
    layout.modeSwitchBtn = {width - pad - switchW, y, width - pad, y + headerH};
    layout.headerRect    = {pad, y, std::max<int>(pad + 20, layout.modeSwitchBtn.left - gap), y + headerH};
    y += headerH + gap;

    const int cardW     = (inner - gap) / 2;
    const int cardH     = ScaleByDpi(68, dpi);
    layout.downloadCard = {pad, y, pad + cardW, y + cardH};
    layout.uploadCard   = {pad + cardW + gap, y, width - pad, y + cardH};
    y += cardH + gap;

    const int graphBottom = std::max(y + ScaleByDpi(60, dpi), height - pad);
    layout.graphCard      = {pad, y, width - pad, graphBottom};

    const int plotPadX   = ScaleByDpi(8, dpi);
    const int plotPadT   = ScaleByDpi(18, dpi);
    const int plotPadB   = ScaleByDpi(6, dpi);
    layout.graphPlotRect = {layout.graphCard.left + plotPadX,
                            layout.graphCard.top + plotPadT,
                            layout.graphCard.right - plotPadX,
                            layout.graphCard.bottom - plotPadB};

    return layout;
}

FlyoutHitResult FlyoutMenu::HitTest(int                 x,
                                    int                 y,
                                    model::DashboardTab activeTab,
                                    const FlyoutLayout& layout) noexcept {
    if (PointInRect(x, y, layout.modeSwitchBtn)) return {FlyoutAction::ToggleDashboardMode};
    if (PointInRect(x, y, layout.tabNetworkBtn)) return {FlyoutAction::SelectTabNetwork};
    if (PointInRect(x, y, layout.tabSettingsBtn)) return {FlyoutAction::SelectTabSettings};
    if (PointInRect(x, y, layout.exitBtn)) return {FlyoutAction::Exit};

    if (activeTab == model::DashboardTab::Network) {
        if (PointInRect(x, y, layout.activityViewDomBtn)) return {FlyoutAction::ActivityViewDomains};
        if (PointInRect(x, y, layout.activityViewAppBtn)) return {FlyoutAction::ActivityViewByApp};
        if (PointInRect(x, y, layout.activityViewConnsBtn)) return {FlyoutAction::ActivityViewConnections};
        if (PointInRect(x, y, layout.activityFilterWebBtn)) return {FlyoutAction::ActivityFilterBrowsers};
        if (PointInRect(x, y, layout.activityFilterAllBtn)) return {FlyoutAction::ActivityFilterAll};
        if (PointInRect(x, y, layout.activityFilterAppsBtn)) return {FlyoutAction::ActivityFilterApps};
        if (PointInRect(x, y, layout.activityFilterBgBtn)) return {FlyoutAction::ActivityFilterBackground};
        return {};
    }

    if (PointInRect(x, y, layout.modeDockedBtn)) return {FlyoutAction::ModeDocked};
    if (PointInRect(x, y, layout.modeFloatingBtn)) return {FlyoutAction::ModeFloating};
    if (PointInRect(x, y, layout.unitBytesBtn)) return {FlyoutAction::UnitBytes};
    if (PointInRect(x, y, layout.unitBitsBtn)) return {FlyoutAction::UnitBits};
    if (PointInRect(x, y, layout.visBothBtn)) return {FlyoutAction::VisBoth};
    if (PointInRect(x, y, layout.visDownBtn)) return {FlyoutAction::VisDownloadOnly};
    if (PointInRect(x, y, layout.visUpBtn)) return {FlyoutAction::VisUploadOnly};
    if (PointInRect(x, y, layout.resetBtn)) return {FlyoutAction::ResetStats};
    if (PointInRect(x, y, layout.clearHostCacheBtn)) return {FlyoutAction::ClearHostCache};

    return {};
}

FlyoutPalette FlyoutMenu::GetPaletteForTheme(model::SystemTheme theme) noexcept {
    FlyoutPalette p{};
    if (theme == model::SystemTheme::Light) {
        p.background        = RGB(243, 243, 243);
        p.sidebarBackground = RGB(233, 233, 233);
        p.cardBackground    = RGB(255, 255, 255);
        p.cardBorder        = RGB(224, 224, 224);
        p.windowBorder      = RGB(200, 200, 200);
        p.textPrimary       = RGB(24, 24, 24);
        p.textSecondary     = RGB(96, 96, 96);
        p.downloadAccent    = RGB(0, 103, 192);
        p.uploadAccent      = RGB(16, 124, 65);
        p.buttonBg          = RGB(234, 234, 234);
        p.buttonHover       = RGB(220, 220, 220);
        p.buttonActive      = RGB(0, 103, 192);
        p.buttonActiveTx    = RGB(255, 255, 255);
        p.dangerHover       = RGB(196, 43, 28);
        p.warningAccent     = RGB(178, 108, 0);
        p.gridLine          = RGB(230, 230, 230);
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

    const bool                isAppWindow  = (viewModel.dashboardMode == model::DashboardMode::AppWindow);
    const model::DashboardTab effectiveTab = isAppWindow ? viewModel.activeTab : model::DashboardTab::Network;
    const FlyoutPalette       pal          = GetPaletteForTheme(viewModel.theme);
    const FlyoutLayout        layout =
        ComputeLayout(width, height, dpi, viewModel.dashboardMode, effectiveTab);
    const int radius = ScaleByDpi(8, dpi);
    const int btnRad = ScaleByDpi(6, dpi);

    const RECT fullRect{0, 0, width, height};
    HBRUSH     bgBrush = CreateSolidBrush(pal.background);
    FillRect(memDc, &fullRect, bgBrush);
    DeleteObject(bgBrush);

    if (isAppWindow) {
        HBRUSH sideBrush = CreateSolidBrush(pal.sidebarBackground);
        FillRect(memDc, &layout.sidebarRect, sideBrush);
        DeleteObject(sideBrush);

        HPEN    divPen = CreatePen(PS_SOLID, 1, pal.cardBorder);
        HGDIOBJ oldPen = SelectObject(memDc, divPen);
        MoveToEx(memDc, layout.sidebarRect.right, 0, nullptr);
        LineTo(memDc, layout.sidebarRect.right, height);
        SelectObject(memDc, oldPen);
        DeleteObject(divPen);
    } else {
        HBRUSH borderBrush = CreateSolidBrush(pal.windowBorder);
        FrameRect(memDc, &fullRect, borderBrush);
        DeleteObject(borderBrush);
    }

    SetBkMode(memDc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(memDc, titleFont_);

    const cli::DashboardStats  emptyStats{};
    const cli::DashboardStats& stats = (viewModel.stats != nullptr) ? *viewModel.stats : emptyStats;

    auto isNonEmptyRect = [](const RECT& r) noexcept {
        return (r.right > r.left) && (r.bottom > r.top);
    };

    auto drawButton = [&](const RECT&         r,
                          const std::wstring& text,
                          bool                isActive,
                          bool                isHovered,
                          bool                isDanger) {
        if (!isNonEmptyRect(r)) {
            return;
        }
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

    auto drawSidebarNavButton = [&](const RECT&         r,
                                    const std::wstring& text,
                                    bool                isActive,
                                    bool                isHovered) {
        if (!isNonEmptyRect(r)) {
            return;
        }
        const COLORREF fill =
            isActive ? pal.buttonBg : (isHovered ? pal.buttonHover : pal.sidebarBackground);
        const COLORREF brdr = isActive ? pal.cardBorder : fill;
        DrawRoundedPanel(memDc, r, btnRad, fill, brdr);

        if (isActive) {
            const int  pillW = std::max(ScaleByDpi(3, dpi), 2);
            const int  pillY = ScaleByDpi(5, dpi);
            const RECT pill{r.left + ScaleByDpi(4, dpi),
                            r.top + pillY,
                            r.left + ScaleByDpi(4, dpi) + pillW,
                            r.bottom - pillY};
            DrawRoundedPanel(memDc, pill, 2, pal.buttonActive, pal.buttonActive);
        }

        SelectObject(memDc, labelFont_);
        SetTextColor(memDc, pal.textPrimary);
        RECT textRect = r;
        textRect.left += ScaleByDpi(14, dpi);
        textRect.right -= ScaleByDpi(6, dpi);
        DrawTextW(memDc,
                  text.c_str(),
                  static_cast<int>(text.size()),
                  &textRect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    };

    auto drawSidebarDivider = [&](int yPos) {
        HPEN    pen    = CreatePen(PS_SOLID, 1, pal.cardBorder);
        HGDIOBJ oldPen = SelectObject(memDc, pen);
        MoveToEx(memDc, layout.sidebarRect.left + ScaleByDpi(12, dpi), yPos, nullptr);
        LineTo(memDc, layout.sidebarRect.right - ScaleByDpi(12, dpi), yPos);
        SelectObject(memDc, oldPen);
        DeleteObject(pen);
    };

    if (isAppWindow) {
        SelectObject(memDc, titleFont_);
        SetTextColor(memDc, pal.textPrimary);
        RECT brandRect = layout.sidebarTitleRect;
        DrawTextW(memDc,
                  L"NetSpeedTaskbar",
                  -1,
                  &brandRect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        drawSidebarNavButton(layout.tabNetworkBtn,
                             L"Network",
                             effectiveTab == model::DashboardTab::Network,
                             viewModel.hovered.action == FlyoutAction::SelectTabNetwork);
        drawSidebarNavButton(layout.tabSettingsBtn,
                             L"Settings",
                             effectiveTab == model::DashboardTab::Settings,
                             viewModel.hovered.action == FlyoutAction::SelectTabSettings);

        if (isNonEmptyRect(layout.tabSettingsBtn)) {
            drawSidebarDivider(layout.tabSettingsBtn.top - ScaleByDpi(6, dpi));
        }

        SelectObject(memDc, titleFont_);
        SetTextColor(memDc, pal.textPrimary);
        RECT           mainTitleRect = layout.headerRect;
        const wchar_t* mainTitle =
            (effectiveTab == model::DashboardTab::Network) ? L"Network" : L"Settings";
        DrawTextW(memDc,
                  mainTitle,
                  -1,
                  &mainTitleRect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        SelectObject(memDc, smallFont_);
        const bool isOffline   = (viewModel.connectionStatus == model::ConnectionStatus::Offline);
        const bool isLocalOnly = (viewModel.connectionStatus == model::ConnectionStatus::LocalOnly);
        const std::wstring statusTag =
            isOffline ? L"\x25CF Offline"
                      : (isLocalOnly ? L"\x25CF No Internet" : L"\x25CF Online");
        const COLORREF statusCol =
            isOffline ? pal.dangerHover : (isLocalOnly ? pal.warningAccent : pal.uploadAccent);

        const std::wstring rightMeta =
            (effectiveTab == model::DashboardTab::Network)
                ? (statusTag + L"  \x00B7  " +
                   Utf8ToWide(cli::DashboardStats::FormatUptime(stats.UptimeSeconds())))
                : L"Network & Widget";
        SetTextColor(memDc,
                     (effectiveTab == model::DashboardTab::Network && (isOffline || isLocalOnly))
                         ? statusCol
                         : pal.textSecondary);
        RECT mainMetaRect = layout.headerRect;
        DrawTextW(memDc,
                  rightMeta.c_str(),
                  static_cast<int>(rightMeta.size()),
                  &mainMetaRect,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    } else {
        RECT leftRect = layout.headerRect;
        SetTextColor(memDc, pal.textPrimary);
        DrawTextW(memDc,
                  L"NetSpeedTaskbar",
                  -1,
                  &leftRect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        SelectObject(memDc, smallFont_);
        const bool isOffline   = (viewModel.connectionStatus == model::ConnectionStatus::Offline);
        const bool isLocalOnly = (viewModel.connectionStatus == model::ConnectionStatus::LocalOnly);
        const std::wstring rightTxt =
            isOffline
                ? L"\x25CF Offline"
                : (isLocalOnly ? L"\x25CF No Net"
                               : Utf8ToWide(cli::DashboardStats::FormatUptime(stats.UptimeSeconds())));
        SetTextColor(memDc,
                     isOffline ? pal.dangerHover
                               : (isLocalOnly ? pal.warningAccent : pal.textSecondary));
        RECT rightRect = layout.headerRect;
        DrawTextW(memDc,
                  rightTxt.c_str(),
                  static_cast<int>(rightTxt.size()),
                  &rightRect,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    const std::wstring switchLabel = isAppWindow ? L"\x2199 Flyout" : L"\x2197 Window";
    drawButton(layout.modeSwitchBtn,
               switchLabel,
               false,
               viewModel.hovered.action == FlyoutAction::ToggleDashboardMode,
               false);

    if (effectiveTab == model::DashboardTab::Network) {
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
            RECT rVal{cardRect.left + insetX,
                      rTitle.bottom,
                      cardRect.right - insetX,
                      rTitle.bottom + row2H};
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

            RECT rSub{cardRect.left + insetX,
                      rVal.bottom,
                      cardRect.right - insetX,
                      cardRect.bottom - insetY};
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

        // Live Network Activity Card (Window mode only)
        if (isNonEmptyRect(layout.activityCard)) {
            DrawRoundedPanel(memDc, layout.activityCard, radius, pal.cardBackground, pal.cardBorder);

            const model::NetworkActivitySnapshot  emptyAct{};
            const model::NetworkActivitySnapshot& act =
                (viewModel.activity != nullptr) ? *viewModel.activity : emptyAct;

            const auto filteredDomains = telemetry::NetworkActivityMonitor::AggregateByDomain(
                act.connections, viewModel.activityFilter);
            const auto filteredApps = telemetry::NetworkActivityMonitor::AggregateByApp(
                act.connections, viewModel.activityFilter);
            const auto filteredConns = telemetry::NetworkActivityMonitor::FilterConnections(
                act.connections, viewModel.activityFilter);

            size_t recognizedDomCount   = 0;
            size_t unrecognizedDomCount = 0;
            for (const auto& d : filteredDomains) {
                if (d.isRecognized) {
                    ++recognizedDomCount;
                } else {
                    ++unrecognizedDomCount;
                }
            }

            const size_t itemCount =
                (viewModel.activityView == model::ActivityViewMode::Domains)
                    ? filteredDomains.size()
                    : ((viewModel.activityView == model::ActivityViewMode::ByApp)
                           ? filteredApps.size()
                           : filteredConns.size());

            const std::wstring actTitle =
                (viewModel.activityView == model::ActivityViewMode::Domains)
                    ? (L"Network Activity \x00B7 " + std::to_wstring(recognizedDomCount) +
                       L" known, " + std::to_wstring(unrecognizedDomCount) + L" unrec")
                    : (L"Network Activity (" + std::to_wstring(itemCount) + L")");
            SelectObject(memDc, labelFont_);
            SetTextColor(memDc, pal.textPrimary);
            RECT hdrR = layout.activityHeaderRect;
            DrawTextW(memDc,
                      actTitle.c_str(),
                      static_cast<int>(actTitle.size()),
                      &hdrR,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            auto drawMiniPill = [&](const RECT& r, const wchar_t* text, bool active, bool hovered) {
                if (!isNonEmptyRect(r)) {
                    return;
                }
                const COLORREF fill =
                    active ? pal.buttonActive : (hovered ? pal.buttonHover : pal.buttonBg);
                const COLORREF tx = active ? pal.buttonActiveTx : pal.textSecondary;
                DrawRoundedPanel(memDc, r, ScaleByDpi(4, dpi), fill, active ? fill : pal.cardBorder);
                SelectObject(memDc, smallFont_);
                SetTextColor(memDc, tx);
                RECT tr = r;
                DrawTextW(memDc, text, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            };

            drawMiniPill(layout.activityViewDomBtn,
                         L"Domains",
                         viewModel.activityView == model::ActivityViewMode::Domains,
                         viewModel.hovered.action == FlyoutAction::ActivityViewDomains);
            drawMiniPill(layout.activityViewAppBtn,
                         L"By App",
                         viewModel.activityView == model::ActivityViewMode::ByApp,
                         viewModel.hovered.action == FlyoutAction::ActivityViewByApp);
            drawMiniPill(layout.activityViewConnsBtn,
                         L"Conns",
                         viewModel.activityView == model::ActivityViewMode::Connections,
                         viewModel.hovered.action == FlyoutAction::ActivityViewConnections);

            drawMiniPill(layout.activityFilterWebBtn,
                         L"Browsers",
                         viewModel.activityFilter == model::ActivityFilter::BrowserDomains,
                         viewModel.hovered.action == FlyoutAction::ActivityFilterBrowsers);
            drawMiniPill(layout.activityFilterAllBtn,
                         L"All",
                         viewModel.activityFilter == model::ActivityFilter::All,
                         viewModel.hovered.action == FlyoutAction::ActivityFilterAll);
            drawMiniPill(layout.activityFilterAppsBtn,
                         L"Apps",
                         viewModel.activityFilter == model::ActivityFilter::Apps,
                         viewModel.hovered.action == FlyoutAction::ActivityFilterApps);
            drawMiniPill(layout.activityFilterBgBtn,
                         L"BG",
                         viewModel.activityFilter == model::ActivityFilter::Background,
                         viewModel.hovered.action == FlyoutAction::ActivityFilterBackground);

            HPEN      actDivPen = CreatePen(PS_SOLID, 1, pal.gridLine);
            HGDIOBJ   oldActPen = SelectObject(memDc, actDivPen);
            const int divY      = layout.activityListRect.top - ScaleByDpi(3, dpi);
            MoveToEx(memDc, layout.activityListRect.left, divY, nullptr);
            LineTo(memDc, layout.activityListRect.right, divY);
            SelectObject(memDc, oldActPen);
            DeleteObject(actDivPen);

            if (viewModel.connectionStatus == model::ConnectionStatus::Offline) {
                SelectObject(memDc, labelFont_);
                SetTextColor(memDc, pal.dangerHover);
                RECT emptyR = layout.activityListRect;
                DrawTextW(memDc,
                          L"\x25CF Offline \x2014 Internet connection disconnected",
                          -1,
                          &emptyR,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            } else if (itemCount == 0) {
                SelectObject(memDc, smallFont_);
                SetTextColor(memDc, pal.textSecondary);
                RECT emptyR = layout.activityListRect;
                const wchar_t* emptyMsg =
                    (viewModel.activityFilter == model::ActivityFilter::BrowserDomains)
                        ? L"No active browser domains right now (switch to All for background apps)"
                        : L"No matching active connections right now";
                DrawTextW(memDc,
                          emptyMsg,
                          -1,
                          &emptyR,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            } else {
                const int savedDc = SaveDC(memDc);
                IntersectClipRect(memDc,
                                  layout.activityListRect.left,
                                  layout.activityListRect.top,
                                  layout.activityListRect.right,
                                  layout.activityListRect.bottom);

                const int listW   = layout.activityListRect.right - layout.activityListRect.left;
                const int listH   = layout.activityListRect.bottom - layout.activityListRect.top;
                const int scrollW = ScaleByDpi(7, dpi);
                const int rowW    = std::max(40, listW - scrollW);
                const int secH    = ScaleByDpi(kBaseSectionHeaderH, dpi);
                const int rowH    = ScaleByDpi(
                    (viewModel.activityView == model::ActivityViewMode::Domains)
                        ? kBaseActivityDomainRowH
                        : ((viewModel.activityView == model::ActivityViewMode::ByApp)
                               ? kBaseActivityAppRowH
                               : kBaseActivityConnRowH),
                    dpi);

                int secCount = 0;
                if (viewModel.activityView == model::ActivityViewMode::Domains) {
                    if (recognizedDomCount > 0) ++secCount;
                    if (unrecognizedDomCount > 0) ++secCount;
                } else if (viewModel.activityView == model::ActivityViewMode::Connections) {
                    secCount = 2;
                }
                const int totalH   = static_cast<int>(itemCount) * rowH + secCount * secH;
                const int maxScrl  = std::max(0, totalH - std::max(1, listH));
                const int scrlClmp = std::clamp(viewModel.activityScroll, 0, maxScrl);

                auto categoryBadgeText = [](model::ProcessCategory cat) noexcept -> const wchar_t* {
                    switch (cat) {
                        case model::ProcessCategory::Browser:
                            return L"Web";
                        case model::ProcessCategory::Background:
                            return L"BG";
                        case model::ProcessCategory::App:
                        default:
                            return L"App";
                    }
                };
                auto categoryBadgeColor = [&](model::ProcessCategory cat) noexcept -> COLORREF {
                    switch (cat) {
                        case model::ProcessCategory::Browser:
                            return pal.downloadAccent;
                        case model::ProcessCategory::Background:
                            return pal.textSecondary;
                        case model::ProcessCategory::App:
                        default:
                            return pal.uploadAccent;
                    }
                };

                auto joinHosts = [](const std::vector<std::wstring>& hosts) -> std::wstring {
                    std::wstring out;
                    for (size_t hi = 0; hi < hosts.size(); ++hi) {
                        if (hi > 0) {
                            out += L", ";
                        }
                        out += hosts[hi];
                    }
                    return out;
                };

                int ry = layout.activityListRect.top - scrlClmp;
                if (viewModel.activityView == model::ActivityViewMode::Domains) {
                    std::vector<const model::DomainActivityEntry*> recList;
                    std::vector<const model::DomainActivityEntry*> unrecList;
                    for (const auto& d : filteredDomains) {
                        if (d.isRecognized) {
                            recList.push_back(&d);
                        } else {
                            unrecList.push_back(&d);
                        }
                    }

                    const int dotSize   = ScaleByDpi(6, dpi);
                    const int browserW  = ScaleByDpi(64, dpi);
                    const int browserH  = ScaleByDpi(17, dpi);
                    const int metaW     = ScaleByDpi(118, dpi);

                    auto drawDomainSection = [&](const std::wstring&                                 title,
                                                 COLORREF                                            hdrCol,
                                                 const std::vector<const model::DomainActivityEntry*>& list) {
                        if (list.empty()) {
                            return;
                        }
                        const int secTop = ry;
                        const int secBot = ry + secH;
                        ry += secH;
                        if (secBot > layout.activityListRect.top &&
                            secTop < layout.activityListRect.bottom) {
                            RECT secR{layout.activityListRect.left + ScaleByDpi(2, dpi),
                                      secTop,
                                      layout.activityListRect.left + rowW - ScaleByDpi(2, dpi),
                                      secBot};
                            SelectObject(memDc, smallFont_);
                            SetTextColor(memDc, hdrCol);
                            DrawTextW(memDc,
                                      title.c_str(),
                                      static_cast<int>(title.size()),
                                      &secR,
                                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                        }

                        for (const auto* domPtr : list) {
                            const auto& d         = *domPtr;
                            const int   rowTop    = ry;
                            const int   rowBottom = ry + rowH;
                            ry += rowH;
                            if (rowBottom <= layout.activityListRect.top ||
                                rowTop >= layout.activityListRect.bottom) {
                                continue;
                            }

                            const int rxL = layout.activityListRect.left + ScaleByDpi(2, dpi);
                            const int rxR = layout.activityListRect.left + rowW - ScaleByDpi(2, dpi);

                            const COLORREF dotCol =
                                d.hasRecentActivity
                                    ? (d.isRecognized ? pal.downloadAccent : pal.warningAccent)
                                    : pal.cardBorder;
                            const int dotY = rowTop + (rowH - dotSize) / 2;
                            DrawRoundedPanel(memDc,
                                             RECT{rxL, dotY, rxL + dotSize, dotY + dotSize},
                                             dotSize,
                                             dotCol,
                                             dotCol);

                            // Prominent Browser / App Name badge on every row
                            const int      bX = rxL + dotSize + ScaleByDpi(6, dpi);
                            const int      bY = rowTop + (rowH - browserH) / 2;
                            const RECT     bR{bX, bY, bX + browserW, bY + browserH};
                            const COLORREF bCol = categoryBadgeColor(d.category);
                            DrawRoundedPanel(memDc, bR, ScaleByDpi(4, dpi), pal.buttonBg, bCol);
                            SelectObject(memDc, smallFont_);
                            SetTextColor(memDc, bCol);
                            RECT bTxt = bR;
                            DrawTextW(memDc,
                                      d.browserName.c_str(),
                                      static_cast<int>(d.browserName.size()),
                                      &bTxt,
                                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                            // Right-aligned direction, connection count & protocol
                            const bool         isOut = (d.direction == model::NetworkDirection::Outbound);
                            const std::wstring portTag =
                                telemetry::NetworkActivityMonitor::FormatPortTag(d.remotePort, d.protocol);
                            const std::wstring metaStr =
                                std::wstring(isOut ? L"OUT" : L"IN") + L" \x00B7 " +
                                std::to_wstring(d.connectionCount) + L" \x00B7 " + portTag;
                            RECT metaR{rxR - metaW, rowTop, rxR, rowBottom};
                            SelectObject(memDc, smallFont_);
                            SetTextColor(memDc, pal.textSecondary);
                            DrawTextW(memDc,
                                      metaStr.c_str(),
                                      static_cast<int>(metaStr.size()),
                                      &metaR,
                                      DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                            // Operated Domain / Site name
                            RECT domR{bR.right + ScaleByDpi(8, dpi),
                                      rowTop,
                                      metaR.left - ScaleByDpi(6, dpi),
                                      rowBottom};
                            SelectObject(memDc, d.isRecognized ? labelFont_ : smallFont_);
                            SetTextColor(memDc, d.isRecognized ? pal.textPrimary : pal.warningAccent);
                            DrawTextW(memDc,
                                      d.domain.c_str(),
                                      static_cast<int>(d.domain.size()),
                                      &domR,
                                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                        }
                    };

                    const bool isBrowserOnly =
                        (viewModel.activityFilter == model::ActivityFilter::BrowserDomains);
                    drawDomainSection(
                        (isBrowserOnly ? L"RECOGNIZED BROWSER DOMAINS (" : L"RECOGNIZED DOMAINS (") +
                            std::to_wstring(recList.size()) + L")",
                        pal.downloadAccent,
                        recList);
                    drawDomainSection(
                        (isBrowserOnly ? L"UNRECOGNIZED BROWSER IPs (" : L"UNRECOGNIZED / RAW IPs (") +
                            std::to_wstring(unrecList.size()) + L")",
                        pal.warningAccent,
                        unrecList);
                } else if (viewModel.activityView == model::ActivityViewMode::ByApp) {
                    const int dotSize = ScaleByDpi(6, dpi);
                    const int badgeW  = ScaleByDpi(32, dpi);
                    const int badgeH  = ScaleByDpi(15, dpi);
                    const int metaW   = ScaleByDpi(92, dpi);

                    for (const auto& app : filteredApps) {
                        const int rowTop    = ry;
                        const int rowBottom = ry + rowH;
                        ry += rowH;
                        if (rowBottom <= layout.activityListRect.top ||
                            rowTop >= layout.activityListRect.bottom) {
                            continue;
                        }

                        const int rxL    = layout.activityListRect.left + ScaleByDpi(2, dpi);
                        const int rxR    = layout.activityListRect.left + rowW - ScaleByDpi(2, dpi);
                        const int line1B = rowTop + ScaleByDpi(16, dpi);
                        const int line2B = line1B + ScaleByDpi(14, dpi);

                        const COLORREF dotCol =
                            app.hasRecentActivity ? pal.downloadAccent : pal.cardBorder;
                        const int dotY = rowTop + (ScaleByDpi(16, dpi) - dotSize) / 2;
                        DrawRoundedPanel(memDc,
                                         RECT{rxL, dotY, rxL + dotSize, dotY + dotSize},
                                         dotSize,
                                         dotCol,
                                         dotCol);

                        const int      badgeX = rxL + dotSize + ScaleByDpi(6, dpi);
                        const int      badgeY = rowTop + (ScaleByDpi(16, dpi) - badgeH) / 2;
                        const RECT     badgeR{badgeX, badgeY, badgeX + badgeW, badgeY + badgeH};
                        const COLORREF catCol = categoryBadgeColor(app.category);
                        DrawRoundedPanel(memDc, badgeR, ScaleByDpi(4, dpi), pal.buttonBg, catCol);
                        SelectObject(memDc, smallFont_);
                        SetTextColor(memDc, catCol);
                        RECT bTxt = badgeR;
                        DrawTextW(memDc,
                                  categoryBadgeText(app.category),
                                  -1,
                                  &bTxt,
                                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                        const std::wstring appLabel =
                            (app.category == model::ProcessCategory::Browser)
                                ? (telemetry::NetworkActivityMonitor::FormatBrowserName(app.processName) +
                                   L" (" + app.processName + L")")
                                : app.processName;
                        RECT nameR{badgeR.right + ScaleByDpi(6, dpi), rowTop, rxR - metaW, line1B};
                        SelectObject(memDc, labelFont_);
                        SetTextColor(memDc, pal.textPrimary);
                        DrawTextW(memDc,
                                  appLabel.c_str(),
                                  static_cast<int>(appLabel.size()),
                                  &nameR,
                                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                        std::wstring dirTag = L"OUT";
                        if (app.inboundCount > 0 && app.outboundCount > 0) {
                            dirTag = L"IN/OUT";
                        } else if (app.inboundCount > 0) {
                            dirTag = L"IN";
                        }
                        const std::wstring metaStr =
                            dirTag + L" \x00B7 " + std::to_wstring(app.activeConnections) + L" con";
                        RECT metaR{rxR - metaW, rowTop, rxR, line1B};
                        SelectObject(memDc, smallFont_);
                        SetTextColor(memDc,
                                     (app.inboundCount > 0 && app.outboundCount == 0)
                                         ? pal.uploadAccent
                                         : pal.downloadAccent);
                        DrawTextW(memDc,
                                  metaStr.c_str(),
                                  static_cast<int>(metaStr.size()),
                                  &metaR,
                                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                        // Separate Recognized vs. Unrecognized domains explicitly for browsers & apps
                        const std::wstring recJoined   = joinHosts(app.recognizedHosts);
                        const std::wstring unrecJoined = joinHosts(app.unrecognizedHosts);

                        if (app.category == model::ProcessCategory::Browser ||
                            (!recJoined.empty() && !unrecJoined.empty())) {
                            const std::wstring recLine =
                                L"Recognized (" + std::to_wstring(app.recognizedCount) + L"): " +
                                (recJoined.empty() ? L"none" : recJoined);
                            RECT recR{badgeX, line1B, rxR, line2B};
                            SelectObject(memDc, smallFont_);
                            SetTextColor(memDc, recJoined.empty() ? pal.textSecondary : pal.downloadAccent);
                            DrawTextW(memDc,
                                      recLine.c_str(),
                                      static_cast<int>(recLine.size()),
                                      &recR,
                                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                            const std::wstring unrecLine =
                                L"Unrecognized (" + std::to_wstring(app.unrecognizedCount) + L"): " +
                                (unrecJoined.empty() ? L"none" : unrecJoined);
                            RECT unrecR{badgeX, line2B, rxR, rowBottom - ScaleByDpi(1, dpi)};
                            SelectObject(memDc, smallFont_);
                            SetTextColor(memDc, unrecJoined.empty() ? pal.textSecondary : pal.warningAccent);
                            DrawTextW(memDc,
                                      unrecLine.c_str(),
                                      static_cast<int>(unrecLine.size()),
                                      &unrecR,
                                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                        } else {
                            std::wstring hostsLine = !recJoined.empty() ? recJoined : unrecJoined;
                            if (hostsLine.empty()) {
                                hostsLine = L"Active socket";
                            }
                            RECT hostR{badgeX, line1B, rxR, line2B};
                            SelectObject(memDc, smallFont_);
                            SetTextColor(memDc, pal.textSecondary);
                            DrawTextW(memDc,
                                      hostsLine.c_str(),
                                      static_cast<int>(hostsLine.size()),
                                      &hostR,
                                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                        }
                    }
                } else {
                    const int dirW   = ScaleByDpi(32, dpi);
                    const int appW   = ScaleByDpi(96, dpi);
                    const int portW  = ScaleByDpi(68, dpi);
                    const int secH   = ScaleByDpi(kBaseSectionHeaderH, dpi);

                    std::vector<const model::ConnectionEntry*> recConns;
                    std::vector<const model::ConnectionEntry*> unrecConns;
                    for (const auto& c : filteredConns) {
                        if (c.isHostRecognized) {
                            recConns.push_back(&c);
                        } else {
                            unrecConns.push_back(&c);
                        }
                    }

                    auto drawConnSection = [&](const std::wstring&                              title,
                                               COLORREF                                         hdrCol,
                                               const std::vector<const model::ConnectionEntry*>& list) {
                        if (list.empty()) {
                            return;
                        }
                        const int secTop = ry;
                        const int secBot = ry + secH;
                        ry += secH;
                        if (secBot > layout.activityListRect.top && secTop < layout.activityListRect.bottom) {
                            RECT secR{layout.activityListRect.left + ScaleByDpi(2, dpi),
                                      secTop,
                                      layout.activityListRect.left + rowW - ScaleByDpi(2, dpi),
                                      secBot};
                            SelectObject(memDc, smallFont_);
                            SetTextColor(memDc, hdrCol);
                            DrawTextW(memDc,
                                      title.c_str(),
                                      static_cast<int>(title.size()),
                                      &secR,
                                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                        }

                        for (const auto* connPtr : list) {
                            const auto& conn      = *connPtr;
                            const int   rowTop    = ry;
                            const int   rowBottom = ry + rowH;
                            ry += rowH;
                            if (rowBottom <= layout.activityListRect.top ||
                                rowTop >= layout.activityListRect.bottom) {
                                continue;
                            }

                            const int rxL = layout.activityListRect.left + ScaleByDpi(2, dpi);
                            const int rxR = layout.activityListRect.left + rowW - ScaleByDpi(2, dpi);

                            const bool     isOut  = (conn.direction == model::NetworkDirection::Outbound);
                            const wchar_t* dirTxt = isOut ? L"OUT" : L"IN";
                            RECT           dirR{rxL, rowTop, rxL + dirW, rowBottom};
                            SelectObject(memDc, smallFont_);
                            SetTextColor(memDc, isOut ? pal.downloadAccent : pal.uploadAccent);
                            DrawTextW(memDc, dirTxt, -1, &dirR, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                            const std::wstring procLabel =
                                telemetry::NetworkActivityMonitor::FormatBrowserName(conn.processName);
                            RECT appR{dirR.right + ScaleByDpi(4, dpi),
                                      rowTop,
                                      dirR.right + ScaleByDpi(4, dpi) + appW,
                                      rowBottom};
                            SelectObject(memDc, labelFont_);
                            SetTextColor(memDc, pal.textPrimary);
                            DrawTextW(memDc,
                                      procLabel.c_str(),
                                      static_cast<int>(procLabel.size()),
                                      &appR,
                                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                            const std::wstring portStr =
                                telemetry::NetworkActivityMonitor::FormatPortTag(conn.remotePort,
                                                                                 conn.protocol);
                            RECT portR{rxR - portW, rowTop, rxR, rowBottom};
                            SelectObject(memDc, smallFont_);
                            SetTextColor(memDc, pal.textSecondary);
                            DrawTextW(memDc,
                                      portStr.c_str(),
                                      static_cast<int>(portStr.size()),
                                      &portR,
                                      DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                            const std::wstring& hostStr =
                                !conn.remoteHost.empty() ? conn.remoteHost : conn.remoteIp;
                            RECT hostR{appR.right + ScaleByDpi(6, dpi),
                                       rowTop,
                                       portR.left - ScaleByDpi(4, dpi),
                                       rowBottom};
                            SelectObject(memDc, smallFont_);
                            SetTextColor(memDc, conn.isHostRecognized ? pal.textPrimary : pal.warningAccent);
                            DrawTextW(memDc,
                                      hostStr.c_str(),
                                      static_cast<int>(hostStr.size()),
                                      &hostR,
                                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                        }
                    };

                    drawConnSection(
                        L"RECOGNIZED DOMAINS (" + std::to_wstring(recConns.size()) + L")",
                        pal.downloadAccent,
                        recConns);
                    drawConnSection(
                        L"UNRECOGNIZED / RAW IPs (" + std::to_wstring(unrecConns.size()) + L")",
                        pal.warningAccent,
                        unrecConns);
                }

                if (totalH > listH && listH > 12) {
                    const int  thumbH   = std::max(ScaleByDpi(18, dpi), (listH * listH) / totalH);
                    const int  trackH   = std::max(1, listH - thumbH);
                    const int  thumbTop = layout.activityListRect.top +
                                          (scrlClmp * trackH) / std::max(1, maxScrl);
                    const RECT thumbR{layout.activityListRect.right - ScaleByDpi(4, dpi),
                                      thumbTop,
                                      layout.activityListRect.right - ScaleByDpi(1, dpi),
                                      thumbTop + thumbH};
                    DrawRoundedPanel(memDc, thumbR, 2, pal.cardBorder, pal.cardBorder);
                }

                RestoreDC(memDc, savedDc);
            }
        }
    } else {
        // --- Settings Tab Content (Window mode) ---
        auto drawSettingsCard = [&](const RECT& cardRect, const RECT& lblRect, const wchar_t* title) {
            if (isNonEmptyRect(cardRect)) {
                DrawRoundedPanel(memDc, cardRect, radius, pal.cardBackground, pal.cardBorder);
            }
            if (isNonEmptyRect(lblRect)) {
                SelectObject(memDc, labelFont_);
                SetTextColor(memDc, pal.textPrimary);
                RECT r = lblRect;
                DrawTextW(memDc, title, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        };

        drawSettingsCard(layout.settingsPlacementCard, layout.settingsPlacementLbl, L"Widget Placement");
        drawButton(layout.modeDockedBtn,
                   L"Docked",
                   viewModel.displayMode == model::DisplayMode::Docked,
                   viewModel.hovered.action == FlyoutAction::ModeDocked,
                   false);
        drawButton(layout.modeFloatingBtn,
                   L"Floating",
                   viewModel.displayMode == model::DisplayMode::Floating,
                   viewModel.hovered.action == FlyoutAction::ModeFloating,
                   false);

        drawSettingsCard(layout.settingsUnitsCard, layout.settingsUnitsLbl, L"Speed Units");
        drawButton(layout.unitBytesBtn,
                   L"Bytes/s (KB/s, MB/s)",
                   viewModel.speedUnit == model::SpeedUnit::BytesPerSec,
                   viewModel.hovered.action == FlyoutAction::UnitBytes,
                   false);
        drawButton(layout.unitBitsBtn,
                   L"Bits/s (Kbps, Mbps)",
                   viewModel.speedUnit == model::SpeedUnit::BitsPerSec,
                   viewModel.hovered.action == FlyoutAction::UnitBits,
                   false);

        drawSettingsCard(layout.settingsVisCard, layout.settingsVisLbl, L"Widget Speed Display");
        drawButton(layout.visBothBtn,
                   L"Both",
                   viewModel.speedVisibility == model::SpeedVisibility::Both,
                   viewModel.hovered.action == FlyoutAction::VisBoth,
                   false);
        drawButton(layout.visDownBtn,
                   L"\x2193 Download",
                   viewModel.speedVisibility == model::SpeedVisibility::DownloadOnly,
                   viewModel.hovered.action == FlyoutAction::VisDownloadOnly,
                   false);
        drawButton(layout.visUpBtn,
                   L"\x2191 Upload",
                   viewModel.speedVisibility == model::SpeedVisibility::UploadOnly,
                   viewModel.hovered.action == FlyoutAction::VisUploadOnly,
                   false);

        drawSettingsCard(layout.settingsStatsCard,
                         layout.settingsStatsLbl,
                         L"Session Telemetry & IP Lookup Table");
        drawButton(layout.resetBtn,
                   L"Clear Stats",
                   false,
                   viewModel.hovered.action == FlyoutAction::ResetStats,
                   false);
        drawButton(layout.clearHostCacheBtn,
                   L"Clear IP Cache",
                   false,
                   viewModel.hovered.action == FlyoutAction::ClearHostCache,
                   false);
    }

    drawButton(layout.exitBtn, L"Exit", false, viewModel.hovered.action == FlyoutAction::Exit, true);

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

void FlyoutMenu::RecalculateLayoutFromClient() {
    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    int       w   = 0;
    int       h   = 0;
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        RECT rc{};
        if (GetClientRect(hwnd_, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
            w = rc.right - rc.left;
            h = rc.bottom - rc.top;
        }
    }
    if (w <= 0 || h <= 0) {
        const FlyoutSize fallback = ComputeScaledSize(dpi);
        w                         = fallback.width;
        h                         = fallback.height;
    }
    layout_ = ComputeLayout(w, h, dpi, viewModel_.dashboardMode, viewModel_.activeTab);
}

void FlyoutMenu::NotifyAppWindowBounds() {
    if (windowMode_ != model::DashboardMode::AppWindow || hwnd_ == nullptr || !IsWindow(hwnd_) ||
        !onBoundsChanged_) {
        return;
    }
    if (IsIconic(hwnd_) != FALSE || IsZoomed(hwnd_) != FALSE) {
        return;
    }
    RECT rc{};
    if (GetWindowRect(hwnd_, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
        onBoundsChanged_(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top);
    }
}

void FlyoutMenu::UpdateHover(int x, int y) {
    const FlyoutHitResult hit = HitTest(x, y, viewModel_.activeTab, layout_);
    if (hit.action != viewModel_.hovered.action) {
        viewModel_.hovered = hit;
        if (hwnd_ != nullptr && IsWindow(hwnd_)) {
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
}

void FlyoutMenu::ScrollActivityList(int deltaNotches) {
    if (windowMode_ != model::DashboardMode::AppWindow ||
        viewModel_.activeTab != model::DashboardTab::Network || viewModel_.activity == nullptr) {
        return;
    }
    const int dpi  = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    const int secH = ScaleByDpi(kBaseSectionHeaderH, dpi);
    const int rowH = ScaleByDpi(
        (viewModel_.activityView == model::ActivityViewMode::Domains)
            ? kBaseActivityDomainRowH
            : ((viewModel_.activityView == model::ActivityViewMode::ByApp)
                   ? kBaseActivityAppRowH
                   : kBaseActivityConnRowH),
        dpi);
    size_t count     = 0;
    int    extraSecH = 0;
    if (viewModel_.activityView == model::ActivityViewMode::Domains) {
        count     = telemetry::NetworkActivityMonitor::AggregateByDomain(
                        viewModel_.activity->connections, viewModel_.activityFilter)
                        .size();
        extraSecH = 2 * secH;
    } else if (viewModel_.activityView == model::ActivityViewMode::ByApp) {
        count = telemetry::NetworkActivityMonitor::AggregateByApp(
                    viewModel_.activity->connections, viewModel_.activityFilter)
                    .size();
    } else {
        count     = telemetry::NetworkActivityMonitor::FilterConnections(
                        viewModel_.activity->connections, viewModel_.activityFilter)
                        .size();
        extraSecH = 2 * secH;
    }
    const int listH   = layout_.activityListRect.bottom - layout_.activityListRect.top;
    const int totalH  = static_cast<int>(count) * rowH + extraSecH;
    const int maxScrl = std::max(0, totalH - std::max(1, listH));

    viewModel_.activityScroll =
        std::clamp(viewModel_.activityScroll - deltaNotches * rowH, 0, maxScrl);
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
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

        case WM_MOUSEWHEEL: {
            const int delta   = GET_WHEEL_DELTA_WPARAM(wParam);
            const int notches = (delta != 0) ? (delta / WHEEL_DELTA) : 0;
            if (notches != 0 && viewModel_.activeTab == model::DashboardTab::Network) {
                ScrollActivityList(notches);
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            const int             x   = static_cast<short>(LOWORD(lParam));
            const int             y   = static_cast<short>(HIWORD(lParam));
            const FlyoutHitResult hit = HitTest(x, y, viewModel_.activeTab, layout_);

            if (hit.action == FlyoutAction::ActivityViewDomains) {
                viewModel_.activityView   = model::ActivityViewMode::Domains;
                viewModel_.activityScroll = 0;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (hit.action == FlyoutAction::ActivityViewByApp) {
                viewModel_.activityView   = model::ActivityViewMode::ByApp;
                viewModel_.activityScroll = 0;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (hit.action == FlyoutAction::ActivityViewConnections) {
                viewModel_.activityView   = model::ActivityViewMode::Connections;
                viewModel_.activityScroll = 0;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (hit.action == FlyoutAction::ActivityFilterBrowsers) {
                viewModel_.activityFilter = model::ActivityFilter::BrowserDomains;
                viewModel_.activityScroll = 0;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (hit.action == FlyoutAction::ActivityFilterAll) {
                viewModel_.activityFilter = model::ActivityFilter::All;
                viewModel_.activityScroll = 0;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (hit.action == FlyoutAction::ActivityFilterApps) {
                viewModel_.activityFilter = model::ActivityFilter::Apps;
                viewModel_.activityScroll = 0;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (hit.action == FlyoutAction::ActivityFilterBackground) {
                viewModel_.activityFilter = model::ActivityFilter::Background;
                viewModel_.activityScroll = 0;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (hit.action != FlyoutAction::None && onAction_) {
                onAction_(hit.action);
            }
            return 0;
        }

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE && windowMode_ == model::DashboardMode::Flyout) {
                Hide();
                return 0;
            }
            break;

        case WM_GETMINMAXINFO:
            if (windowMode_ == model::DashboardMode::AppWindow) {
                auto*     mmi = reinterpret_cast<MINMAXINFO*>(lParam);
                const int dpi =
                    (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
                mmi->ptMinTrackSize.x = ScaleByDpi(constants::kMinAppWindowWidth, dpi);
                mmi->ptMinTrackSize.y = ScaleByDpi(constants::kMinAppWindowHeight, dpi);
                return 0;
            }
            break;

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                const int clientW = LOWORD(lParam);
                const int clientH = HIWORD(lParam);
                if (clientW > 0 && clientH > 0) {
                    const int dpi =
                        (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
                    layout_ = ComputeLayout(
                        clientW, clientH, dpi, viewModel_.dashboardMode, viewModel_.activeTab);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;

        case WM_EXITSIZEMOVE:
            if (windowMode_ == model::DashboardMode::AppWindow) {
                NotifyAppWindowBounds();
                return 0;
            }
            break;

        case WM_DPICHANGED: {
            const int newDpi = HIWORD(wParam);
            if (newDpi > 0) {
                viewModel_.dpiScale = newDpi;
                EnsureFonts(newDpi);
                const auto* suggested = reinterpret_cast<const RECT*>(lParam);
                if (windowMode_ == model::DashboardMode::AppWindow && suggested != nullptr) {
                    SetWindowPos(hwnd,
                                 nullptr,
                                 suggested->left,
                                 suggested->top,
                                 suggested->right - suggested->left,
                                 suggested->bottom - suggested->top,
                                 SWP_NOZORDER | SWP_NOACTIVATE);
                }
                RecalculateLayoutFromClient();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_CLOSE:
            if (windowMode_ == model::DashboardMode::AppWindow) {
                NotifyAppWindowBounds();
                Hide();
                return 0;
            }
            break;

        case WM_ACTIVATE:
            if (windowMode_ == model::DashboardMode::Flyout && LOWORD(wParam) == WA_INACTIVE) {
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
