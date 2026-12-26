#include "netspeed/ui/FlyoutMenu.h"

#include "netspeed/core/Constants.h"
#include "netspeed/telemetry/NetworkActivityMonitor.h"
#include "netspeed/telemetry/TelemetryEngine.h"
#include "resource.h"

#include <algorithm>
#include <cmath>

namespace netspeed::ui {

namespace {

constexpr int   kBaseFlyoutWidth  = 304;
constexpr int   kBaseFlyoutHeight = 336;
constexpr int   kBaseSidebarWidth = 176;
constexpr int   kBaseAnchorGap    = 8;
constexpr int   kBaseTodoRowH         = 36;
constexpr int   kBaseActivityAppRowH  = 34;
constexpr int   kBaseActivityConnRowH = 26;
constexpr int   kMaxTodoChars     = 1024;
constexpr UINT  kMsgCommitTodo    = WM_APP + 10;
constexpr UINT  kMsgCancelTodo    = WM_APP + 11;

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

HFONT CreateUiFont(int pointSize, int dpi, int weight, BYTE strikeOut = FALSE) {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    LOGFONTW  lf{};
    lf.lfHeight         = -((pointSize * effectiveDpi + 36) / 72);
    lf.lfWeight         = weight;
    lf.lfStrikeOut      = strikeOut;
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
                            TodoAddCallback       onTodoAdd,
                            BoundsChangedCallback onBoundsChanged,
                            model::DashboardMode  initialMode) {
    instance_        = instance;
    onAction_        = std::move(onAction);
    onTodoAdd_       = std::move(onTodoAdd);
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
        isAppWindow ? L"NetSpeedTaskbar \x2014 Dashboard" : L"NetSpeedTaskbar Flyout";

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

    // Native single-line EDIT control with ES_AUTOHSCROLL for smoothly editing long task text.
    editHwnd_ = CreateWindowExW(0,
                                L"EDIT",
                                L"",
                                WS_CHILD | ES_LEFT | ES_AUTOHSCROLL,
                                0,
                                0,
                                100,
                                22,
                                hwnd_,
                                nullptr,
                                instance_,
                                nullptr);
    if (editHwnd_ != nullptr) {
        SendMessageW(editHwnd_, EM_SETLIMITTEXT, static_cast<WPARAM>(kMaxTodoChars), 0);
        SetWindowLongPtrW(editHwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        origEditProc_ = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(editHwnd_,
                              GWLP_WNDPROC,
                              reinterpret_cast<LONG_PTR>(&FlyoutMenu::EditSubclassProc)));
        if (smallFont_ != nullptr) {
            SendMessageW(editHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(smallFont_), TRUE);
        }
    }

    return true;
}

void FlyoutMenu::DestroyHostWindow() noexcept {
    trackingMouse_ = false;
    if (editHwnd_ != nullptr && IsWindow(editHwnd_) && origEditProc_ != nullptr) {
        SetWindowLongPtrW(editHwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origEditProc_));
        origEditProc_ = nullptr;
    }
    editHwnd_ = nullptr;
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

void FlyoutMenu::Shutdown() noexcept {
    visible_ = false;
    DestroyHostWindow();
    DestroyInputBrush();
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

    const bool                  prevExpanded = viewModel_.optionsExpanded;
    const model::ActivityViewMode prevActView = viewModel_.activityView;
    const model::ActivityFilter   prevActFlt  = viewModel_.activityFilter;
    viewModel_                  = viewModel;
    if (viewModel_.dashboardMode == model::DashboardMode::Flyout &&
        viewModel_.activeTab == model::DashboardTab::Settings) {
        viewModel_.activeTab = model::DashboardTab::Network;
    }
    viewModel_.hovered          = {};
    viewModel_.addingTodo       = false;
    viewModel_.optionsExpanded  = prevExpanded;
    viewModel_.todoScroll       = 0;
    viewModel_.activityView     = prevActView;
    viewModel_.activityFilter   = prevActFlt;
    viewModel_.activityScroll   = 0;

    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);
    ApplyDwmAppearance(viewModel_.theme);

    RECT     workArea{0, 0, 1920, 1040};
    POINT    anchorRef{(widgetScreenRect.left + widgetScreenRect.right) / 2,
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
    SyncEditControlVisibility();
    SetForegroundWindow(hwnd_);
    visible_ = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void FlyoutMenu::Hide() noexcept {
    if (visible_) {
        lastHideTickMs_ = GetTickCount64();
    }
    visible_              = false;
    trackingMouse_        = false;
    viewModel_.addingTodo = false;
    viewModel_.hovered    = {};
    if (editHwnd_ != nullptr && IsWindow(editHwnd_)) {
        ShowWindow(editHwnd_, SW_HIDE);
        SetWindowTextW(editHwnd_, L"");
    }
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        ShowWindow(hwnd_, SW_HIDE);
    }
}

void FlyoutMenu::UpdateState(const FlyoutViewModel& viewModel) {
    const FlyoutHitResult         prevHover     = viewModel_.hovered;
    const auto                    prevTheme     = viewModel_.theme;
    const int                     prevDpi       = viewModel_.dpiScale;
    const bool                    prevAdding    = viewModel_.addingTodo;
    const bool                    prevExpanded  = viewModel_.optionsExpanded;
    const int                     prevScroll    = viewModel_.todoScroll;
    const auto                    prevTab       = viewModel_.activeTab;
    const model::ActivityViewMode prevActView   = viewModel_.activityView;
    const model::ActivityFilter   prevActFilter = viewModel_.activityFilter;
    const int                     prevActScroll = viewModel_.activityScroll;

    viewModel_                 = viewModel;
    viewModel_.hovered         = prevHover;
    viewModel_.addingTodo      = (viewModel_.activeTab == model::DashboardTab::Todo) ? prevAdding : false;
    viewModel_.optionsExpanded = prevExpanded;
    viewModel_.todoScroll      = (viewModel_.activeTab == prevTab) ? prevScroll : 0;
    viewModel_.activityView    = prevActView;
    viewModel_.activityFilter  = prevActFilter;
    viewModel_.activityScroll  = (viewModel_.activeTab == prevTab) ? prevActScroll : 0;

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
    SyncEditControlVisibility();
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

FlyoutLayout FlyoutMenu::ComputeLayout(int                  width,
                                       int                  height,
                                       int                  dpi,
                                       bool                 addingTodo,
                                       model::DashboardMode dashboardMode,
                                       model::DashboardTab  activeTab,
                                       bool                 optionsExpanded) noexcept {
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

        // Bottom-pinned sidebar group: [Settings], [<- Flyout], and [Exit]
        const int footBtnH = ScaleByDpi(26, dpi);
        const int exitTop  = std::max(pad, height - pad - footBtnH);
        layout.exitBtn     = {sLeft, exitTop, sRight, exitTop + footBtnH};

        const int switchTop  = std::max(pad, exitTop - sGap - footBtnH);
        layout.modeSwitchBtn = {sLeft, switchTop, sRight, switchTop + footBtnH};

        const int settingsTop = std::max(pad, switchTop - sGap - footBtnH);
        layout.tabSettingsBtn = {sLeft, settingsTop, sRight, settingsTop + footBtnH};

        const int sidebarBodyBottom = settingsTop - ScaleByDpi(10, dpi);

        // Top sidebar branding & primary workspace tabs (Network, To-Do)
        int sy = pad;
        const int brandH        = ScaleByDpi(22, dpi);
        layout.sidebarTitleRect = {sLeft, sy, sRight, sy + brandH};
        sy += brandH + ScaleByDpi(8, dpi);

        const int navBtnH    = ScaleByDpi(28, dpi);
        layout.tabNetworkBtn = {sLeft, sy, sRight, sy + navBtnH};
        sy += navBtnH + ScaleByDpi(4, dpi);
        layout.tabTodoBtn    = {sLeft, sy, sRight, sy + navBtnH};
        sy += navBtnH + ScaleByDpi(10, dpi);

        // Expandable sidebar options accordion for To-Do actions (Network options live in Settings)
        const int accHdrH = ScaleByDpi(24, dpi);
        if (activeTab == model::DashboardTab::Todo && sy + accHdrH <= sidebarBodyBottom) {
            layout.optionsToggleBtn = {sLeft, sy, sRight, sy + accHdrH};
            sy += accHdrH + sGap;

            if (optionsExpanded && sy < sidebarBodyBottom) {
                const int optH = ScaleByDpi(26, dpi);
                if (sy + optH <= sidebarBodyBottom) {
                    layout.todoAddBtn = {sLeft, sy, sRight, sy + optH};
                    sy += optH + sGap;
                }
                if (sy + optH <= sidebarBodyBottom) {
                    layout.todoClearBtn = {sLeft, sy, sRight, sy + optH};
                }
            }
        }

        // Right Main Content Pane
        const int cLeft  = layout.contentRect.left + cPad;
        const int cRight = std::max(cLeft + 60, width - cPad);
        const int cInner = cRight - cLeft;

        int       cy   = cPad;
        const int hdrH = ScaleByDpi(24, dpi);
        layout.headerRect = {cLeft, cy, cRight, cy + hdrH};
        cy += hdrH + cGap;

        const int contentBottom = std::max(cy + ScaleByDpi(48, dpi), height - cPad);

        // Network tab content: metric cards + 60s sparkline graph + live Network Activity card
        {
            int       ny    = cy;
            const int cardW = (cInner - cGap) / 2;
            const int cardH = ScaleByDpi(68, dpi);
            layout.downloadCard = {cLeft, ny, cLeft + cardW, ny + cardH};
            layout.uploadCard   = {cLeft + cardW + cGap, ny, cRight, ny + cardH};
            ny += cardH + cGap;

            const int remainingH = std::max(ScaleByDpi(160, dpi), contentBottom - ny);
            const int graphH     = std::clamp(
                (remainingH * 34) / 100, ScaleByDpi(82, dpi), ScaleByDpi(136, dpi));
            layout.graphCard = {cLeft, ny, cRight, ny + graphH};

            const int plotPadX   = ScaleByDpi(10, dpi);
            const int plotPadT   = ScaleByDpi(20, dpi);
            const int plotPadB   = ScaleByDpi(8, dpi);
            layout.graphPlotRect = {layout.graphCard.left + plotPadX,
                                    layout.graphCard.top + plotPadT,
                                    layout.graphCard.right - plotPadX,
                                    layout.graphCard.bottom - plotPadB};
            ny += graphH + cGap;

            // Live Network Activity card (By App / Connections + All / Web / BG filters)
            const int actBottom = std::max(ny + ScaleByDpi(90, dpi), contentBottom);
            layout.activityCard = {cLeft, ny, cRight, actBottom};

            const int actPad   = ScaleByDpi(8, dpi);
            const int actHdrH  = ScaleByDpi(24, dpi);
            const int pillH    = ScaleByDpi(20, dpi);
            const int pillGap  = ScaleByDpi(3, dpi);
            const int grpGap   = ScaleByDpi(6, dpi);
            const int hdrTop   = ny + ScaleByDpi(6, dpi);
            const int pillTop  = hdrTop + (actHdrH - pillH) / 2;

            // Pack compact filter & view pills from the right edge of the card header
            int       rx       = cRight - actPad;
            const int bgW      = ScaleByDpi(30, dpi);
            const int webW     = ScaleByDpi(36, dpi);
            const int allW     = ScaleByDpi(28, dpi);
            const int connsW   = ScaleByDpi(46, dpi);
            const int byAppW   = ScaleByDpi(48, dpi);

            layout.activityFilterBgBtn  = {rx - bgW, pillTop, rx, pillTop + pillH};
            rx -= bgW + pillGap;
            layout.activityFilterWebBtn = {rx - webW, pillTop, rx, pillTop + pillH};
            rx -= webW + pillGap;
            layout.activityFilterAllBtn = {rx - allW, pillTop, rx, pillTop + pillH};
            rx -= allW + grpGap;
            layout.activityViewConnsBtn = {rx - connsW, pillTop, rx, pillTop + pillH};
            rx -= connsW + pillGap;
            layout.activityViewAppBtn   = {rx - byAppW, pillTop, rx, pillTop + pillH};
            rx -= byAppW + ScaleByDpi(6, dpi);

            layout.activityHeaderRect = {cLeft + actPad, hdrTop, std::max(cLeft + actPad + 40, rx), hdrTop + actHdrH};
            layout.activityListRect   = {cLeft + actPad,
                                         hdrTop + actHdrH + ScaleByDpi(4, dpi),
                                         cRight - actPad,
                                         actBottom - ScaleByDpi(6, dpi)};
        }

        // To-Do tab content: always-visible direct long-text input on top + full-height checklist
        {
            int       ty        = cy;
            const int inputH    = ScaleByDpi(32, dpi);
            const int acceptW   = ScaleByDpi(38, dpi);
            layout.todoInputBox = {cLeft, ty, cRight - acceptW - ScaleByDpi(6, dpi), ty + inputH};
            const int editPadX  = ScaleByDpi(8, dpi);
            const int editPadY  = ScaleByDpi(6, dpi);
            layout.todoEditRect = {layout.todoInputBox.left + editPadX,
                                   layout.todoInputBox.top + editPadY,
                                   layout.todoInputBox.right - editPadX,
                                   layout.todoInputBox.bottom - editPadY};
            layout.todoAcceptBtn = {cRight - acceptW, ty, cRight, ty + inputH};
            ty += inputH + cGap;

            const int listBottom = std::max(ty + ScaleByDpi(40, dpi), contentBottom);
            layout.todoListRect  = {cLeft, ty, cRight, listBottom};
        }

        // Settings tab content: structured rounded cards for all Network & Widget settings
        if (activeTab == model::DashboardTab::Settings) {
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

            // 1. Widget Placement (Docked | Floating)
            layout.settingsPlacementCard = {cLeft, sty, cRight, sty + cardH};
            layout.settingsPlacementLbl  = {inL, sty + cardPad, inR, sty + cardPad + lblH};
            const int b1Y                = layout.settingsPlacementLbl.bottom + ScaleByDpi(6, dpi);
            layout.modeDockedBtn         = {inL, b1Y, inL + halfW, b1Y + btnH};
            layout.modeFloatingBtn       = {inL + halfW + ScaleByDpi(6, dpi), b1Y, inR, b1Y + btnH};
            sty += cardH + cardGap;

            // 2. Speed Units (Bytes/s | Bits/s)
            layout.settingsUnitsCard = {cLeft, sty, cRight, sty + cardH};
            layout.settingsUnitsLbl  = {inL, sty + cardPad, inR, sty + cardPad + lblH};
            const int b2Y            = layout.settingsUnitsLbl.bottom + ScaleByDpi(6, dpi);
            layout.unitBytesBtn      = {inL, b2Y, inL + halfW, b2Y + btnH};
            layout.unitBitsBtn       = {inL + halfW + ScaleByDpi(6, dpi), b2Y, inR, b2Y + btnH};
            sty += cardH + cardGap;

            // 3. Widget Speed Display (Both | Download Only | Upload Only)
            layout.settingsVisCard = {cLeft, sty, cRight, sty + cardH};
            layout.settingsVisLbl  = {inL, sty + cardPad, inR, sty + cardPad + lblH};
            const int b3Y          = layout.settingsVisLbl.bottom + ScaleByDpi(6, dpi);
            const int visGap       = ScaleByDpi(6, dpi);
            layout.visBothBtn      = {inL, b3Y, inL + thirdW, b3Y + btnH};
            layout.visDownBtn      = {inL + thirdW + visGap, b3Y, inL + 2 * thirdW + visGap, b3Y + btnH};
            layout.visUpBtn        = {inL + 2 * thirdW + 2 * visGap, b3Y, inR, b3Y + btnH};
            sty += cardH + cardGap;

            // 4. Session Telemetry & Lookup Cache (Clear Stats | Clear IP Cache)
            layout.settingsStatsCard = {cLeft, sty, cRight, sty + cardH};
            layout.settingsStatsLbl  = {inL, sty + cardPad, inR, sty + cardPad + lblH};
            const int b4Y            = layout.settingsStatsLbl.bottom + ScaleByDpi(6, dpi);
            layout.resetBtn          = {inL, b4Y, inL + halfW, b4Y + btnH};
            layout.clearHostCacheBtn = {inL + halfW + ScaleByDpi(6, dpi), b4Y, inR, b4Y + btnH};
        }

        return layout;
    }

    // --- Compact Widget Flyout Mode Layout (minimal: Network + To-Do view only, no extra buttons) ---
    (void)addingTodo;
    (void)activeTab;
    layout.contentRect = {0, 0, width, height};
    const int pad   = ScaleByDpi(12, dpi);
    const int gap   = ScaleByDpi(8, dpi);
    const int inner = std::max(width - 2 * pad, 60);

    // 1. Header bar: title + uptime on left, Flyout -> Window switch button on right
    const int headerH    = ScaleByDpi(24, dpi);
    const int switchW    = ScaleByDpi(74, dpi);
    int       y          = pad;
    layout.modeSwitchBtn = {width - pad - switchW, y, width - pad, y + headerH};
    layout.headerRect    = {pad, y, std::max<int>(pad + 20, layout.modeSwitchBtn.left - gap), y + headerH};
    y += headerH + ScaleByDpi(6, dpi);

    // 2. Top Tab Bar: [ Network | To-Do ] (Settings lives exclusively in Window mode)
    const int tabH       = ScaleByDpi(28, dpi);
    const int tabHalf    = (inner - 4) / 2;
    layout.tabNetworkBtn = {pad, y, pad + tabHalf, y + tabH};
    layout.tabTodoBtn    = {pad + tabHalf + 4, y, width - pad, y + tabH};
    y += tabH + gap;

    const int contentTop    = y;
    const int contentBottom = std::max(contentTop + ScaleByDpi(48, dpi), height - pad);

    // --- Network Tab Layout (cards + full-height 60s activity graph, zero extra buttons) ---
    {
        int       ny        = contentTop;
        const int cardW     = (inner - gap) / 2;
        const int cardH     = ScaleByDpi(68, dpi);
        layout.downloadCard = {pad, ny, pad + cardW, ny + cardH};
        layout.uploadCard   = {pad + cardW + gap, ny, width - pad, ny + cardH};
        ny += cardH + gap;

        const int graphBottom = std::max(ny + ScaleByDpi(60, dpi), contentBottom);
        layout.graphCard      = {pad, ny, width - pad, graphBottom};

        const int plotPadX   = ScaleByDpi(8, dpi);
        const int plotPadT   = ScaleByDpi(18, dpi);
        const int plotPadB   = ScaleByDpi(6, dpi);
        layout.graphPlotRect = {layout.graphCard.left + plotPadX,
                                layout.graphCard.top + plotPadT,
                                layout.graphCard.right - plotPadX,
                                layout.graphCard.bottom - plotPadB};
    }

    // --- To-Do Tab Layout (task summary + full-height scrollable checklist, zero buttons) ---
    {
        int       ty     = contentTop;
        const int sumH   = ScaleByDpi(18, dpi);
        layout.todoHeaderRect = {pad, ty, width - pad, ty + sumH};
        ty += sumH + ScaleByDpi(6, dpi);

        const int listBottom = std::max(ty + ScaleByDpi(40, dpi), contentBottom);
        layout.todoListRect  = {pad, ty, width - pad, listBottom};
    }

    return layout;
}

std::vector<TodoRowRects> FlyoutMenu::ComputeTodoRows(const RECT&                        listRect,
                                                      const std::vector<todo::TodoItem>& items,
                                                      int                                scrollOffset,
                                                      int                                dpi,
                                                      bool                               includeDeleteBtn) {
    std::vector<TodoRowRects> rows;
    const int                 listH = listRect.bottom - listRect.top;
    if (items.empty() || listH <= 0) {
        return rows;
    }

    const int padX      = ScaleByDpi(8, dpi);
    const int padY      = ScaleByDpi(4, dpi);
    const int rowH      = ScaleByDpi(kBaseTodoRowH, dpi);
    const int checkSize = ScaleByDpi(16, dpi);
    const int delSize   = ScaleByDpi(20, dpi);
    const int scrollW   = ScaleByDpi(6, dpi);

    const int maxScroll =
        std::max(0, static_cast<int>(items.size()) * rowH - std::max(1, listH - 2 * padY));
    const int clampedScroll = std::clamp(scrollOffset, 0, maxScroll);

    int y = listRect.top + padY - clampedScroll;
    for (const auto& item : items) {
        const int rowTop    = y;
        const int rowBottom = y + rowH;
        y += rowH;

        if (rowBottom <= listRect.top + 2 || rowTop >= listRect.bottom - 2) {
            continue;
        }

        TodoRowRects r{};
        r.itemId  = item.id;
        r.rowRect = {listRect.left + 2,
                     std::max<int>(rowTop, listRect.top + 2),
                     listRect.right - scrollW,
                     std::min<int>(rowBottom, listRect.bottom - 2)};

        const int cy = (rowTop + rowBottom) / 2;
        r.checkRect  = {listRect.left + padX,
                        cy - checkSize / 2,
                        listRect.left + padX + checkSize,
                        cy - checkSize / 2 + checkSize};

        if (includeDeleteBtn) {
            r.deleteBtn = {listRect.right - scrollW - padX - delSize,
                           cy - delSize / 2,
                           listRect.right - scrollW - padX,
                           cy - delSize / 2 + delSize};

            r.textRect = {r.checkRect.right + ScaleByDpi(8, dpi),
                          rowTop + ScaleByDpi(2, dpi),
                          r.deleteBtn.left - ScaleByDpi(4, dpi),
                          rowBottom - ScaleByDpi(2, dpi)};
        } else {
            r.deleteBtn = {0, 0, 0, 0};
            r.textRect  = {r.checkRect.right + ScaleByDpi(8, dpi),
                           rowTop + ScaleByDpi(2, dpi),
                           listRect.right - scrollW - padX,
                           rowBottom - ScaleByDpi(2, dpi)};
        }

        rows.push_back(r);
    }

    return rows;
}

FlyoutHitResult FlyoutMenu::HitTest(int                              x,
                                    int                              y,
                                    model::DashboardTab              activeTab,
                                    bool                             addingTodo,
                                    const FlyoutLayout&              layout,
                                    const std::vector<TodoRowRects>& todoRows) noexcept {
    if (PointInRect(x, y, layout.modeSwitchBtn)) {
        return {FlyoutAction::ToggleDashboardMode, 0};
    }
    if (PointInRect(x, y, layout.optionsToggleBtn)) {
        return {FlyoutAction::ToggleOptionsSection, 0};
    }
    if (PointInRect(x, y, layout.tabNetworkBtn)) {
        return {FlyoutAction::SelectTabNetwork, 0};
    }
    if (PointInRect(x, y, layout.tabTodoBtn)) {
        return {FlyoutAction::SelectTabTodo, 0};
    }
    if (PointInRect(x, y, layout.tabSettingsBtn)) {
        return {FlyoutAction::SelectTabSettings, 0};
    }
    if (PointInRect(x, y, layout.exitBtn)) {
        return {FlyoutAction::Exit, 0};
    }

    if (activeTab == model::DashboardTab::Network || activeTab == model::DashboardTab::Settings) {
        if (PointInRect(x, y, layout.activityViewAppBtn)) {
            return {FlyoutAction::ActivityViewByApp, 0};
        }
        if (PointInRect(x, y, layout.activityViewConnsBtn)) {
            return {FlyoutAction::ActivityViewConnections, 0};
        }
        if (PointInRect(x, y, layout.activityFilterAllBtn)) {
            return {FlyoutAction::ActivityFilterAll, 0};
        }
        if (PointInRect(x, y, layout.activityFilterWebBtn)) {
            return {FlyoutAction::ActivityFilterBrowsers, 0};
        }
        if (PointInRect(x, y, layout.activityFilterBgBtn)) {
            return {FlyoutAction::ActivityFilterBackground, 0};
        }
        if (PointInRect(x, y, layout.modeDockedBtn)) {
            return {FlyoutAction::ModeDocked, 0};
        }
        if (PointInRect(x, y, layout.modeFloatingBtn)) {
            return {FlyoutAction::ModeFloating, 0};
        }
        if (PointInRect(x, y, layout.unitBytesBtn)) {
            return {FlyoutAction::UnitBytes, 0};
        }
        if (PointInRect(x, y, layout.unitBitsBtn)) {
            return {FlyoutAction::UnitBits, 0};
        }
        if (PointInRect(x, y, layout.visBothBtn)) {
            return {FlyoutAction::VisBoth, 0};
        }
        if (PointInRect(x, y, layout.visDownBtn)) {
            return {FlyoutAction::VisDownloadOnly, 0};
        }
        if (PointInRect(x, y, layout.visUpBtn)) {
            return {FlyoutAction::VisUploadOnly, 0};
        }
        if (PointInRect(x, y, layout.resetBtn)) {
            return {FlyoutAction::ResetStats, 0};
        }
        if (PointInRect(x, y, layout.clearHostCacheBtn)) {
            return {FlyoutAction::ClearHostCache, 0};
        }
        return {};
    }

    // To-Do tab hit targets
    if (PointInRect(x, y, layout.todoAddBtn)) {
        return {FlyoutAction::TodoStartAdd, 0};
    }
    if (PointInRect(x, y, layout.todoAcceptBtn)) {
        return {FlyoutAction::TodoAcceptInput, 0};
    }
    (void)addingTodo;
    if (PointInRect(x, y, layout.todoClearBtn)) {
        return {FlyoutAction::TodoClearCompleted, 0};
    }
    if (PointInRect(x, y, layout.todoListRect)) {
        for (const auto& row : todoRows) {
            if (PointInRect(x, y, row.deleteBtn)) {
                return {FlyoutAction::TodoDeleteItem, row.itemId};
            }
            if (PointInRect(x, y, row.rowRect)) {
                return {FlyoutAction::TodoToggleItem, row.itemId};
            }
        }
    }

    return {};
}

FlyoutPalette FlyoutMenu::GetPaletteForTheme(model::SystemTheme theme) noexcept {
    FlyoutPalette p{};
    if (theme == model::SystemTheme::Light) {
        p.background        = RGB(243, 243, 243);
        p.sidebarBackground = RGB(233, 233, 233);
        p.cardBackground    = RGB(255, 255, 255);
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
        p.acceptBg       = RGB(16, 124, 65);
        p.acceptHover    = RGB(20, 148, 78);
        p.dangerHover    = RGB(196, 43, 28);
        p.gridLine       = RGB(230, 230, 230);
        p.inputBg        = RGB(255, 255, 255);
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

    const bool isAppWindow = (viewModel.dashboardMode == model::DashboardMode::AppWindow);
    const model::DashboardTab effectiveTab =
        (!isAppWindow && viewModel.activeTab == model::DashboardTab::Settings)
            ? model::DashboardTab::Network
            : viewModel.activeTab;
    const FlyoutPalette pal    = GetPaletteForTheme(viewModel.theme);
    const FlyoutLayout  layout = ComputeLayout(width,
                                               height,
                                               dpi,
                                               viewModel.addingTodo,
                                               viewModel.dashboardMode,
                                               effectiveTab,
                                               viewModel.optionsExpanded);
    const int           radius      = ScaleByDpi(8, dpi);
    const int           btnRad      = ScaleByDpi(6, dpi);

    // Background & outer border (Flyout draws crisp 1px border; AppWindow draws left sidebar)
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

    const cli::DashboardStats         emptyStats{};
    const cli::DashboardStats&        stats = (viewModel.stats != nullptr) ? *viewModel.stats : emptyStats;
    const std::vector<todo::TodoItem> emptyTodos{};
    const std::vector<todo::TodoItem>& todos =
        (viewModel.todos != nullptr) ? *viewModel.todos : emptyTodos;

    size_t pendingCount   = 0;
    size_t completedCount = 0;
    for (const auto& item : todos) {
        if (item.completed) {
            ++completedCount;
        } else {
            ++pendingCount;
        }
    }

    auto isNonEmptyRect = [](const RECT& r) noexcept {
        return (r.right > r.left) && (r.bottom > r.top);
    };

    // Helper for drawing interactive buttons
    auto drawButton = [&](const RECT&         r,
                          const std::wstring& text,
                          bool                isActive,
                          bool                isHovered,
                          bool                isDanger,
                          bool                isAccept = false) {
        if (!isNonEmptyRect(r)) {
            return;
        }
        COLORREF fill = pal.buttonBg;
        COLORREF tx   = pal.textPrimary;
        if (isAccept) {
            fill = isHovered ? pal.acceptHover : pal.acceptBg;
            tx   = RGB(255, 255, 255);
        } else if (isActive) {
            fill = pal.buttonActive;
            tx   = pal.buttonActiveTx;
        } else if (isHovered) {
            fill = isDanger ? pal.dangerHover : pal.buttonHover;
            tx   = isDanger ? RGB(255, 255, 255) : pal.textPrimary;
        }

        DrawRoundedPanel(memDc, r, btnRad, fill, (isActive || isAccept) ? fill : pal.cardBorder);
        SelectObject(memDc, labelFont_);
        SetTextColor(memDc, tx);
        RECT textRect = r;
        DrawTextW(memDc,
                  text.c_str(),
                  static_cast<int>(text.size()),
                  &textRect,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    };

    auto drawSidebarNavButton = [&](const RECT& r,
                                    const std::wstring& text,
                                    bool isActive,
                                    bool isHovered) {
        if (!isNonEmptyRect(r)) {
            return;
        }
        const COLORREF fill = isActive ? pal.buttonBg : (isHovered ? pal.buttonHover : pal.sidebarBackground);
        const COLORREF brdr = isActive ? pal.cardBorder : fill;
        DrawRoundedPanel(memDc, r, btnRad, fill, brdr);

        if (isActive) {
            const int pillW = std::max(ScaleByDpi(3, dpi), 2);
            const int pillY = ScaleByDpi(5, dpi);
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

    const std::wstring todoTabLabel =
        (pendingCount > 0) ? (L"To-Do (" + std::to_wstring(pendingCount) + L")") : L"To-Do";
    const std::wstring todoSummary =
        todos.empty()
            ? L"Tasks (0)"
            : (std::to_wstring(pendingCount) + L" open \x00B7 " +
               std::to_wstring(completedCount) + L" done");

    if (isAppWindow) {
        // --- AppWindow Sidebar Chrome ---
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
                             viewModel.activeTab == model::DashboardTab::Network,
                             viewModel.hovered.action == FlyoutAction::SelectTabNetwork);
        drawSidebarNavButton(layout.tabTodoBtn,
                             todoTabLabel,
                             viewModel.activeTab == model::DashboardTab::Todo,
                             viewModel.hovered.action == FlyoutAction::SelectTabTodo);
        drawSidebarNavButton(layout.tabSettingsBtn,
                             L"Settings",
                             viewModel.activeTab == model::DashboardTab::Settings,
                             viewModel.hovered.action == FlyoutAction::SelectTabSettings);

        if (isNonEmptyRect(layout.optionsToggleBtn)) {
            drawSidebarDivider(layout.optionsToggleBtn.top - ScaleByDpi(5, dpi));

            const bool accHovered = (viewModel.hovered.action == FlyoutAction::ToggleOptionsSection);
            if (accHovered) {
                DrawRoundedPanel(
                    memDc, layout.optionsToggleBtn, btnRad, pal.buttonHover, pal.buttonHover);
            }
            const std::wstring accGlyph = viewModel.optionsExpanded ? L"\x25BE " : L"\x25B8 ";
            const std::wstring accLabel =
                accGlyph + ((viewModel.activeTab == model::DashboardTab::Network)
                                ? L"Network Options"
                                : L"To-Do Options");
            SelectObject(memDc, labelFont_);
            SetTextColor(memDc, pal.textSecondary);
            RECT accRect = layout.optionsToggleBtn;
            accRect.left += ScaleByDpi(4, dpi);
            DrawTextW(memDc,
                      accLabel.c_str(),
                      static_cast<int>(accLabel.size()),
                      &accRect,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }

        if (isNonEmptyRect(layout.tabSettingsBtn)) {
            drawSidebarDivider(layout.tabSettingsBtn.top - ScaleByDpi(6, dpi));
        }

        // Main Content Pane Header
        SelectObject(memDc, titleFont_);
        SetTextColor(memDc, pal.textPrimary);
        RECT mainTitleRect = layout.headerRect;
        const wchar_t* mainTitle =
            (viewModel.activeTab == model::DashboardTab::Network)
                ? L"Network"
                : ((viewModel.activeTab == model::DashboardTab::Todo) ? L"To-Do" : L"Settings");
        DrawTextW(memDc,
                  mainTitle,
                  -1,
                  &mainTitleRect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        SelectObject(memDc, smallFont_);
        SetTextColor(memDc, pal.textSecondary);
        const std::wstring rightMeta =
            (viewModel.activeTab == model::DashboardTab::Network)
                ? (L"Uptime " + Utf8ToWide(cli::DashboardStats::FormatUptime(stats.UptimeSeconds())))
                : ((viewModel.activeTab == model::DashboardTab::Todo) ? todoSummary
                                                                      : L"Network & Widget");
        RECT mainMetaRect = layout.headerRect;
        DrawTextW(memDc,
                  rightMeta.c_str(),
                  static_cast<int>(rightMeta.size()),
                  &mainMetaRect,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    } else {
        // --- Compact Widget Flyout Header & Top Tab Bar ---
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

        drawButton(layout.tabNetworkBtn,
                   L"Network",
                   viewModel.activeTab == model::DashboardTab::Network,
                   viewModel.hovered.action == FlyoutAction::SelectTabNetwork,
                   false);
        drawButton(layout.tabTodoBtn,
                   todoTabLabel,
                   viewModel.activeTab == model::DashboardTab::Todo,
                   viewModel.hovered.action == FlyoutAction::SelectTabTodo,
                   false);
        drawButton(layout.tabSettingsBtn,
                   L"Settings",
                   viewModel.activeTab == model::DashboardTab::Settings,
                   viewModel.hovered.action == FlyoutAction::SelectTabSettings,
                   false);
    }

    const std::wstring switchLabel = isAppWindow ? L"\x2199 Flyout" : L"\x2197 Window";
    drawButton(layout.modeSwitchBtn,
               switchLabel,
               false,
               viewModel.hovered.action == FlyoutAction::ToggleDashboardMode,
               false);

    if (effectiveTab == model::DashboardTab::Network) {
        // --- Network Tab Content ---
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

        // 60-second sparkline graph card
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

            const model::NetworkActivitySnapshot emptyAct{};
            const model::NetworkActivitySnapshot& act =
                (viewModel.activity != nullptr) ? *viewModel.activity : emptyAct;

            const auto filteredApps = telemetry::NetworkActivityMonitor::AggregateByApp(
                act.connections, viewModel.activityFilter);
            const auto filteredConns = telemetry::NetworkActivityMonitor::FilterConnections(
                act.connections, viewModel.activityFilter);
            const size_t itemCount = (viewModel.activityView == model::ActivityViewMode::ByApp)
                                         ? filteredApps.size()
                                         : filteredConns.size();

            // Header title + compact toggle/filter pills
            const std::wstring actTitle =
                L"Network Activity (" + std::to_wstring(itemCount) + L")";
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
                const COLORREF fill = active ? pal.buttonActive
                                             : (hovered ? pal.buttonHover : pal.buttonBg);
                const COLORREF tx   = active ? pal.buttonActiveTx : pal.textSecondary;
                DrawRoundedPanel(memDc, r, ScaleByDpi(4, dpi), fill, active ? fill : pal.cardBorder);
                SelectObject(memDc, smallFont_);
                SetTextColor(memDc, tx);
                RECT tr = r;
                DrawTextW(memDc, text, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            };

            drawMiniPill(layout.activityViewAppBtn,
                         L"By App",
                         viewModel.activityView == model::ActivityViewMode::ByApp,
                         viewModel.hovered.action == FlyoutAction::ActivityViewByApp);
            drawMiniPill(layout.activityViewConnsBtn,
                         L"Conns",
                         viewModel.activityView == model::ActivityViewMode::Connections,
                         viewModel.hovered.action == FlyoutAction::ActivityViewConnections);
            drawMiniPill(layout.activityFilterAllBtn,
                         L"All",
                         viewModel.activityFilter == model::ActivityFilter::All,
                         viewModel.hovered.action == FlyoutAction::ActivityFilterAll);
            drawMiniPill(layout.activityFilterWebBtn,
                         L"Web",
                         viewModel.activityFilter == model::ActivityFilter::Browsers,
                         viewModel.hovered.action == FlyoutAction::ActivityFilterBrowsers);
            drawMiniPill(layout.activityFilterBgBtn,
                         L"BG",
                         viewModel.activityFilter == model::ActivityFilter::Background,
                         viewModel.hovered.action == FlyoutAction::ActivityFilterBackground);

            // Subtle header divider line
            HPEN    actDivPen = CreatePen(PS_SOLID, 1, pal.gridLine);
            HGDIOBJ oldActPen = SelectObject(memDc, actDivPen);
            const int divY    = layout.activityListRect.top - ScaleByDpi(2, dpi);
            MoveToEx(memDc, layout.activityListRect.left, divY, nullptr);
            LineTo(memDc, layout.activityListRect.right, divY);
            SelectObject(memDc, oldActPen);
            DeleteObject(actDivPen);

            if (itemCount == 0) {
                SelectObject(memDc, smallFont_);
                SetTextColor(memDc, pal.textSecondary);
                RECT emptyR = layout.activityListRect;
                DrawTextW(memDc,
                          L"No matching active connections right now",
                          -1,
                          &emptyR,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            } else {
                const int savedDc = SaveDC(memDc);
                IntersectClipRect(memDc,
                                  layout.activityListRect.left,
                                  layout.activityListRect.top,
                                  layout.activityListRect.right,
                                  layout.activityListRect.bottom);

                const int listW    = layout.activityListRect.right - layout.activityListRect.left;
                const int listH    = layout.activityListRect.bottom - layout.activityListRect.top;
                const int scrollW  = ScaleByDpi(7, dpi);
                const int rowW     = std::max(40, listW - scrollW);
                const int rowH     = ScaleByDpi(
                    (viewModel.activityView == model::ActivityViewMode::ByApp)
                        ? kBaseActivityAppRowH
                        : kBaseActivityConnRowH,
                    dpi);
                const int totalH   = static_cast<int>(itemCount) * rowH;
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

                int ry = layout.activityListRect.top - scrlClmp;
                if (viewModel.activityView == model::ActivityViewMode::ByApp) {
                    const int dotSize  = ScaleByDpi(6, dpi);
                    const int badgeW   = ScaleByDpi(32, dpi);
                    const int badgeH   = ScaleByDpi(15, dpi);
                    const int metaW    = ScaleByDpi(92, dpi);

                    for (const auto& app : filteredApps) {
                        const int rowTop    = ry;
                        const int rowBottom = ry + rowH;
                        ry += rowH;
                        if (rowBottom <= layout.activityListRect.top ||
                            rowTop >= layout.activityListRect.bottom) {
                            continue;
                        }

                        const int rxL   = layout.activityListRect.left + ScaleByDpi(2, dpi);
                        const int rxR   = layout.activityListRect.left + rowW - ScaleByDpi(2, dpi);
                        const int line1B = rowTop + ScaleByDpi(18, dpi);

                        // Active pulse dot
                        const COLORREF dotCol =
                            app.hasRecentActivity ? pal.downloadAccent : pal.cardBorder;
                        const int dotY = rowTop + (ScaleByDpi(18, dpi) - dotSize) / 2;
                        DrawRoundedPanel(memDc,
                                         RECT{rxL, dotY, rxL + dotSize, dotY + dotSize},
                                         dotSize,
                                         dotCol,
                                         dotCol);

                        // Category pill (Web / BG / App) right after dot
                        const int badgeX = rxL + dotSize + ScaleByDpi(6, dpi);
                        const int badgeY = rowTop + (ScaleByDpi(18, dpi) - badgeH) / 2;
                        const RECT badgeR{badgeX, badgeY, badgeX + badgeW, badgeY + badgeH};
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

                        // App executable name
                        RECT nameR{badgeR.right + ScaleByDpi(6, dpi), rowTop, rxR - metaW, line1B};
                        SelectObject(memDc, labelFont_);
                        SetTextColor(memDc, pal.textPrimary);
                        DrawTextW(memDc,
                                  app.processName.c_str(),
                                  static_cast<int>(app.processName.size()),
                                  &nameR,
                                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                        // Right-aligned direction + connection count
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

                        // Line 2: Resolved websites / remote domains
                        std::wstring hostsLine;
                        for (size_t hi = 0; hi < app.topHosts.size(); ++hi) {
                            if (hi > 0) {
                                hostsLine += L", ";
                            }
                            hostsLine += app.topHosts[hi];
                        }
                        if (hostsLine.empty()) {
                            hostsLine = L"Active socket";
                        }
                        RECT hostR{badgeX, line1B, rxR, rowBottom - ScaleByDpi(2, dpi)};
                        SelectObject(memDc, smallFont_);
                        SetTextColor(memDc, pal.textSecondary);
                        DrawTextW(memDc,
                                  hostsLine.c_str(),
                                  static_cast<int>(hostsLine.size()),
                                  &hostR,
                                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                    }
                } else {
                    const int dirW  = ScaleByDpi(34, dpi);
                    const int appW  = ScaleByDpi(108, dpi);
                    const int portW = ScaleByDpi(74, dpi);

                    for (const auto& conn : filteredConns) {
                        const int rowTop    = ry;
                        const int rowBottom = ry + rowH;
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

                        RECT appR{dirR.right + ScaleByDpi(4, dpi), rowTop, dirR.right + ScaleByDpi(4, dpi) + appW, rowBottom};
                        SelectObject(memDc, labelFont_);
                        SetTextColor(memDc, pal.textPrimary);
                        DrawTextW(memDc,
                                  conn.processName.c_str(),
                                  static_cast<int>(conn.processName.size()),
                                  &appR,
                                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                        const std::wstring portStr =
                            telemetry::NetworkActivityMonitor::FormatPortTag(conn.remotePort, conn.protocol);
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
                        RECT hostR{appR.right + ScaleByDpi(6, dpi), rowTop, portR.left - ScaleByDpi(4, dpi), rowBottom};
                        SelectObject(memDc, smallFont_);
                        SetTextColor(memDc, pal.textSecondary);
                        DrawTextW(memDc,
                                  hostStr.c_str(),
                                  static_cast<int>(hostStr.size()),
                                  &hostR,
                                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                    }
                }

                // Subtle vertical scrollbar thumb
                if (totalH > listH && listH > 12) {
                    const int thumbH   = std::max(ScaleByDpi(18, dpi), (listH * listH) / totalH);
                    const int trackH   = std::max(1, listH - thumbH);
                    const int thumbTop = layout.activityListRect.top +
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

        if (isNonEmptyRect(layout.optionsPlacementLbl)) {
            SelectObject(memDc, smallFont_);
            SetTextColor(memDc, pal.textSecondary);
            RECT lbl = layout.optionsPlacementLbl;
            DrawTextW(memDc, L"Widget Mode", -1, &lbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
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
        if (isNonEmptyRect(layout.optionsUnitsLbl)) {
            SelectObject(memDc, smallFont_);
            SetTextColor(memDc, pal.textSecondary);
            RECT lbl = layout.optionsUnitsLbl;
            DrawTextW(memDc, L"Speed Unit", -1, &lbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        drawButton(layout.unitBytesBtn,
                   L"B/s",
                   viewModel.speedUnit == model::SpeedUnit::BytesPerSec,
                   viewModel.hovered.action == FlyoutAction::UnitBytes,
                   false);
        drawButton(layout.unitBitsBtn,
                   L"bps",
                   viewModel.speedUnit == model::SpeedUnit::BitsPerSec,
                   viewModel.hovered.action == FlyoutAction::UnitBits,
                   false);
        drawButton(layout.resetBtn,
                   L"Clear Stats",
                   false,
                   viewModel.hovered.action == FlyoutAction::ResetStats,
                   false);
    } else if (effectiveTab == model::DashboardTab::Settings) {
        // --- Settings Tab Content ---
        auto drawSettingsCard = [&](const RECT& cardRect, const RECT& lblRect, const wchar_t* title) {
            if (isNonEmptyRect(cardRect)) {
                DrawRoundedPanel(memDc, cardRect, radius, pal.cardBackground, pal.cardBorder);
            }
            if (isNonEmptyRect(lblRect)) {
                SelectObject(memDc, isAppWindow ? labelFont_ : smallFont_);
                SetTextColor(memDc, isAppWindow ? pal.textPrimary : pal.textSecondary);
                RECT r = lblRect;
                DrawTextW(memDc, title, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        };

        drawSettingsCard(layout.settingsPlacementCard,
                         layout.settingsPlacementLbl,
                         L"Widget Placement");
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
                   isAppWindow ? L"Bytes/s (KB/s, MB/s)" : L"B/s",
                   viewModel.speedUnit == model::SpeedUnit::BytesPerSec,
                   viewModel.hovered.action == FlyoutAction::UnitBytes,
                   false);
        drawButton(layout.unitBitsBtn,
                   isAppWindow ? L"Bits/s (Kbps, Mbps)" : L"bps",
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
                   isAppWindow ? L"\x2193 Download" : L"\x2193 Down",
                   viewModel.speedVisibility == model::SpeedVisibility::DownloadOnly,
                   viewModel.hovered.action == FlyoutAction::VisDownloadOnly,
                   false);
        drawButton(layout.visUpBtn,
                   isAppWindow ? L"\x2191 Upload" : L"\x2191 Up",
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
    } else {
        // --- To-Do Tab Content ---
        if (isNonEmptyRect(layout.todoHeaderRect)) {
            SelectObject(memDc, labelFont_);
            SetTextColor(memDc, pal.textSecondary);
            RECT hdrRect = layout.todoHeaderRect;
            DrawTextW(memDc,
                      todoSummary.c_str(),
                      static_cast<int>(todoSummary.size()),
                      &hdrRect,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }

        drawButton(layout.todoAddBtn,
                   isAppWindow ? L"+ Add Task" : L"Add+",
                   !viewModel.addingTodo,
                   viewModel.hovered.action == FlyoutAction::TodoStartAdd,
                   false);

        // Direct (AppWindow) or expandable (Flyout) single-line long-text input + accept button
        if (isNonEmptyRect(layout.todoInputBox)) {
            DrawRoundedPanel(memDc, layout.todoInputBox, btnRad, pal.inputBg, pal.buttonActive);
            drawButton(layout.todoAcceptBtn,
                       L"\x2714",
                       false,
                       viewModel.hovered.action == FlyoutAction::TodoAcceptInput,
                       false,
                       true);
        }

        // Scrollable checkbox list container
        DrawRoundedPanel(memDc, layout.todoListRect, radius, pal.cardBackground, pal.cardBorder);

        const auto rows =
            ComputeTodoRows(layout.todoListRect, todos, viewModel.todoScroll, dpi, isAppWindow);
        if (todos.empty()) {
            SelectObject(memDc, smallFont_);
            SetTextColor(memDc, pal.textSecondary);
            RECT emptyRect = layout.todoListRect;
            const wchar_t* emptyPrompt =
                isAppWindow ? L"No tasks yet \x2014 type above and press Enter"
                            : L"No tasks yet \x2014 open Window to add tasks";
            DrawTextW(memDc,
                      emptyPrompt,
                      -1,
                      &emptyRect,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        } else {
            // Clip drawing strictly inside the rounded list card
            const int savedDc = SaveDC(memDc);
            IntersectClipRect(memDc,
                              layout.todoListRect.left + 2,
                              layout.todoListRect.top + 2,
                              layout.todoListRect.right - 2,
                              layout.todoListRect.bottom - 2);

            const int checkRad = ScaleByDpi(4, dpi);
            for (const auto& row : rows) {
                const auto it = std::find_if(todos.begin(),
                                             todos.end(),
                                             [&row](const todo::TodoItem& t) {
                                                 return t.id == row.itemId;
                                             });
                if (it == todos.end()) {
                    continue;
                }

                const bool rowHovered =
                    (viewModel.hovered.itemId == row.itemId) &&
                    (viewModel.hovered.action == FlyoutAction::TodoToggleItem ||
                     viewModel.hovered.action == FlyoutAction::TodoDeleteItem);
                if (rowHovered) {
                    DrawRoundedPanel(memDc, row.rowRect, btnRad, pal.buttonBg, pal.buttonBg);
                }

                // Checkbox
                if (it->completed) {
                    DrawRoundedPanel(
                        memDc, row.checkRect, checkRad, pal.acceptBg, pal.acceptBg);
                    SelectObject(memDc, smallFont_);
                    SetTextColor(memDc, RGB(255, 255, 255));
                    RECT chkTxt = row.checkRect;
                    DrawTextW(memDc,
                              L"\x2713",
                              -1,
                              &chkTxt,
                              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                } else {
                    DrawRoundedPanel(
                        memDc, row.checkRect, checkRad, pal.inputBg, pal.textSecondary);
                }

                // Task text (wraps up to 2 lines cleanly for long text, strikethrough when completed)
                SelectObject(memDc, it->completed ? strikeFont_ : smallFont_);
                SetTextColor(memDc, it->completed ? pal.textSecondary : pal.textPrimary);
                RECT txtRect = row.textRect;
                DrawTextW(memDc,
                          it->text.c_str(),
                          static_cast<int>(it->text.size()),
                          &txtRect,
                          DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);

                // Hover delete '×' button (Window mode only)
                const bool delHovered = (viewModel.hovered.action == FlyoutAction::TodoDeleteItem &&
                                         viewModel.hovered.itemId == row.itemId);
                if (isNonEmptyRect(row.deleteBtn) && (rowHovered || delHovered)) {
                    if (delHovered) {
                        DrawRoundedPanel(
                            memDc, row.deleteBtn, checkRad, pal.dangerHover, pal.dangerHover);
                    }
                    SelectObject(memDc, labelFont_);
                    SetTextColor(memDc, delHovered ? RGB(255, 255, 255) : pal.textSecondary);
                    RECT delTxt = row.deleteBtn;
                    DrawTextW(memDc,
                              L"\x00D7",
                              -1,
                              &delTxt,
                              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
            }

            // Subtle vertical scrollbar thumb when content exceeds viewport height
            const int rowH       = ScaleByDpi(kBaseTodoRowH, dpi);
            const int totalH     = static_cast<int>(todos.size()) * rowH;
            const int viewportH  = (layout.todoListRect.bottom - layout.todoListRect.top) - ScaleByDpi(8, dpi);
            if (totalH > viewportH && viewportH > 12) {
                const int maxScroll   = totalH - viewportH;
                const int thumbH      = std::max(ScaleByDpi(18, dpi), (viewportH * viewportH) / totalH);
                const int trackH      = std::max(1, viewportH - thumbH);
                const int scrollClmp  = std::clamp(viewModel.todoScroll, 0, maxScroll);
                const int thumbTop    = layout.todoListRect.top + ScaleByDpi(4, dpi) +
                                        (scrollClmp * trackH) / std::max(1, maxScroll);
                const RECT thumbRect{layout.todoListRect.right - ScaleByDpi(5, dpi),
                                     thumbTop,
                                     layout.todoListRect.right - ScaleByDpi(2, dpi),
                                     thumbTop + thumbH};
                DrawRoundedPanel(memDc, thumbRect, 2, pal.cardBorder, pal.cardBorder);
            }

            RestoreDC(memDc, savedDc);
        }

        const std::wstring clearLabel =
            (completedCount > 0) ? (L"Clear Done (" + std::to_wstring(completedCount) + L")")
                                 : L"Clear Done";
        drawButton(layout.todoClearBtn,
                   clearLabel,
                   false,
                   viewModel.hovered.action == FlyoutAction::TodoClearCompleted,
                   false);
    }

    // Shared footer Exit button
    drawButton(layout.exitBtn,
               L"Exit",
               false,
               viewModel.hovered.action == FlyoutAction::Exit,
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
    fontDpi_    = effectiveDpi;
    titleFont_  = CreateUiFont(10, effectiveDpi, FW_SEMIBOLD);
    valueFont_  = CreateUiFont(12, effectiveDpi, FW_BOLD);
    labelFont_  = CreateUiFont(9, effectiveDpi, FW_SEMIBOLD);
    smallFont_  = CreateUiFont(8, effectiveDpi, FW_NORMAL);
    strikeFont_ = CreateUiFont(8, effectiveDpi, FW_NORMAL, TRUE);

    if (editHwnd_ != nullptr && IsWindow(editHwnd_) && smallFont_ != nullptr) {
        SendMessageW(editHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(smallFont_), TRUE);
    }

    return titleFont_ != nullptr && valueFont_ != nullptr && labelFont_ != nullptr &&
           smallFont_ != nullptr && strikeFont_ != nullptr;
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
    del(strikeFont_);
    fontDpi_ = 0;
}

void FlyoutMenu::EnsureInputBrush(COLORREF bgColor) {
    if (inputBrush_ == nullptr || inputBrushColor_ != bgColor) {
        DestroyInputBrush();
        inputBrush_      = CreateSolidBrush(bgColor);
        inputBrushColor_ = bgColor;
    }
}

void FlyoutMenu::DestroyInputBrush() noexcept {
    if (inputBrush_ != nullptr) {
        DeleteObject(inputBrush_);
        inputBrush_      = nullptr;
        inputBrushColor_ = CLR_INVALID;
    }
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

void FlyoutMenu::SyncEditControlVisibility() {
    if (editHwnd_ == nullptr || !IsWindow(editHwnd_)) {
        return;
    }

    const bool showEdit = (viewModel_.activeTab == model::DashboardTab::Todo) &&
                          (windowMode_ == model::DashboardMode::AppWindow || viewModel_.addingTodo);
    if (showEdit) {
        const RECT& r     = layout_.todoEditRect;
        const int   wantW = std::max<int>(10, r.right - r.left);
        const int   wantH = std::max<int>(10, r.bottom - r.top);

        // Avoid redundant SetWindowPos/WM_SETFONT on 1 Hz ticks so active typing never flickers.
        RECT curClient{0, 0, 0, 0};
        if (GetWindowRect(editHwnd_, &curClient) && hwnd_ != nullptr) {
            MapWindowPoints(nullptr, hwnd_, reinterpret_cast<LPPOINT>(&curClient), 2);
        }
        const bool alreadyVisible = (IsWindowVisible(editHwnd_) != FALSE);
        const bool geomMatches    = (curClient.left == r.left && curClient.top == r.top &&
                                     (curClient.right - curClient.left) == wantW &&
                                     (curClient.bottom - curClient.top) == wantH);
        if (!alreadyVisible || !geomMatches) {
            SetWindowPos(editHwnd_, HWND_TOP, r.left, r.top, wantW, wantH, SWP_SHOWWINDOW | SWP_NOACTIVATE);
            if (!alreadyVisible && smallFont_ != nullptr) {
                SendMessageW(editHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(smallFont_), TRUE);
            }
        }
    } else if (IsWindowVisible(editHwnd_) != FALSE) {
        ShowWindow(editHwnd_, SW_HIDE);
    }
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
    layout_ = ComputeLayout(w,
                            h,
                            dpi,
                            viewModel_.addingTodo,
                            viewModel_.dashboardMode,
                            viewModel_.activeTab,
                            viewModel_.optionsExpanded);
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

void FlyoutMenu::BeginTodoInput() {
    viewModel_.addingTodo = true;
    RecalculateLayoutFromClient();
    SyncEditControlVisibility();

    if (editHwnd_ != nullptr && IsWindow(editHwnd_)) {
        if (windowMode_ == model::DashboardMode::Flyout) {
            SetWindowTextW(editHwnd_, L"");
        }
        SetFocus(editHwnd_);
    }
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void FlyoutMenu::CommitTodoInput() {
    const bool isAlwaysVisible =
        (windowMode_ == model::DashboardMode::AppWindow &&
         viewModel_.activeTab == model::DashboardTab::Todo);
    if (!viewModel_.addingTodo && !isAlwaysVisible) {
        return;
    }

    std::wstring text;
    if (editHwnd_ != nullptr && IsWindow(editHwnd_)) {
        const int len = GetWindowTextLengthW(editHwnd_);
        if (len > 0) {
            text.assign(static_cast<size_t>(len), L'\0');
            GetWindowTextW(editHwnd_, text.data(), len + 1);
        }
        SetWindowTextW(editHwnd_, L"");
    }

    const std::wstring trimmed = todo::TodoStore::TrimWhitespace(text);
    viewModel_.addingTodo      = false;
    viewModel_.todoScroll      = 0;

    RecalculateLayoutFromClient();
    SyncEditControlVisibility();

    if (isAlwaysVisible && editHwnd_ != nullptr && IsWindow(editHwnd_)) {
        SetFocus(editHwnd_);
    } else if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        SetFocus(hwnd_);
    }

    if (!trimmed.empty() && onTodoAdd_) {
        onTodoAdd_(trimmed);
    }

    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void FlyoutMenu::CancelTodoInput() {
    const bool isAlwaysVisible =
        (windowMode_ == model::DashboardMode::AppWindow &&
         viewModel_.activeTab == model::DashboardTab::Todo);
    if (!viewModel_.addingTodo && !isAlwaysVisible) {
        return;
    }

    viewModel_.addingTodo = false;
    if (editHwnd_ != nullptr && IsWindow(editHwnd_)) {
        SetWindowTextW(editHwnd_, L"");
    }

    RecalculateLayoutFromClient();
    SyncEditControlVisibility();

    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        SetFocus(hwnd_);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void FlyoutMenu::UpdateHover(int x, int y) {
    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    if (viewModel_.activeTab == model::DashboardTab::Todo && viewModel_.todos != nullptr) {
        todoRows_ = ComputeTodoRows(layout_.todoListRect,
                                    *viewModel_.todos,
                                    viewModel_.todoScroll,
                                    dpi,
                                    windowMode_ == model::DashboardMode::AppWindow);
    } else {
        todoRows_.clear();
    }

    const FlyoutHitResult hit =
        HitTest(x, y, viewModel_.activeTab, viewModel_.addingTodo, layout_, todoRows_);
    if (hit.action != viewModel_.hovered.action || hit.itemId != viewModel_.hovered.itemId) {
        viewModel_.hovered = hit;
        if (hwnd_ != nullptr && IsWindow(hwnd_)) {
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
}

void FlyoutMenu::ScrollTodoList(int deltaNotches) {
    if (viewModel_.activeTab != model::DashboardTab::Todo || viewModel_.todos == nullptr) {
        return;
    }
    const int dpi     = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    const int rowH    = ScaleByDpi(kBaseTodoRowH, dpi);
    const int listH   = (layout_.todoListRect.bottom - layout_.todoListRect.top) - ScaleByDpi(8, dpi);
    const int totalH  = static_cast<int>(viewModel_.todos->size()) * rowH;
    const int maxScrl = std::max(0, totalH - std::max(1, listH));

    viewModel_.todoScroll = std::clamp(viewModel_.todoScroll - deltaNotches * rowH, 0, maxScrl);
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void FlyoutMenu::ScrollActivityList(int deltaNotches) {
    if (windowMode_ != model::DashboardMode::AppWindow ||
        viewModel_.activeTab != model::DashboardTab::Network || viewModel_.activity == nullptr) {
        return;
    }
    const int dpi  = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    const int rowH = ScaleByDpi(
        (viewModel_.activityView == model::ActivityViewMode::ByApp)
            ? kBaseActivityAppRowH
            : kBaseActivityConnRowH,
        dpi);
    const size_t count =
        (viewModel_.activityView == model::ActivityViewMode::ByApp)
            ? telemetry::NetworkActivityMonitor::AggregateByApp(
                  viewModel_.activity->connections, viewModel_.activityFilter)
                  .size()
            : telemetry::NetworkActivityMonitor::FilterConnections(
                  viewModel_.activity->connections, viewModel_.activityFilter)
                  .size();
    const int listH   = layout_.activityListRect.bottom - layout_.activityListRect.top;
    const int totalH  = static_cast<int>(count) * rowH;
    const int maxScrl = std::max(0, totalH - std::max(1, listH));

    viewModel_.activityScroll =
        std::clamp(viewModel_.activityScroll - deltaNotches * rowH, 0, maxScrl);
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

LRESULT CALLBACK FlyoutMenu::EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<FlyoutMenu*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self != nullptr) {
        if (msg == WM_KEYDOWN) {
            if (wParam == VK_RETURN) {
                PostMessageW(self->hwnd_, kMsgCommitTodo, 0, 0);
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                PostMessageW(self->hwnd_, kMsgCancelTodo, 0, 0);
                return 0;
            }
        } else if (msg == WM_CHAR) {
            // Suppress Windows error beep on Enter / Escape inside single-line EDIT
            if (wParam == VK_RETURN || wParam == VK_ESCAPE) {
                return 0;
            }
        }
        if (self->origEditProc_ != nullptr) {
            return CallWindowProcW(self->origEditProc_, hwnd, msg, wParam, lParam);
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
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

        case WM_CTLCOLOREDIT: {
            const FlyoutPalette pal = GetPaletteForTheme(viewModel_.theme);
            EnsureInputBrush(pal.inputBg);
            HDC editDc = reinterpret_cast<HDC>(wParam);
            SetTextColor(editDc, pal.textPrimary);
            SetBkColor(editDc, pal.inputBg);
            return reinterpret_cast<LRESULT>(inputBrush_);
        }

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
            if (notches != 0) {
                if (viewModel_.activeTab == model::DashboardTab::Network) {
                    ScrollActivityList(notches);
                } else {
                    ScrollTodoList(notches);
                }
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            const int x   = static_cast<short>(LOWORD(lParam));
            const int y   = static_cast<short>(HIWORD(lParam));
            const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
            if (viewModel_.activeTab == model::DashboardTab::Todo && viewModel_.todos != nullptr) {
                todoRows_ = ComputeTodoRows(layout_.todoListRect,
                                            *viewModel_.todos,
                                            viewModel_.todoScroll,
                                            dpi,
                                            windowMode_ == model::DashboardMode::AppWindow);
            } else {
                todoRows_.clear();
            }

            const FlyoutHitResult hit =
                HitTest(x, y, viewModel_.activeTab, viewModel_.addingTodo, layout_, todoRows_);

            if (hit.action == FlyoutAction::ToggleOptionsSection) {
                viewModel_.optionsExpanded = !viewModel_.optionsExpanded;
                RecalculateLayoutFromClient();
                SyncEditControlVisibility();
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
            if (hit.action == FlyoutAction::ActivityFilterAll) {
                viewModel_.activityFilter = model::ActivityFilter::All;
                viewModel_.activityScroll = 0;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (hit.action == FlyoutAction::ActivityFilterBrowsers) {
                viewModel_.activityFilter = model::ActivityFilter::Browsers;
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
            if (hit.action == FlyoutAction::TodoStartAdd) {
                BeginTodoInput();
                return 0;
            }
            if (hit.action == FlyoutAction::TodoAcceptInput) {
                CommitTodoInput();
                return 0;
            }
            if (hit.action == FlyoutAction::None &&
                viewModel_.activeTab == model::DashboardTab::Todo &&
                PointInRect(x, y, layout_.todoInputBox) && editHwnd_ != nullptr &&
                IsWindow(editHwnd_)) {
                SetFocus(editHwnd_);
                return 0;
            }
            if (hit.action != FlyoutAction::None && onAction_) {
                onAction_(hit.action, hit.itemId);
            }
            return 0;
        }

        case kMsgCommitTodo:
            CommitTodoInput();
            return 0;

        case kMsgCancelTodo:
            CancelTodoInput();
            return 0;

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                if (viewModel_.addingTodo) {
                    CancelTodoInput();
                } else if (windowMode_ == model::DashboardMode::Flyout) {
                    Hide();
                }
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
                    layout_ = ComputeLayout(clientW,
                                            clientH,
                                            dpi,
                                            viewModel_.addingTodo,
                                            viewModel_.dashboardMode,
                                            viewModel_.activeTab,
                                            viewModel_.optionsExpanded);
                    SyncEditControlVisibility();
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
                SyncEditControlVisibility();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_CLOSE:
            // Closing the App Window via 'X' hides the dashboard while keeping the widget alive.
            if (windowMode_ == model::DashboardMode::AppWindow) {
                NotifyAppWindowBounds();
                Hide();
                return 0;
            }
            break;

        case WM_ACTIVATE:
            // Auto-dismiss on click-outside ONLY in compact Flyout mode; App Window stays open.
            if (windowMode_ == model::DashboardMode::Flyout && LOWORD(wParam) == WA_INACTIVE) {
                HWND activating = reinterpret_cast<HWND>(lParam);
                if (activating == nullptr || activating != editHwnd_) {
                    Hide();
                }
                return 0;
            }
            break;

        default:
            break;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace netspeed::ui
