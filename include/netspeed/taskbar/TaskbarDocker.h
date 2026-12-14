#pragma once

#include "netspeed/model/Types.h"

namespace netspeed::taskbar {

struct WidgetSize {
    int width  = constants::kBaseWidgetWidthPx;
    int height = constants::kBaseWidgetHeightPx;
};

struct WidgetRect {
    int x      = 0;
    int y      = 0;
    int width  = constants::kBaseWidgetWidthPx;
    int height = constants::kBaseWidgetHeightPx;
};

// Resolves Shell_TrayWnd and TrayNotifyWnd, switches between WS_CHILD (Docked) and
// WS_POPUP (Floating), synchronises widget geometry without stealing focus, and
// recovers from explorer.exe restarts via the TaskbarCreated broadcast message.
class TaskbarDocker {
public:
    TaskbarDocker() = default;
    ~TaskbarDocker() = default;

    // Registers and returns the "TaskbarCreated" window message identifier.
    static UINT RegisterTaskbarCreatedMessage();

    // Resolves Shell_TrayWnd and TrayNotifyWnd handles and updates DisplayContext bounds & DPI.
    bool RefreshTaskbarGeometry(model::DisplayContext& displayContext) const;

    // Applies the requested DisplayMode (Docked WS_CHILD or Floating WS_POPUP) to the widget.
    // Falls back to Floating mode if Shell_TrayWnd cannot be resolved (ADR-001).
    bool ApplyDisplayMode(model::WidgetWindowState&       windowState,
                          model::DisplayContext&          displayContext,
                          const model::UserConfiguration& config) const;

    // Synchronises widget position adjacent to TrayNotifyWnd when in Docked mode
    // using SetWindowPos(..., SWP_NOACTIVATE | SWP_NOZORDER). Also detects and heals
    // a stale Shell_TrayWnd parent if explorer.exe restarted.
    bool SyncPosition(model::WidgetWindowState& windowState,
                      model::DisplayContext&    displayContext) const;

    // Handles explorer.exe restart recovery by re-acquiring Shell_TrayWnd and re-parenting.
    bool HandleTaskbarCreated(model::WidgetWindowState&       windowState,
                              model::DisplayContext&          displayContext,
                              const model::UserConfiguration& config) const;

    // Captures the current screen position of a Floating-mode widget into windowState & config.
    bool CaptureFloatingPosition(model::WidgetWindowState& windowState,
                                 model::UserConfiguration& config) const;

    // Pure geometry helpers (unit-testable without live Win32 window mutation):

    // Computes DPI-scaled base widget dimensions (falls back to 96 DPI if dpi <= 0).
    static WidgetSize ComputeScaledSize(int dpi) noexcept;

    // Computes parent-relative (Shell_TrayWnd) docked widget rect for horizontal or vertical
    // taskbars, anchored adjacent to TrayNotifyWnd (or right/bottom edge if trayBounds is empty).
    static WidgetRect ComputeDockedGeometry(const RECT& taskbarBounds,
                                            const RECT& trayBounds,
                                            int         dpi) noexcept;

    // Clamps a desired floating screen coordinate inside the target monitor work area.
    static POINT ComputeClampedFloatingPosition(int         desiredX,
                                                int         desiredY,
                                                int         width,
                                                int         height,
                                                const RECT& workArea) noexcept;

    // Returns true when target geometry differs from the widget's cached coordinates or size.
    static bool HasGeometryChanged(const model::WidgetWindowState& state,
                                   const WidgetRect&               target) noexcept;

private:
    static int QueryWindowDpi(HWND hwnd) noexcept;

    bool AttachToTaskbar(model::WidgetWindowState& windowState,
                         model::DisplayContext&    displayContext) const;
    bool DetachToFloating(model::WidgetWindowState&       windowState,
                          const model::DisplayContext&    displayContext,
                          const model::UserConfiguration& config) const;
};

} // namespace netspeed::taskbar
