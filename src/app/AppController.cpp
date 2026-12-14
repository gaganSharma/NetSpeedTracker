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

    config_                     = configManager_.Load();
    displayContext_.systemTheme = ui::WidgetRenderer::DetectSystemTheme();
    taskbarCreatedMsg_          = taskbar::TaskbarDocker::RegisterTaskbarCreatedMessage();

    // Baseline telemetry & initial display strings so frame 1 renders cleanly.
    const auto& initialSnapshot = telemetryEngine_.Update();
    latestSpeeds_ =
        telemetry::TelemetryEngine::FormatSnapshot(initialSnapshot, config_.speedUnit);

    if (!RegisterWindowClass(instance_)) {
        return 1;
    }
    if (!CreateWidgetWindow(instance_)) {
        return 1;
    }

    taskbarDocker_.RefreshTaskbarGeometry(displayContext_);
    taskbarDocker_.ApplyDisplayMode(windowState_, displayContext_, config_);

    const model::DisplayMode activeMode =
        windowState_.isAttachedToTaskbar ? model::DisplayMode::Docked
                                         : model::DisplayMode::Floating;
    renderer_.Initialize(windowState_.hwnd, displayContext_, activeMode);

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
        const bool wasAttached = windowState_.isAttachedToTaskbar;
        taskbarDocker_.SyncPosition(windowState_, displayContext_);
        if (wasAttached != windowState_.isAttachedToTaskbar) {
            const model::DisplayMode activeMode =
                windowState_.isAttachedToTaskbar ? model::DisplayMode::Docked
                                                 : model::DisplayMode::Floating;
            renderer_.UpdateAppearance(windowState_.hwnd, displayContext_.systemTheme, activeMode);
        }
    }

    if (windowState_.hwnd) {
        InvalidateRect(windowState_.hwnd, nullptr, FALSE);
    }
}

void AppController::OnPaint() {
    PAINTSTRUCT ps{};
    HDC         dc = BeginPaint(windowState_.hwnd, &ps);
    if (dc) {
        const model::DisplayMode activeMode =
            windowState_.isAttachedToTaskbar ? model::DisplayMode::Docked
                                             : model::DisplayMode::Floating;
        renderer_.Paint(windowState_.hwnd,
                        dc,
                        windowState_,
                        displayContext_,
                        latestSpeeds_,
                        activeMode);
    }
    EndPaint(windowState_.hwnd, &ps);
}

void AppController::OnContextMenu(int screenX, int screenY) {
    if (!windowState_.hwnd) {
        return;
    }

    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }

    const UINT dockedFlags = MF_STRING |
                             ((config_.displayMode == model::DisplayMode::Docked) ? MF_CHECKED : 0);
    const UINT floatFlags = MF_STRING |
                            ((config_.displayMode == model::DisplayMode::Floating) ? MF_CHECKED : 0);
    const UINT bytesFlags = MF_STRING |
                            ((config_.speedUnit == model::SpeedUnit::BytesPerSec) ? MF_CHECKED : 0);
    const UINT bitsFlags = MF_STRING |
                           ((config_.speedUnit == model::SpeedUnit::BitsPerSec) ? MF_CHECKED : 0);
    const UINT startupFlags = MF_STRING | (config_.startWithWindows ? MF_CHECKED : 0);

    AppendMenuW(menu, dockedFlags, IDM_MODE_DOCKED, L"Docked in Taskbar");
    AppendMenuW(menu, floatFlags, IDM_MODE_FLOATING, L"Floating Window");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, bytesFlags, IDM_UNIT_BYTES, L"Bytes/sec (KB/s, MB/s)");
    AppendMenuW(menu, bitsFlags, IDM_UNIT_BITS, L"Bits/sec (Kbps, Mbps)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, startupFlags, IDM_START_WITH_WINDOWS, L"Start with Windows");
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
    bool configChanged = false;

    switch (commandId) {
        case IDM_MODE_DOCKED:
            if (config_.displayMode != model::DisplayMode::Docked) {
                if (!windowState_.isAttachedToTaskbar) {
                    taskbarDocker_.CaptureFloatingPosition(windowState_, config_);
                }
                config_.displayMode = model::DisplayMode::Docked;
                taskbarDocker_.ApplyDisplayMode(windowState_, displayContext_, config_);
                const model::DisplayMode activeMode =
                    windowState_.isAttachedToTaskbar ? model::DisplayMode::Docked
                                                     : model::DisplayMode::Floating;
                renderer_.UpdateAppearance(
                    windowState_.hwnd, displayContext_.systemTheme, activeMode);
                configChanged = true;
            }
            break;

        case IDM_MODE_FLOATING:
            if (config_.displayMode != model::DisplayMode::Floating) {
                config_.displayMode = model::DisplayMode::Floating;
                taskbarDocker_.ApplyDisplayMode(windowState_, displayContext_, config_);
                renderer_.UpdateAppearance(
                    windowState_.hwnd, displayContext_.systemTheme, model::DisplayMode::Floating);
                configChanged = true;
            }
            break;

        case IDM_UNIT_BYTES:
            if (config_.speedUnit != model::SpeedUnit::BytesPerSec) {
                config_.speedUnit = model::SpeedUnit::BytesPerSec;
                latestSpeeds_     = telemetry::TelemetryEngine::FormatSnapshot(
                    telemetryEngine_.GetLatestSnapshot(), config_.speedUnit);
                configChanged = true;
            }
            break;

        case IDM_UNIT_BITS:
            if (config_.speedUnit != model::SpeedUnit::BitsPerSec) {
                config_.speedUnit = model::SpeedUnit::BitsPerSec;
                latestSpeeds_     = telemetry::TelemetryEngine::FormatSnapshot(
                    telemetryEngine_.GetLatestSnapshot(), config_.speedUnit);
                configChanged = true;
            }
            break;

        case IDM_START_WITH_WINDOWS:
            config_.startWithWindows = !config_.startWithWindows;
            configChanged            = true;
            break;

        case IDM_EXIT:
            if (windowState_.hwnd) {
                DestroyWindow(windowState_.hwnd);
            }
            return;

        default:
            break;
    }

    if (configChanged) {
        configManager_.Save(config_);
        if (windowState_.hwnd) {
            InvalidateRect(windowState_.hwnd, nullptr, FALSE);
        }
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

    if (windowState_.hwnd) {
        InvalidateRect(windowState_.hwnd, nullptr, FALSE);
    }
}

void AppController::OnDisplayOrThemeChanged() {
    displayContext_.systemTheme = ui::WidgetRenderer::DetectSystemTheme();
    const model::DisplayMode activeMode =
        windowState_.isAttachedToTaskbar ? model::DisplayMode::Docked
                                         : model::DisplayMode::Floating;
    renderer_.UpdateAppearance(windowState_.hwnd, displayContext_.systemTheme, activeMode);
    if (config_.displayMode == model::DisplayMode::Docked) {
        taskbarDocker_.SyncPosition(windowState_, displayContext_);
    }
    if (windowState_.hwnd) {
        InvalidateRect(windowState_.hwnd, nullptr, FALSE);
    }
}

void AppController::OnTaskbarCreated() {
    taskbarDocker_.HandleTaskbarCreated(windowState_, displayContext_, config_);
    const model::DisplayMode activeMode =
        windowState_.isAttachedToTaskbar ? model::DisplayMode::Docked
                                         : model::DisplayMode::Floating;
    renderer_.UpdateAppearance(windowState_.hwnd, displayContext_.systemTheme, activeMode);
    if (windowState_.hwnd) {
        InvalidateRect(windowState_.hwnd, nullptr, FALSE);
    }
}

void AppController::OnDestroy() {
    StopTelemetryTimer();
    if (!windowState_.isAttachedToTaskbar) {
        taskbarDocker_.CaptureFloatingPosition(windowState_, config_);
    }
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
        case WM_LBUTTONDOWN:
            // Enable click-and-drag repositioning when in Floating mode
            if (!windowState_.isAttachedToTaskbar) {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                return 0;
            }
            break;
        case WM_EXITSIZEMOVE:
            if (!windowState_.isAttachedToTaskbar &&
                taskbarDocker_.CaptureFloatingPosition(windowState_, config_)) {
                configManager_.Save(config_);
            }
            return 0;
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
