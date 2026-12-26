#include "netspeed/app/AppController.h"

#include "resource.h"

#include <utility>

namespace netspeed::app {

AppController::AppController(std::wstring mutexName, config::ConfigManager configManager)
    : mutexName_(std::move(mutexName)), configManager_(std::move(configManager)) {}

AppController::~AppController() {
    StopTelemetryTimer();
    StopRecoveryTimer();
    networkMonitor_.Shutdown();
    flyoutMenu_.Shutdown();
    if (sentinelHwnd_ != nullptr && IsWindow(sentinelHwnd_)) {
        DestroyWindow(sentinelHwnd_);
        sentinelHwnd_ = nullptr;
    }
    renderer_.Shutdown();
    ReleaseSingleInstanceMutex();
}

int AppController::Run(HINSTANCE instance, int showCmd) {
    instance_          = instance;
    userRequestedExit_ = false;
    (void)showCmd;

    if (!AcquireSingleInstanceMutex()) {
        return 0;
    }

    // Embedded manifest declares PerMonitorV2; reinforce via Win32 API when available.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    config_                     = configManager_.Load();
    lastSavedConfig_            = config_;
    todoStore_.Load();
    displayContext_.systemTheme = ui::WidgetRenderer::DetectSystemTheme();
    taskbarCreatedMsg_          = taskbar::TaskbarDocker::RegisterTaskbarCreatedMessage();

    // Baseline telemetry & initial display strings so frame 1 renders cleanly.
    const auto& initialSnapshot = telemetryEngine_.Update();
    lastTickTimestampMs_        = initialSnapshot.tickTimestampMs;
    latestSpeeds_ =
        telemetry::TelemetryEngine::FormatSnapshot(initialSnapshot, config_.speedUnit);

    if (!RegisterWindowClasses(instance_)) {
        return 1;
    }
    if (!CreateSentinelWindow(instance_)) {
        return 1;
    }
    if (!CreateWidgetWindow(instance_)) {
        return 1;
    }

    flyoutMenu_.Initialize(
        instance_,
        [this](ui::FlyoutAction action, uint64_t itemId) { OnFlyoutAction(action, itemId); },
        [this](const std::wstring& taskText) { OnTodoAdded(taskText); },
        [this](int x, int y, int w, int h) { OnAppWindowBoundsChanged(x, y, w, h); },
        config_.dashboardMode);

    taskbarDocker_.RefreshTaskbarGeometry(displayContext_);
    taskbarDocker_.ApplyDisplayMode(windowState_, displayContext_, config_);
    renderer_.Initialize(windowState_.hwnd, displayContext_, ResolveEffectiveMode(windowState_));

    // Push initial premultiplied ARGB surface before showing so the full container is immediately clickable.
    RenderWidget();

    // Never steal foreground focus when appearing on startup.
    ShowWindow(windowState_.hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(windowState_.hwnd);
    StartTelemetryTimer();

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    return static_cast<int>(msg.wParam);
}

bool AppController::AcquireSingleInstanceMutex() {
    if (singleInstanceMutex_ != nullptr) {
        return true;
    }
    singleInstanceMutex_ = CreateMutexW(nullptr, TRUE, mutexName_.c_str());
    if (!singleInstanceMutex_) {
        return false;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        ReleaseSingleInstanceMutex();
        return false;
    }
    return true;
}

void AppController::ReleaseSingleInstanceMutex() noexcept {
    if (singleInstanceMutex_ != nullptr) {
        CloseHandle(singleInstanceMutex_);
        singleInstanceMutex_ = nullptr;
    }
}

CommandOutcome AppController::ReduceCommand(UINT                      commandId,
                                            model::UserConfiguration& config) noexcept {
    CommandOutcome outcome{};

    switch (commandId) {
        case IDM_MODE_DOCKED:
            if (config.displayMode != model::DisplayMode::Docked) {
                config.displayMode    = model::DisplayMode::Docked;
                outcome.configChanged = true;
                outcome.modeChanged   = true;
            }
            break;

        case IDM_MODE_FLOATING:
            if (config.displayMode != model::DisplayMode::Floating) {
                config.displayMode    = model::DisplayMode::Floating;
                outcome.configChanged = true;
                outcome.modeChanged   = true;
            }
            break;

        case IDM_UNIT_BYTES:
            if (config.speedUnit != model::SpeedUnit::BytesPerSec) {
                config.speedUnit      = model::SpeedUnit::BytesPerSec;
                outcome.configChanged = true;
                outcome.unitChanged   = true;
            }
            break;

        case IDM_UNIT_BITS:
            if (config.speedUnit != model::SpeedUnit::BitsPerSec) {
                config.speedUnit      = model::SpeedUnit::BitsPerSec;
                outcome.configChanged = true;
                outcome.unitChanged   = true;
            }
            break;

        case IDM_DASHBOARD_FLYOUT:
            if (config.dashboardMode != model::DashboardMode::Flyout) {
                config.dashboardMode         = model::DashboardMode::Flyout;
                if (config.lastActiveTab == model::DashboardTab::Settings) {
                    config.lastActiveTab = model::DashboardTab::Network;
                }
                outcome.configChanged        = true;
                outcome.dashboardModeChanged = true;
            }
            break;

        case IDM_DASHBOARD_APPWINDOW:
            if (config.dashboardMode != model::DashboardMode::AppWindow) {
                config.dashboardMode         = model::DashboardMode::AppWindow;
                outcome.configChanged        = true;
                outcome.dashboardModeChanged = true;
            }
            break;

        case IDM_VIS_BOTH:
            if (config.speedVisibility != model::SpeedVisibility::Both) {
                config.speedVisibility    = model::SpeedVisibility::Both;
                outcome.configChanged     = true;
                outcome.visibilityChanged = true;
            }
            break;

        case IDM_VIS_DOWNLOAD:
            if (config.speedVisibility != model::SpeedVisibility::DownloadOnly) {
                config.speedVisibility    = model::SpeedVisibility::DownloadOnly;
                outcome.configChanged     = true;
                outcome.visibilityChanged = true;
            }
            break;

        case IDM_VIS_UPLOAD:
            if (config.speedVisibility != model::SpeedVisibility::UploadOnly) {
                config.speedVisibility    = model::SpeedVisibility::UploadOnly;
                outcome.configChanged     = true;
                outcome.visibilityChanged = true;
            }
            break;

        case IDM_EXIT:
            outcome.requestExit = true;
            break;

        default:
            break;
    }

    return outcome;
}

model::DisplayMode AppController::ResolveEffectiveMode(
    const model::WidgetWindowState& state) noexcept {
    return state.isAttachedToTaskbar ? model::DisplayMode::Docked : model::DisplayMode::Floating;
}

bool AppController::ShouldExitOnWidgetDestroy(bool userRequestedExit) noexcept {
    return userRequestedExit;
}

WidgetDestroyAction AppController::ClassifyWidgetDestroy(bool userRequestedExit,
                                                         bool recreatingWidget) noexcept {
    if (userRequestedExit) {
        return WidgetDestroyAction::ExitApp;
    }
    if (recreatingWidget) {
        return WidgetDestroyAction::IgnoreForRecreate;
    }
    return WidgetDestroyAction::RecoverExplorer;
}

bool AppController::RegisterWindowClasses(HINSTANCE instance) const {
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

    WNDCLASSEXW widgetClass{};
    widgetClass.cbSize        = sizeof(WNDCLASSEXW);
    widgetClass.style         = CS_HREDRAW | CS_VREDRAW;
    widgetClass.lpfnWndProc   = &AppController::StaticWndProc;
    widgetClass.hInstance     = instance;
    widgetClass.hIcon         = appIconBig;
    widgetClass.hIconSm       = appIconSmall;
    widgetClass.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    widgetClass.lpszClassName = constants::kWindowClassName;

    if (RegisterClassExW(&widgetClass) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    WNDCLASSEXW sentinelClass{};
    sentinelClass.cbSize        = sizeof(WNDCLASSEXW);
    sentinelClass.lpfnWndProc   = &AppController::StaticSentinelWndProc;
    sentinelClass.hInstance     = instance;
    sentinelClass.lpszClassName = constants::kSentinelWindowClassName;

    if (RegisterClassExW(&sentinelClass) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    return true;
}

bool AppController::CreateSentinelWindow(HINSTANCE instance) {
    // Invisible top-level WS_POPUP window receives HWND_BROADCAST messages (TaskbarCreated,
    // WM_POWERBROADCAST, WM_ENDSESSION) even while the widget itself is a WS_CHILD of Shell_TrayWnd.
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                constants::kSentinelWindowClassName,
                                constants::kAppName,
                                WS_POPUP,
                                0,
                                0,
                                0,
                                0,
                                nullptr,
                                nullptr,
                                instance,
                                this);
    if (!hwnd) {
        return false;
    }

    sentinelHwnd_ = hwnd;
    return true;
}

bool AppController::CreateWidgetWindow(HINSTANCE instance) {
    constexpr DWORD kExStyle = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
    constexpr DWORD kStyle   = WS_POPUP;

    HWND hwnd = CreateWindowExW(kExStyle,
                                constants::kWindowClassName,
                                constants::kAppName,
                                kStyle,
                                config_.floatingPosX,
                                config_.floatingPosY,
                                windowState_.widthPx,
                                windowState_.heightPx,
                                nullptr,
                                nullptr,
                                instance,
                                this);
    if (!hwnd) {
        return false;
    }

    windowState_.hwnd = hwnd;
    return true;
}

void AppController::StartTelemetryTimer() {
    if (windowState_.hwnd != nullptr && IsWindow(windowState_.hwnd)) {
        SetTimer(windowState_.hwnd,
                 constants::kTelemetryTimerId,
                 static_cast<UINT>(config_.refreshIntervalMs),
                 nullptr);
    }
}

void AppController::StopTelemetryTimer() noexcept {
    if (windowState_.hwnd != nullptr && IsWindow(windowState_.hwnd)) {
        KillTimer(windowState_.hwnd, constants::kTelemetryTimerId);
    }
}

void AppController::StartRecoveryTimer() {
    if (sentinelHwnd_ != nullptr && IsWindow(sentinelHwnd_)) {
        SetTimer(sentinelHwnd_,
                 constants::kRecoveryTimerId,
                 static_cast<UINT>(constants::kRecoveryIntervalMs),
                 nullptr);
    }
}

void AppController::StopRecoveryTimer() noexcept {
    if (sentinelHwnd_ != nullptr && IsWindow(sentinelHwnd_)) {
        KillTimer(sentinelHwnd_, constants::kRecoveryTimerId);
    }
}

void AppController::SaveConfigIfDirty() {
    if (!config::ConfigManager::Equals(config_, lastSavedConfig_)) {
        if (configManager_.Save(config_)) {
            lastSavedConfig_ = config_;
        }
    }
}

void AppController::RenderWidget() {
    if (windowState_.hwnd == nullptr || !IsWindow(windowState_.hwnd)) {
        return;
    }

    const model::DisplayMode mode = ResolveEffectiveMode(windowState_);
    if (!renderer_.RenderLayered(windowState_.hwnd,
                                 windowState_,
                                 displayContext_,
                                 latestSpeeds_,
                                 mode,
                                 config_.speedVisibility)) {
        InvalidateRect(windowState_.hwnd, nullptr, FALSE);
    }
}

bool AppController::RecreateWidgetWindowForMode() {
    if (userRequestedExit_ || instance_ == nullptr) {
        return false;
    }

    StopTelemetryTimer();

    // Destroy the previous HWND cleanly so Win32/DWM allocates a fresh layered redirection
    // surface for the target top-level (Floating) or child (Docked) hierarchy rather than
    // mutating an already-composited WS_EX_LAYERED surface across a cross-process SetParent.
    if (windowState_.hwnd != nullptr && IsWindow(windowState_.hwnd)) {
        recreatingWidget_ = true;
        DestroyWindow(windowState_.hwnd);
        recreatingWidget_ = false;
    }

    windowState_.hwnd                = nullptr;
    windowState_.parentHwnd          = nullptr;
    windowState_.isAttachedToTaskbar = false;

    if (!CreateWidgetWindow(instance_)) {
        StartRecoveryTimer();
        return false;
    }

    taskbarDocker_.RefreshTaskbarGeometry(displayContext_);
    taskbarDocker_.ApplyDisplayMode(windowState_, displayContext_, config_);
    renderer_.UpdateAppearance(
        windowState_.hwnd, displayContext_.systemTheme, ResolveEffectiveMode(windowState_));
    RenderWidget();

    ShowWindow(windowState_.hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(windowState_.hwnd);
    StartTelemetryTimer();
    return true;
}

void AppController::ReanchorFlyout() {
    if (config_.dashboardMode == model::DashboardMode::AppWindow) {
        if (flyoutMenu_.IsVisible()) {
            flyoutMenu_.UpdateState(BuildFlyoutViewModel());
        }
        return;
    }
    if (windowState_.hwnd != nullptr && IsWindow(windowState_.hwnd)) {
        OpenDashboard();
        return;
    }
    if (flyoutMenu_.IsVisible()) {
        if (config_.dashboardMode == model::DashboardMode::AppWindow &&
            config_.lastActiveTab == model::DashboardTab::Network) {
            networkMonitor_.Poll();
        }
        flyoutMenu_.UpdateState(BuildFlyoutViewModel());
    }
}

bool AppController::RecreateWidgetAfterExplorerRestart() {
    if (userRequestedExit_ || instance_ == nullptr) {
        return false;
    }

    // Wait until Shell_TrayWnd exists again when Docked mode is requested.
    if (config_.displayMode == model::DisplayMode::Docked &&
        FindWindowW(L"Shell_TrayWnd", nullptr) == nullptr) {
        return false;
    }

    if (windowState_.hwnd == nullptr || !IsWindow(windowState_.hwnd)) {
        windowState_.hwnd                = nullptr;
        windowState_.parentHwnd          = nullptr;
        windowState_.isAttachedToTaskbar = false;

        if (!CreateWidgetWindow(instance_)) {
            return false;
        }
    }

    StopRecoveryTimer();
    displayContext_.systemTheme = ui::WidgetRenderer::DetectSystemTheme();
    taskbarDocker_.HandleTaskbarCreated(windowState_, displayContext_, config_);
    renderer_.Initialize(windowState_.hwnd, displayContext_, ResolveEffectiveMode(windowState_));
    RenderWidget();

    ShowWindow(windowState_.hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(windowState_.hwnd);
    StartTelemetryTimer();
    return true;
}

ui::FlyoutViewModel AppController::BuildFlyoutViewModel() const noexcept {
    ui::FlyoutViewModel vm{};
    vm.stats           = &sessionStats_;
    vm.activity        = &networkMonitor_.LatestSnapshot();
    vm.todos           = &todoStore_.Items();
    vm.activeTab       = config_.lastActiveTab;
    vm.dashboardMode   = config_.dashboardMode;
    vm.displayMode     = ResolveEffectiveMode(windowState_);
    vm.speedUnit       = config_.speedUnit;
    vm.speedVisibility = config_.speedVisibility;
    vm.theme           = displayContext_.systemTheme;
    vm.dpiScale        = displayContext_.dpiScale;
    return vm;
}

ui::AppWindowBounds AppController::BuildAppWindowBounds() const noexcept {
    ui::AppWindowBounds bounds{};
    bounds.x      = config_.appWindowX;
    bounds.y      = config_.appWindowY;
    bounds.width  = config_.appWindowWidth;
    bounds.height = config_.appWindowHeight;
    return bounds;
}

void AppController::OpenDashboard() {
    if (config_.dashboardMode == model::DashboardMode::AppWindow &&
        config_.lastActiveTab == model::DashboardTab::Network) {
        networkMonitor_.Poll();
    }
    RECT widgetRect{0, 0, 0, 0};
    if (windowState_.hwnd != nullptr && IsWindow(windowState_.hwnd)) {
        GetWindowRect(windowState_.hwnd, &widgetRect);
    }
    flyoutMenu_.ShowForMode(widgetRect, BuildFlyoutViewModel(), BuildAppWindowBounds());
}

void AppController::ToggleFlyout() {
    if (windowState_.hwnd == nullptr || !IsWindow(windowState_.hwnd)) {
        return;
    }

    if (config_.dashboardMode == model::DashboardMode::AppWindow) {
        if (!flyoutMenu_.IsVisible() || IsIconic(flyoutMenu_.GetHwnd()) != FALSE) {
            OpenDashboard();
        } else if (GetForegroundWindow() == flyoutMenu_.GetHwnd()) {
            flyoutMenu_.Hide();
        } else {
            SetForegroundWindow(flyoutMenu_.GetHwnd());
        }
        return;
    }

    if (flyoutMenu_.IsVisible()) {
        flyoutMenu_.Hide();
        return;
    }

    // Avoid immediately reopening if the click itself just dismissed the flyout via WA_INACTIVE.
    if (flyoutMenu_.WasJustDismissed()) {
        return;
    }

    OpenDashboard();
}

void AppController::OnFlyoutAction(ui::FlyoutAction action, uint64_t itemId) {
    switch (action) {
        case ui::FlyoutAction::SelectTabNetwork:
            if (config_.lastActiveTab != model::DashboardTab::Network) {
                config_.lastActiveTab = model::DashboardTab::Network;
                SaveConfigIfDirty();
                if (config_.dashboardMode == model::DashboardMode::AppWindow) {
                    networkMonitor_.Poll();
                }
                flyoutMenu_.UpdateState(BuildFlyoutViewModel());
            }
            break;
        case ui::FlyoutAction::SelectTabTodo:
            if (config_.lastActiveTab != model::DashboardTab::Todo) {
                config_.lastActiveTab = model::DashboardTab::Todo;
                SaveConfigIfDirty();
                flyoutMenu_.UpdateState(BuildFlyoutViewModel());
            }
            break;
        case ui::FlyoutAction::SelectTabSettings:
            if (config_.lastActiveTab != model::DashboardTab::Settings) {
                config_.lastActiveTab = model::DashboardTab::Settings;
                SaveConfigIfDirty();
                flyoutMenu_.UpdateState(BuildFlyoutViewModel());
            }
            break;
        case ui::FlyoutAction::ToggleDashboardMode: {
            const UINT nextCmd = (config_.dashboardMode == model::DashboardMode::AppWindow)
                                     ? IDM_DASHBOARD_FLYOUT
                                     : IDM_DASHBOARD_APPWINDOW;
            OnCommand(nextCmd);
            break;
        }
        case ui::FlyoutAction::ModeDocked:
            OnCommand(IDM_MODE_DOCKED);
            ReanchorFlyout();
            break;
        case ui::FlyoutAction::ModeFloating:
            OnCommand(IDM_MODE_FLOATING);
            ReanchorFlyout();
            break;
        case ui::FlyoutAction::UnitBytes:
            OnCommand(IDM_UNIT_BYTES);
            flyoutMenu_.UpdateState(BuildFlyoutViewModel());
            break;
        case ui::FlyoutAction::UnitBits:
            OnCommand(IDM_UNIT_BITS);
            flyoutMenu_.UpdateState(BuildFlyoutViewModel());
            break;
        case ui::FlyoutAction::VisBoth:
            OnCommand(IDM_VIS_BOTH);
            flyoutMenu_.UpdateState(BuildFlyoutViewModel());
            break;
        case ui::FlyoutAction::VisDownloadOnly:
            OnCommand(IDM_VIS_DOWNLOAD);
            flyoutMenu_.UpdateState(BuildFlyoutViewModel());
            break;
        case ui::FlyoutAction::VisUploadOnly:
            OnCommand(IDM_VIS_UPLOAD);
            flyoutMenu_.UpdateState(BuildFlyoutViewModel());
            break;
        case ui::FlyoutAction::ResetStats:
            sessionStats_.Reset();
            flyoutMenu_.UpdateState(BuildFlyoutViewModel());
            break;
        case ui::FlyoutAction::ClearHostCache:
            networkMonitor_.ClearLookupCache();
            flyoutMenu_.UpdateState(BuildFlyoutViewModel());
            break;
        case ui::FlyoutAction::TodoToggleItem:
            if (todoStore_.ToggleTask(itemId)) {
                flyoutMenu_.UpdateState(BuildFlyoutViewModel());
            }
            break;
        case ui::FlyoutAction::TodoDeleteItem:
            if (todoStore_.DeleteTask(itemId)) {
                flyoutMenu_.UpdateState(BuildFlyoutViewModel());
            }
            break;
        case ui::FlyoutAction::TodoClearCompleted:
            if (todoStore_.ClearCompleted() > 0) {
                flyoutMenu_.UpdateState(BuildFlyoutViewModel());
            }
            break;
        case ui::FlyoutAction::Exit:
            flyoutMenu_.Hide();
            RequestGracefulExit();
            break;
        case ui::FlyoutAction::TodoStartAdd:
        case ui::FlyoutAction::TodoAcceptInput:
        case ui::FlyoutAction::None:
        default:
            break;
    }
}

void AppController::OnTodoAdded(const std::wstring& taskText) {
    if (todoStore_.AddTask(taskText) != 0) {
        flyoutMenu_.UpdateState(BuildFlyoutViewModel());
    }
}

void AppController::OnAppWindowBoundsChanged(int x, int y, int width, int height) {
    config_.appWindowX      = x;
    config_.appWindowY      = y;
    config_.appWindowWidth  = width;
    config_.appWindowHeight = height;
    SaveConfigIfDirty();
}

void AppController::OnTimerTick() {
    const auto&  snapshot   = telemetryEngine_.Update();
    const double elapsedSec = (lastTickTimestampMs_ > 0 && snapshot.tickTimestampMs > lastTickTimestampMs_)
                                  ? static_cast<double>(snapshot.tickTimestampMs - lastTickTimestampMs_) / 1000.0
                                  : 0.0;
    lastTickTimestampMs_    = snapshot.tickTimestampMs;

    sessionStats_.Record(snapshot, elapsedSec);
    latestSpeeds_ = telemetry::TelemetryEngine::FormatSnapshot(snapshot, config_.speedUnit);

    if (config_.displayMode == model::DisplayMode::Docked) {
        const bool wasAttached = windowState_.isAttachedToTaskbar;
        taskbarDocker_.SyncPosition(windowState_, displayContext_);
        if (wasAttached != windowState_.isAttachedToTaskbar) {
            renderer_.UpdateAppearance(
                windowState_.hwnd, displayContext_.systemTheme, ResolveEffectiveMode(windowState_));
        }
    }

    RenderWidget();

    if (flyoutMenu_.IsVisible()) {
        if (config_.dashboardMode == model::DashboardMode::AppWindow &&
            config_.lastActiveTab == model::DashboardTab::Network) {
            networkMonitor_.Poll();
        }
        flyoutMenu_.UpdateState(BuildFlyoutViewModel());
    }
}

void AppController::OnPaint() {
    PAINTSTRUCT ps{};
    HDC         dc = BeginPaint(windowState_.hwnd, &ps);
    if (dc) {
        renderer_.Paint(windowState_.hwnd,
                        dc,
                        windowState_,
                        displayContext_,
                        latestSpeeds_,
                        ResolveEffectiveMode(windowState_),
                        config_.speedVisibility);
    }
    EndPaint(windowState_.hwnd, &ps);
}

void AppController::OnContextMenu(int screenX, int screenY) {
    if (!windowState_.hwnd) {
        return;
    }

    if (config_.dashboardMode == model::DashboardMode::Flyout) {
        flyoutMenu_.Hide();
    }

    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }

    const UINT dashFlyoutFlags =
        MF_STRING | ((config_.dashboardMode == model::DashboardMode::Flyout) ? MF_CHECKED : 0);
    const UINT dashAppFlags =
        MF_STRING | ((config_.dashboardMode == model::DashboardMode::AppWindow) ? MF_CHECKED : 0);
    const UINT dockedFlags = MF_STRING |
                             ((config_.displayMode == model::DisplayMode::Docked) ? MF_CHECKED : 0);
    const UINT floatFlags = MF_STRING |
                            ((config_.displayMode == model::DisplayMode::Floating) ? MF_CHECKED : 0);
    const UINT bytesFlags = MF_STRING |
                            ((config_.speedUnit == model::SpeedUnit::BytesPerSec) ? MF_CHECKED : 0);
    const UINT bitsFlags = MF_STRING |
                           ((config_.speedUnit == model::SpeedUnit::BitsPerSec) ? MF_CHECKED : 0);
    const UINT visBothFlags =
        MF_STRING | ((config_.speedVisibility == model::SpeedVisibility::Both) ? MF_CHECKED : 0);
    const UINT visDownFlags =
        MF_STRING |
        ((config_.speedVisibility == model::SpeedVisibility::DownloadOnly) ? MF_CHECKED : 0);
    const UINT visUpFlags =
        MF_STRING |
        ((config_.speedVisibility == model::SpeedVisibility::UploadOnly) ? MF_CHECKED : 0);

    AppendMenuW(menu, MF_STRING, IDM_OPEN_FLYOUT, L"Open Dashboard");
    SetMenuDefaultItem(menu, IDM_OPEN_FLYOUT, FALSE);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, dashFlyoutFlags, IDM_DASHBOARD_FLYOUT, L"Dashboard: Widget Flyout");
    AppendMenuW(menu, dashAppFlags, IDM_DASHBOARD_APPWINDOW, L"Dashboard: App Window");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, dockedFlags, IDM_MODE_DOCKED, L"Docked in Taskbar");
    AppendMenuW(menu, floatFlags, IDM_MODE_FLOATING, L"Floating Window");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, bytesFlags, IDM_UNIT_BYTES, L"Bytes/sec (KB/s, MB/s)");
    AppendMenuW(menu, bitsFlags, IDM_UNIT_BITS, L"Bits/sec (Kbps, Mbps)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, visBothFlags, IDM_VIS_BOTH, L"Widget: Both Speeds");
    AppendMenuW(menu, visDownFlags, IDM_VIS_DOWNLOAD, L"Widget: Download Only");
    AppendMenuW(menu, visUpFlags, IDM_VIS_UPLOAD, L"Widget: Upload Only");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, L"Exit");

    // Standard Win32 idiom so clicking outside the popup dismisses it reliably.
    SetForegroundWindow(windowState_.hwnd);
    TrackPopupMenu(menu,
                   TPM_RIGHTBUTTON | TPM_LEFTALIGN | TPM_BOTTOMALIGN,
                   screenX,
                   screenY,
                   0,
                   windowState_.hwnd,
                   nullptr);
    PostMessageW(windowState_.hwnd, WM_NULL, 0, 0);

    DestroyMenu(menu);
}

void AppController::OnCommand(UINT commandId) {
    if (commandId == IDM_OPEN_FLYOUT) {
        OpenDashboard();
        return;
    }

    if (commandId == IDM_MODE_DOCKED && !windowState_.isAttachedToTaskbar) {
        taskbarDocker_.CaptureFloatingPosition(windowState_, config_);
    }

    const CommandOutcome outcome = ReduceCommand(commandId, config_);

    if (outcome.requestExit) {
        RequestGracefulExit();
        return;
    }

    bool rendered = false;
    if (outcome.modeChanged) {
        if (RecreateWidgetWindowForMode()) {
            rendered = true;
        } else {
            taskbarDocker_.ApplyDisplayMode(windowState_, displayContext_, config_);
            renderer_.UpdateAppearance(
                windowState_.hwnd, displayContext_.systemTheme, ResolveEffectiveMode(windowState_));
        }
    }

    if (outcome.unitChanged) {
        latestSpeeds_ = telemetry::TelemetryEngine::FormatSnapshot(
            telemetryEngine_.GetLatestSnapshot(), config_.speedUnit);
    }

    if (outcome.configChanged) {
        SaveConfigIfDirty();
        if (!rendered && (outcome.modeChanged || outcome.unitChanged || outcome.visibilityChanged)) {
            RenderWidget();
        }
    }

    if (outcome.dashboardModeChanged) {
        OpenDashboard();
    }
}

void AppController::OnDpiChanged(int newDpi, const RECT* suggestedRect) {
    displayContext_.dpiScale = newDpi;
    renderer_.UpdateDpi(newDpi);
    (void)suggestedRect;

    if (config_.displayMode == model::DisplayMode::Docked) {
        taskbarDocker_.SyncPosition(windowState_, displayContext_);
    } else if (windowState_.hwnd) {
        const auto scaled     = taskbar::TaskbarDocker::ComputeScaledSize(newDpi);
        windowState_.widthPx  = scaled.width;
        windowState_.heightPx = scaled.height;
        SetWindowPos(windowState_.hwnd,
                     nullptr,
                     0,
                     0,
                     scaled.width,
                     scaled.height,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    RenderWidget();
    if (flyoutMenu_.IsVisible()) {
        if (config_.dashboardMode == model::DashboardMode::AppWindow &&
            config_.lastActiveTab == model::DashboardTab::Network) {
            networkMonitor_.Poll();
        }
        flyoutMenu_.UpdateState(BuildFlyoutViewModel());
    }
}

void AppController::OnDisplayOrThemeChanged() {
    displayContext_.systemTheme = ui::WidgetRenderer::DetectSystemTheme();
    if (windowState_.hwnd != nullptr && IsWindow(windowState_.hwnd)) {
        renderer_.UpdateAppearance(
            windowState_.hwnd, displayContext_.systemTheme, ResolveEffectiveMode(windowState_));
        if (config_.displayMode == model::DisplayMode::Docked) {
            taskbarDocker_.SyncPosition(windowState_, displayContext_);
        }
        RenderWidget();
    }
    if (flyoutMenu_.IsVisible()) {
        if (config_.dashboardMode == model::DashboardMode::AppWindow &&
            config_.lastActiveTab == model::DashboardTab::Network) {
            networkMonitor_.Poll();
        }
        flyoutMenu_.UpdateState(BuildFlyoutViewModel());
    }
}

void AppController::OnTaskbarCreated() {
    RecreateWidgetAfterExplorerRestart();
}

void AppController::OnPowerBroadcast(WPARAM powerEvent) {
    switch (powerEvent) {
        case PBT_APMSUSPEND:
        case PBT_APMRESUMEAUTOMATIC:
        case PBT_APMRESUMESUSPEND:
            // Reset telemetry ring so first post-wake tick re-baselines with zero spike.
            telemetryEngine_.Reset();
            lastTickTimestampMs_ = 0;
            break;
        default:
            break;
    }
}

void AppController::OnWidgetDestroy() {
    StopTelemetryTimer();

    const WidgetDestroyAction action = ClassifyWidgetDestroy(userRequestedExit_, recreatingWidget_);
    if (action == WidgetDestroyAction::IgnoreForRecreate) {
        windowState_.hwnd                = nullptr;
        windowState_.parentHwnd          = nullptr;
        windowState_.isAttachedToTaskbar = false;
        return;
    }

    flyoutMenu_.Hide();

    if (action == WidgetDestroyAction::ExitApp) {
        StopRecoveryTimer();
        if (!windowState_.isAttachedToTaskbar) {
            taskbarDocker_.CaptureFloatingPosition(windowState_, config_);
        }
        SaveConfigIfDirty();
        flyoutMenu_.Shutdown();
        windowState_.hwnd                = nullptr;
        windowState_.parentHwnd          = nullptr;
        windowState_.isAttachedToTaskbar = false;

        if (sentinelHwnd_ != nullptr && IsWindow(sentinelHwnd_)) {
            DestroyWindow(sentinelHwnd_);
            sentinelHwnd_ = nullptr;
        }
        PostQuitMessage(0);
        return;
    }

    // Unexpected child-window destruction (e.g. explorer.exe crash/restart):
    // stay alive via sentinelHwnd_ and recover automatically when Shell_TrayWnd returns.
    renderer_.Shutdown();
    windowState_.hwnd                = nullptr;
    windowState_.parentHwnd          = nullptr;
    windowState_.isAttachedToTaskbar = false;
    StartRecoveryTimer();
}

void AppController::RequestGracefulExit() {
    userRequestedExit_ = true;
    flyoutMenu_.Hide();
    if (windowState_.hwnd != nullptr && IsWindow(windowState_.hwnd)) {
        DestroyWindow(windowState_.hwnd);
        return;
    }

    StopRecoveryTimer();
    SaveConfigIfDirty();
    flyoutMenu_.Shutdown();
    if (sentinelHwnd_ != nullptr && IsWindow(sentinelHwnd_)) {
        DestroyWindow(sentinelHwnd_);
        sentinelHwnd_ = nullptr;
    }
    PostQuitMessage(0);
}

LRESULT CALLBACK AppController::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AppController* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* createStruct = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self               = static_cast<AppController*>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) {
            self->windowState_.hwnd = hwnd;
        }
    } else {
        self = reinterpret_cast<AppController*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT AppController::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (taskbarCreatedMsg_ != 0 && msg == taskbarCreatedMsg_) {
        OnTaskbarCreated();
        return 0;
    }

    switch (msg) {
        case WM_TIMER:
            if (wParam == constants::kTelemetryTimerId) {
                OnTimerTick();
                return 0;
            }
            break;
        case WM_PAINT:
            OnPaint();
            return 0;
        case WM_ERASEBKGND:
            return 1; // Double-buffered off-screen painting handles background
        case WM_LBUTTONDOWN:
            if (!windowState_.isAttachedToTaskbar) {
                // Distinguish drag vs. quick click in Floating mode via Win32 DragDetect
                POINT pt{};
                GetCursorPos(&pt);
                if (DragDetect(hwnd, pt)) {
                    if (config_.dashboardMode == model::DashboardMode::Flyout) {
                        flyoutMenu_.Hide();
                    }
                    ReleaseCapture();
                    SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                } else {
                    ToggleFlyout();
                }
                return 0;
            }
            return 0;
        case WM_LBUTTONUP:
            if (windowState_.isAttachedToTaskbar) {
                ToggleFlyout();
                return 0;
            }
            break;
        case WM_EXITSIZEMOVE:
            if (!windowState_.isAttachedToTaskbar &&
                taskbarDocker_.CaptureFloatingPosition(windowState_, config_)) {
                SaveConfigIfDirty();
            }
            return 0;
        case WM_RBUTTONUP: {
            POINT pt{};
            GetCursorPos(&pt);
            OnContextMenu(pt.x, pt.y);
            return 0;
        }
        case WM_CONTEXTMENU: {
            // Keyboard invocation (Shift+F10 / Apps key) sends lParam == -1
            if (lParam == -1) {
                RECT rc{};
                GetWindowRect(hwnd, &rc);
                OnContextMenu(rc.left, rc.top);
                return 0;
            }
            break;
        }
        case WM_COMMAND:
            OnCommand(LOWORD(wParam));
            return 0;
        case WM_DPICHANGED:
            OnDpiChanged(HIWORD(wParam), reinterpret_cast<const RECT*>(lParam));
            return 0;
        case WM_DISPLAYCHANGE:
        case WM_SETTINGCHANGE:
            OnDisplayOrThemeChanged();
            return 0;
        case WM_CLOSE:
            RequestGracefulExit();
            return 0;
        case WM_DESTROY:
            OnWidgetDestroy();
            return 0;
        default:
            break;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK AppController::StaticSentinelWndProc(HWND   hwnd,
                                                      UINT   msg,
                                                      WPARAM wParam,
                                                      LPARAM lParam) {
    AppController* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* createStruct = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self               = static_cast<AppController*>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) {
            self->sentinelHwnd_ = hwnd;
        }
    } else {
        self = reinterpret_cast<AppController*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleSentinelMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT AppController::HandleSentinelMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (taskbarCreatedMsg_ != 0 && msg == taskbarCreatedMsg_) {
        OnTaskbarCreated();
        return 0;
    }

    switch (msg) {
        case WM_TIMER:
            if (wParam == constants::kRecoveryTimerId) {
                RecreateWidgetAfterExplorerRestart();
                return 0;
            }
            break;
        case WM_POWERBROADCAST:
            OnPowerBroadcast(wParam);
            return TRUE;
        case WM_DISPLAYCHANGE:
        case WM_SETTINGCHANGE:
            OnDisplayOrThemeChanged();
            return 0;
        case WM_QUERYENDSESSION:
            return TRUE;
        case WM_ENDSESSION:
            if (wParam != 0) {
                userRequestedExit_ = true;
                if (!windowState_.isAttachedToTaskbar) {
                    taskbarDocker_.CaptureFloatingPosition(windowState_, config_);
                }
                SaveConfigIfDirty();
            }
            return 0;
        default:
            break;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace netspeed::app
