#include "netspeed/taskbar/TaskbarDocker.h"

#include "netspeed/core/Constants.h"

namespace netspeed::taskbar {

UINT TaskbarDocker::RegisterTaskbarCreatedMessage() {
    return RegisterWindowMessageW(constants::kTaskbarCreatedMsg);
}

bool TaskbarDocker::RefreshTaskbarGeometry(model::DisplayContext& displayContext) const {
    HWND shellTray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!shellTray) {
        return false;
    }

    HWND trayNotify = FindWindowExW(shellTray, nullptr, L"TrayNotifyWnd", nullptr);
    GetWindowRect(shellTray, &displayContext.taskbarBounds);
    if (trayNotify) {
        GetWindowRect(trayNotify, &displayContext.trayBounds);
    }

    displayContext.monitorHandle = MonitorFromWindow(shellTray, MONITOR_DEFAULTTOPRIMARY);
    return true;
}

bool TaskbarDocker::ApplyDisplayMode(model::WidgetWindowState&       windowState,
                                     model::DisplayContext&          displayContext,
                                     const model::UserConfiguration& config) const {
    if (config.displayMode == model::DisplayMode::Docked) {
        if (AttachToTaskbar(windowState, displayContext)) {
            return true;
        }
        // Fallback to Floating mode if Shell_TrayWnd cannot be resolved (ADR-001)
    }
    return DetachToFloating(windowState, config);
}

bool TaskbarDocker::SyncPosition(model::WidgetWindowState& windowState,
                                 model::DisplayContext&    displayContext) const {
    if (!windowState.hwnd || !windowState.isAttachedToTaskbar) {
        return false;
    }

    // TODO: Re-query Shell_TrayWnd and TrayNotifyWnd rects; if edge moved, reposition via
    // SetWindowPos(..., SWP_NOACTIVATE | SWP_NOZORDER).
    return RefreshTaskbarGeometry(displayContext);
}

bool TaskbarDocker::HandleTaskbarCreated(model::WidgetWindowState&       windowState,
                                         model::DisplayContext&          displayContext,
                                         const model::UserConfiguration& config) const {
    windowState.parentHwnd          = nullptr;
    windowState.isAttachedToTaskbar = false;
    return ApplyDisplayMode(windowState, displayContext, config);
}

bool TaskbarDocker::AttachToTaskbar(model::WidgetWindowState& windowState,
                                    model::DisplayContext&    displayContext) const {
    // TODO: Resolve Shell_TrayWnd, switch style to WS_CHILD, call SetParent, and SyncPosition.
    (void)windowState;
    (void)displayContext;
    return false;
}

bool TaskbarDocker::DetachToFloating(model::WidgetWindowState&       windowState,
                                     const model::UserConfiguration& config) const {
    // TODO: Switch style to WS_POPUP | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, call SetParent(hwnd, nullptr),
    // and restore saved floating position (config.floatingPosX, config.floatingPosY).
    windowState.parentHwnd          = nullptr;
    windowState.isAttachedToTaskbar = false;
    windowState.currentX            = config.floatingPosX;
    windowState.currentY            = config.floatingPosY;
    return true;
}

} // namespace netspeed::taskbar
