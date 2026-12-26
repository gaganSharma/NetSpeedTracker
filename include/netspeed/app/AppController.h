#pragma once

#include "netspeed/cli/DashboardStats.h"
#include "netspeed/config/ConfigManager.h"
#include "netspeed/core/Constants.h"
#include "netspeed/model/Types.h"
#include "netspeed/taskbar/TaskbarDocker.h"
#include "netspeed/telemetry/NetworkActivityMonitor.h"
#include "netspeed/telemetry/TelemetryEngine.h"
#include "netspeed/todo/TodoStore.h"
#include "netspeed/ui/FlyoutMenu.h"
#include "netspeed/ui/WidgetRenderer.h"

#include <cstdint>
#include <string>

namespace netspeed::app {

// Classification of how OnWidgetDestroy should react to WM_DESTROY.
enum class WidgetDestroyAction {
    ExitApp,
    IgnoreForRecreate,
    RecoverExplorer
};

// Result of applying a context-menu command to UserConfiguration.
struct CommandOutcome {
    bool configChanged        = false;
    bool modeChanged          = false;
    bool unitChanged          = false;
    bool visibilityChanged    = false;
    bool dashboardModeChanged = false;
    bool requestExit          = false;
};

// Top-level application coordinator: enforces single-instance mutex, configures DPI awareness,
// owns the hidden top-level sentinel window (for TaskbarCreated / power / session broadcasts),
// visible widget window, and tabbed in-app FlyoutMenu (Network + To-Do).
class AppController {
public:
    explicit AppController(std::wstring          mutexName     = constants::kMutexName,
                           config::ConfigManager configManager = config::ConfigManager{});
    ~AppController();

    AppController(const AppController&) = delete;
    AppController& operator=(const AppController&) = delete;

    // Entry point invoked from wWinMain. Returns process exit code.
    int Run(HINSTANCE instance, int showCmd);

    // Single-instance named mutex management (exposed for isolated unit testing).
    bool AcquireSingleInstanceMutex();
    void ReleaseSingleInstanceMutex() noexcept;

    // Pure helpers (unit-testable without live windows):
    static CommandOutcome     ReduceCommand(UINT commandId,
                                            model::UserConfiguration& config) noexcept;
    static model::DisplayMode ResolveEffectiveMode(
        const model::WidgetWindowState& state) noexcept;
    static bool                ShouldExitOnWidgetDestroy(bool userRequestedExit) noexcept;
    static WidgetDestroyAction ClassifyWidgetDestroy(bool userRequestedExit,
                                                     bool recreatingWidget) noexcept;

private:
    bool RegisterWindowClasses(HINSTANCE instance) const;
    bool CreateSentinelWindow(HINSTANCE instance);
    bool CreateWidgetWindow(HINSTANCE instance);
    void StartTelemetryTimer();
    void StopTelemetryTimer() noexcept;
    void StartRecoveryTimer();
    void StopRecoveryTimer() noexcept;

    void                SaveConfigIfDirty();
    void                RenderWidget();
    bool                RecreateWidgetWindowForMode();
    bool                RecreateWidgetAfterExplorerRestart();
    void                ReanchorFlyout();
    ui::FlyoutViewModel BuildFlyoutViewModel() const noexcept;
    ui::AppWindowBounds BuildAppWindowBounds() const noexcept;
    void                OpenDashboard();
    void                ToggleFlyout();
    void                OnFlyoutAction(ui::FlyoutAction action, uint64_t itemId);
    void                OnTodoAdded(const std::wstring& taskText);
    void                OnAppWindowBoundsChanged(int x, int y, int width, int height);

    void OnTimerTick();
    void OnPaint();
    void OnContextMenu(int screenX, int screenY);
    void OnCommand(UINT commandId);
    void OnDpiChanged(int newDpi, const RECT* suggestedRect);
    void OnDisplayOrThemeChanged();
    void OnTaskbarCreated();
    void OnPowerBroadcast(WPARAM powerEvent);
    void OnWidgetDestroy();
    void RequestGracefulExit();

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT                 HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    static LRESULT CALLBACK StaticSentinelWndProc(HWND   hwnd,
                                                  UINT   msg,
                                                  WPARAM wParam,
                                                  LPARAM lParam);
    LRESULT                 HandleSentinelMessage(HWND   hwnd,
                                                  UINT   msg,
                                                  WPARAM wParam,
                                                  LPARAM lParam);

    std::wstring mutexName_;
    HINSTANCE    instance_            = nullptr;
    HANDLE       singleInstanceMutex_ = nullptr;
    HWND         sentinelHwnd_        = nullptr;
    UINT         taskbarCreatedMsg_   = 0;
    bool         userRequestedExit_   = false;
    bool         recreatingWidget_    = false;
    uint64_t     lastTickTimestampMs_ = 0;

    model::UserConfiguration config_{};
    model::UserConfiguration lastSavedConfig_{};
    model::WidgetWindowState windowState_{};
    model::DisplayContext    displayContext_{};
    model::FormattedSpeeds   latestSpeeds_{};

    config::ConfigManager             configManager_;
    telemetry::TelemetryEngine        telemetryEngine_{};
    telemetry::NetworkActivityMonitor networkMonitor_{};
    cli::DashboardStats        sessionStats_{60};
    todo::TodoStore            todoStore_{};
    taskbar::TaskbarDocker     taskbarDocker_{};
    ui::WidgetRenderer         renderer_{};
    ui::FlyoutMenu             flyoutMenu_{};
};

} // namespace netspeed::app
