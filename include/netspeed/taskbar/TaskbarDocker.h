#pragma once

#include "netspeed/model/Types.h"

namespace netspeed::taskbar {

// Resolves Shell_TrayWnd and TrayNotifyWnd, switches between WS_CHILD (Docked) and
// WS_POPUP (Floating), synchronises widget geometry without stealing focus, and
// recovers from explorer.exe restarts via the TaskbarCreated broadcast message.
class TaskbarDocker {
public:
    TaskbarDocker() = default;
    ~TaskbarDocker() = default;

    // Registers and returns the "TaskbarCreated" window message identifier.
    static UINT RegisterTaskbarCreatedMessage();

    // Resolves Shell_TrayWnd and TrayNotifyWnd handles and updates DisplayContext bounds.
    bool RefreshTaskbarGeometry(model::DisplayContext& displayContext) const;

    // Applies the requested DisplayMode (Docked WS_CHILD or Floating WS_POPUP) to the widget.
    // Falls back to Floating mode if Shell_TrayWnd cannot be resolved (ADR-001).
    bool ApplyDisplayMode(model::WidgetWindowState&       windowState,
                          model::DisplayContext&          displayContext,
                          const model::UserConfiguration& config) const;

    // Synchronises widget position adjacent to TrayNotifyWnd when in Docked mode
    // using SetWindowPos(..., SWP_NOACTIVATE).
    bool SyncPosition(model::WidgetWindowState& windowState,
                      model::DisplayContext&    displayContext) const;

    // Handles explorer.exe restart recovery by re-acquiring Shell_TrayWnd and re-parenting.
    bool HandleTaskbarCreated(model::WidgetWindowState&       windowState,
                              model::DisplayContext&          displayContext,
                              const model::UserConfiguration& config) const;

private:
    bool AttachToTaskbar(model::WidgetWindowState& windowState,
                         model::DisplayContext&    displayContext) const;
    bool DetachToFloating(model::WidgetWindowState&       windowState,
                          const model::UserConfiguration& config) const;
};

} // namespace netspeed::taskbar
