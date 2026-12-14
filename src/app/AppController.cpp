#include "netspeed/app/AppController.h"

#include "netspeed/core/Constants.h"
#include "resource.h"

namespace netspeed::app {

AppController::~AppController() {
    StopTelemetryTimer();
    renderer_.Shutdown();
    ReleaseSingleInstanceMutex();
}

int AppController::Run(HINSTANCE instance, int showCmd) {
    instance_ = instance;

    if (!AcquireSingleInstanceMutex()) {
        return 0;
    }

    // Embedded manifest declares PerMonitorV2; also reinforce via Win32 API when available.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    config_                      = configManager_.Load();
    displayContext_.systemTheme  = ui::WidgetRenderer::DetectSystemTheme();
    taskbarCreatedMsg_           = taskbar::TaskbarDocker::RegisterTaskbarCreatedMessage();

    if (!RegisterWindowClass(instance_)) {
        return 1;
    }
    if (!CreateWidgetWindow(instance_)) {
        return 1;
    }

    taskbarDocker_.RefreshTaskbarGeometry(displayContext_);
    taskbarDocker_.ApplyDisplayMode(windowState_, displayContext_, config_);
    renderer_.Initialize(windowState_.hwnd, displayContext_, config_.displayMode);

    ShowWindow(windowState_.hwnd, showCmd);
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
    singleInstanceMutex_ = CreateMutexW(nullptr, TRUE, constants::kMutexName);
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
    if (singleInstanceMutex_) {
        CloseHandle(singleInstanceMutex_);
        singleInstanceMutex_ = nullptr;
    }
}

bool AppController::RegisterWindowClass(HINSTANCE instance) const {
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(WNDCLASSEXW);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = &AppController::StaticWndProc;
    wc.hInstance     = instance;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = constants::kWindowClassName;

    return RegisterClassExW(&wc) != 0;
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
    if (windowState_.hwnd) {
        SetTimer(windowState_.hwnd,
                 constants::kTelemetryTimerId,
                 static_cast<UINT>(config_.refreshIntervalMs),
                 nullptr);
    }
}

void AppController::StopTelemetryTimer() noexcept {
    if (windowState_.hwnd) {
        KillTimer(windowState_.hwnd, constants::kTelemetryTimerId);
    }
}

void AppController::OnTimerTick() {
    const auto& snapshot = telemetryEngine_.Update();
    latestSpeeds_        = telemetry::TelemetryEngine::FormatSnapshot(snapshot, config_.speedUnit);

    if (config_.displayMode == model::DisplayMode::Docked) {
        taskbarDocker_.SyncPosition(windowState_, displayContext_);
    }

    if (windowState_.hwnd) {
        InvalidateRect(windowState_.hwnd, nullptr, FALSE);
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
                        config_.displayMode);
    }
    EndPaint(windowState_.hwnd, &ps);
}

void AppController::OnContextMenu(int screenX, int screenY) {
    // TODO: Build HMENU (Docked/Floating toggle, Units toggle, Start with Windows, Exit)
    // and display via TrackPopupMenu.
    (void)screenX;
    (void)screenY;
}

void AppController::OnCommand(UINT commandId) {
    switch (commandId) {
        case IDM_EXIT:
            if (windowState_.hwnd) {
                DestroyWindow(windowState_.hwnd);
            }
            break;
        default:
            // TODO: Handle IDM_MODE_DOCKED, IDM_MODE_FLOATING, IDM_UNIT_BYTES, IDM_UNIT_BITS,
            // and IDM_START_WITH_WINDOWS, then persist via configManager_.Save(config_).
            break;
    }
}

void AppController::OnDpiChanged(int newDpi, const RECT* suggestedRect) {
    displayContext_.dpiScale = newDpi;
    renderer_.UpdateDpi(newDpi);
    (void)suggestedRect;

    if (config_.displayMode == model::DisplayMode::Docked) {
        taskbarDocker_.SyncPosition(windowState_, displayContext_);
    }
}

void AppController::OnDisplayOrThemeChanged() {
    displayContext_.systemTheme = ui::WidgetRenderer::DetectSystemTheme();
    renderer_.UpdateAppearance(windowState_.hwnd, displayContext_.systemTheme, config_.displayMode);
    if (config_.displayMode == model::DisplayMode::Docked) {
        taskbarDocker_.SyncPosition(windowState_, displayContext_);
    }
}

void AppController::OnTaskbarCreated() {
    taskbarDocker_.HandleTaskbarCreated(windowState_, displayContext_, config_);
}

void AppController::OnDestroy() {
    StopTelemetryTimer();
    configManager_.Save(config_);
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
        case WM_RBUTTONUP: {
            POINT pt{};
            GetCursorPos(&pt);
            OnContextMenu(pt.x, pt.y);
            return 0;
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
        case WM_DESTROY:
            OnDestroy();
            return 0;
        default:
            break;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace netspeed::app
