#pragma once

#include "netspeed/config/ConfigManager.h"
#include "netspeed/model/Types.h"
#include "netspeed/taskbar/TaskbarDocker.h"
#include "netspeed/telemetry/TelemetryEngine.h"
#include "netspeed/ui/WidgetRenderer.h"

namespace netspeed::app {

// Top-level application coordinator: enforces single-instance mutex, configures DPI awareness,
// owns the Win32 window & message loop, drives the 1 Hz WM_TIMER tick, and handles menus.
class AppController {
public:
    AppController() = default;
    ~AppController();

    AppController(const AppController&) = delete;
    AppController& operator=(const AppController&) = delete;

    // Entry point invoked from wWinMain. Returns process exit code.
    int Run(HINSTANCE instance, int showCmd);

private:
    bool AcquireSingleInstanceMutex();
    void ReleaseSingleInstanceMutex() noexcept;

    bool RegisterWindowClass(HINSTANCE instance) const;
    bool CreateWidgetWindow(HINSTANCE instance);
    void StartTelemetryTimer();
    void StopTelemetryTimer() noexcept;

    void OnTimerTick();
    void OnPaint();
    void OnContextMenu(int screenX, int screenY);
    void OnCommand(UINT commandId);
    void OnDpiChanged(int newDpi, const RECT* suggestedRect);
    void OnDisplayOrThemeChanged();
    void OnTaskbarCreated();
    void OnDestroy();

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT                 HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HINSTANCE instance_           = nullptr;
    HANDLE    singleInstanceMutex_ = nullptr;
    UINT      taskbarCreatedMsg_  = 0;

    model::UserConfiguration config_{};
    model::WidgetWindowState windowState_{};
    model::DisplayContext    displayContext_{};
    model::FormattedSpeeds   latestSpeeds_{};

    config::ConfigManager      configManager_{};
    telemetry::TelemetryEngine telemetryEngine_{};
    taskbar::TaskbarDocker     taskbarDocker_{};
    ui::WidgetRenderer         renderer_{};
};

} // namespace netspeed::app
