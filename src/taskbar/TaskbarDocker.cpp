#include "netspeed/taskbar/TaskbarDocker.h"

#include "netspeed/core/Constants.h"

#include <algorithm>
#include <cstring>

namespace netspeed::taskbar {

namespace {

constexpr int kBaseGapPx       = 4;
constexpr int kMinWidgetExtent = 16;

int ScaleByDpi(int baseValue, int dpi) noexcept {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    return (baseValue * effectiveDpi + (constants::kBaseDpi / 2)) / constants::kBaseDpi;
}

bool IsRectNonEmpty(const RECT& r) noexcept {
    return (r.right > r.left) && (r.bottom > r.top);
}

} // namespace

UINT TaskbarDocker::RegisterTaskbarCreatedMessage() {
    return RegisterWindowMessageW(constants::kTaskbarCreatedMsg);
}

int TaskbarDocker::QueryWindowDpi(HWND hwnd) noexcept {
    if (hwnd != nullptr && IsWindow(hwnd)) {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        HMODULE user32          = GetModuleHandleW(L"user32.dll");
        if (user32 != nullptr) {
            FARPROC proc = GetProcAddress(user32, "GetDpiForWindow");
            if (proc != nullptr) {
                GetDpiForWindowFn getDpi = nullptr;
                static_assert(sizeof(getDpi) == sizeof(proc), "Function pointer size mismatch");
                std::memcpy(&getDpi, &proc, sizeof(getDpi));
                const UINT dpi = getDpi(hwnd);
                if (dpi > 0) {
                    return static_cast<int>(dpi);
                }
            }
        }
    }
    return constants::kBaseDpi;
}

WidgetSize TaskbarDocker::ComputeScaledSize(int dpi) noexcept {
    WidgetSize size{};
    size.width  = std::max(ScaleByDpi(constants::kBaseWidgetWidthPx, dpi), kMinWidgetExtent);
    size.height = std::max(ScaleByDpi(constants::kBaseWidgetHeightPx, dpi), kMinWidgetExtent);
    return size;
}

WidgetRect TaskbarDocker::ComputeDockedGeometry(const RECT& taskbarBounds,
                                                const RECT& trayBounds,
                                                int         dpi) noexcept {
    const WidgetSize scaled = ComputeScaledSize(dpi);
    const int        gapPx  = std::max(ScaleByDpi(kBaseGapPx, dpi), 1);

    const int taskbarWidth  = taskbarBounds.right - taskbarBounds.left;
    const int taskbarHeight = taskbarBounds.bottom - taskbarBounds.top;

    WidgetRect result{};
    if (taskbarWidth <= 0 || taskbarHeight <= 0) {
        result.x      = 0;
        result.y      = 0;
        result.width  = scaled.width;
        result.height = scaled.height;
        return result;
    }

    const bool isHorizontal = (taskbarWidth >= taskbarHeight);
    if (isHorizontal) {
        const int maxH = std::max(taskbarHeight - 2, kMinWidgetExtent);
        const int maxW = std::max(taskbarWidth - 2 * gapPx, kMinWidgetExtent);
        result.height  = std::min(scaled.height, maxH);
        result.width   = std::min(scaled.width, maxW);

        const int anchorRight =
            IsRectNonEmpty(trayBounds) ? trayBounds.left : taskbarBounds.right;
        const int desiredScreenX = anchorRight - result.width - gapPx;
        const int minScreenX     = taskbarBounds.left + gapPx;
        const int maxScreenX     = std::max<int>(minScreenX, taskbarBounds.right - result.width - gapPx);
        const int screenX        = std::clamp(desiredScreenX, minScreenX, maxScreenX);
        const int screenY        = taskbarBounds.top + (taskbarHeight - result.height) / 2;

        result.x = screenX - taskbarBounds.left;
        result.y = screenY - taskbarBounds.top;
    } else {
        // Vertical taskbar (Windows 10 left/right edge)
        const int maxW = std::max(taskbarWidth - 4, kMinWidgetExtent);
        const int maxH = std::max(taskbarHeight - 2 * gapPx, kMinWidgetExtent);
        result.width   = std::min(scaled.width, maxW);
        result.height  = std::min(scaled.height, maxH);

        const int anchorBottom =
            IsRectNonEmpty(trayBounds) ? trayBounds.top : taskbarBounds.bottom;
        const int desiredScreenY = anchorBottom - result.height - gapPx;
        const int minScreenY     = taskbarBounds.top + gapPx;
        const int maxScreenY     = std::max<int>(minScreenY, taskbarBounds.bottom - result.height - gapPx);
        const int screenX        = taskbarBounds.left + (taskbarWidth - result.width) / 2;
        const int screenY        = std::clamp(desiredScreenY, minScreenY, maxScreenY);

        result.x = screenX - taskbarBounds.left;
        result.y = screenY - taskbarBounds.top;
    }

    return result;
}

POINT TaskbarDocker::ComputeClampedFloatingPosition(int         desiredX,
                                                    int         desiredY,
                                                    int         width,
                                                    int         height,
                                                    const RECT& workArea) noexcept {
    POINT pt{desiredX, desiredY};
    if (!IsRectNonEmpty(workArea)) {
        return pt;
    }

    const int maxX = std::max<int>(workArea.left, workArea.right - std::max(width, 0));
    const int maxY = std::max<int>(workArea.top, workArea.bottom - std::max(height, 0));

    pt.x = std::clamp<int>(desiredX, workArea.left, maxX);
    pt.y = std::clamp<int>(desiredY, workArea.top, maxY);
    return pt;
}

bool TaskbarDocker::HasGeometryChanged(const model::WidgetWindowState& state,
                                       const WidgetRect&               target) noexcept {
    return state.currentX != target.x || state.currentY != target.y ||
           state.widthPx != target.width || state.heightPx != target.height;
}

bool TaskbarDocker::RefreshTaskbarGeometry(model::DisplayContext& displayContext) const {
    HWND shellTray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (shellTray == nullptr || !IsWindow(shellTray)) {
        displayContext.taskbarBounds = {0, 0, 0, 0};
        displayContext.trayBounds    = {0, 0, 0, 0};
        return false;
    }

    if (!GetWindowRect(shellTray, &displayContext.taskbarBounds)) {
        return false;
    }

    HWND trayNotify = FindWindowExW(shellTray, nullptr, L"TrayNotifyWnd", nullptr);
    if (trayNotify != nullptr && IsWindow(trayNotify)) {
        if (!GetWindowRect(trayNotify, &displayContext.trayBounds)) {
            displayContext.trayBounds = {0, 0, 0, 0};
        }
    } else {
        displayContext.trayBounds = {0, 0, 0, 0};
    }

    displayContext.monitorHandle = MonitorFromWindow(shellTray, MONITOR_DEFAULTTOPRIMARY);
    displayContext.dpiScale      = QueryWindowDpi(shellTray);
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
    return DetachToFloating(windowState, displayContext, config);
}

bool TaskbarDocker::SyncPosition(model::WidgetWindowState& windowState,
                                 model::DisplayContext&    displayContext) const {
    if (windowState.hwnd == nullptr || !IsWindow(windowState.hwnd)) {
        return false;
    }

    HWND currentShellTray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (currentShellTray == nullptr || !IsWindow(currentShellTray)) {
        windowState.parentHwnd          = nullptr;
        windowState.isAttachedToTaskbar = false;
        return false;
    }

    // Self-heal if explorer.exe restarted or our child window lost its Shell_TrayWnd parent.
    if (!windowState.isAttachedToTaskbar || windowState.parentHwnd != currentShellTray ||
        !IsWindow(windowState.parentHwnd) || GetParent(windowState.hwnd) != currentShellTray) {
        return AttachToTaskbar(windowState, displayContext);
    }

    if (!RefreshTaskbarGeometry(displayContext)) {
        return false;
    }

    const WidgetRect target = ComputeDockedGeometry(
        displayContext.taskbarBounds, displayContext.trayBounds, displayContext.dpiScale);

    if (!HasGeometryChanged(windowState, target)) {
        return true;
    }

    windowState.currentX = target.x;
    windowState.currentY = target.y;
    windowState.widthPx  = target.width;
    windowState.heightPx = target.height;

    return SetWindowPos(windowState.hwnd,
                        nullptr,
                        target.x,
                        target.y,
                        target.width,
                        target.height,
                        SWP_NOACTIVATE | SWP_NOZORDER) != 0;
}

bool TaskbarDocker::HandleTaskbarCreated(model::WidgetWindowState&       windowState,
                                         model::DisplayContext&          displayContext,
                                         const model::UserConfiguration& config) const {
    windowState.parentHwnd          = nullptr;
    windowState.isAttachedToTaskbar = false;
    return ApplyDisplayMode(windowState, displayContext, config);
}

bool TaskbarDocker::CaptureFloatingPosition(model::WidgetWindowState& windowState,
                                            model::UserConfiguration& config) const {
    if (windowState.hwnd == nullptr || !IsWindow(windowState.hwnd) ||
        windowState.isAttachedToTaskbar) {
        return false;
    }

    RECT rect{};
    if (!GetWindowRect(windowState.hwnd, &rect)) {
        return false;
    }

    windowState.currentX = rect.left;
    windowState.currentY = rect.top;
    config.floatingPosX  = rect.left;
    config.floatingPosY  = rect.top;
    return true;
}

bool TaskbarDocker::AttachToTaskbar(model::WidgetWindowState& windowState,
                                    model::DisplayContext&    displayContext) const {
    if (windowState.hwnd == nullptr || !IsWindow(windowState.hwnd)) {
        return false;
    }

    HWND shellTray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (shellTray == nullptr || !IsWindow(shellTray)) {
        return false;
    }

    if (!RefreshTaskbarGeometry(displayContext)) {
        return false;
    }

    // Hide and clear WS_EX_LAYERED before cross-process SetParent so Win32/DWM tears down any
    // existing top-level layered redirection sprite cleanly before binding to Shell_TrayWnd.
    if (IsWindowVisible(windowState.hwnd) != FALSE) {
        ShowWindow(windowState.hwnd, SW_HIDE);
    }

    LONG_PTR exStyle = GetWindowLongPtrW(windowState.hwnd, GWL_EXSTYLE);
    if ((exStyle & static_cast<LONG_PTR>(WS_EX_LAYERED)) != 0) {
        SetWindowLongPtrW(
            windowState.hwnd, GWL_EXSTYLE, exStyle & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
    }

    // MSDN SetParent ordering: switch WS_POPUP -> WS_CHILD before calling SetParent.
    LONG_PTR style = GetWindowLongPtrW(windowState.hwnd, GWL_STYLE);
    style          = (style & ~static_cast<LONG_PTR>(WS_POPUP)) |
                     static_cast<LONG_PTR>(WS_CHILD | WS_CLIPSIBLINGS);
    SetWindowLongPtrW(windowState.hwnd, GWL_STYLE, style);

    SetParent(windowState.hwnd, shellTray);
    if (GetParent(windowState.hwnd) != shellTray) {
        windowState.parentHwnd          = nullptr;
        windowState.isAttachedToTaskbar = false;
        return false;
    }

    // Re-apply WS_EX_LAYERED after SetParent so UpdateLayeredWindow allocates a fresh child sprite.
    exStyle = GetWindowLongPtrW(windowState.hwnd, GWL_EXSTYLE);
    exStyle = (exStyle & ~static_cast<LONG_PTR>(WS_EX_TOPMOST)) |
              static_cast<LONG_PTR>(WS_EX_LAYERED | WS_EX_TOOLWINDOW);
    SetWindowLongPtrW(windowState.hwnd, GWL_EXSTYLE, exStyle);

    const WidgetRect target = ComputeDockedGeometry(
        displayContext.taskbarBounds, displayContext.trayBounds, displayContext.dpiScale);

    windowState.parentHwnd          = shellTray;
    windowState.isAttachedToTaskbar = true;
    windowState.currentX            = target.x;
    windowState.currentY            = target.y;
    windowState.widthPx             = target.width;
    windowState.heightPx            = target.height;

    SetWindowPos(windowState.hwnd,
                 HWND_TOP,
                 target.x,
                 target.y,
                 target.width,
                 target.height,
                 SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    return true;
}

bool TaskbarDocker::DetachToFloating(model::WidgetWindowState&       windowState,
                                     const model::DisplayContext&    displayContext,
                                     const model::UserConfiguration& config) const {
    const int        dpi  = (displayContext.dpiScale > 0) ? displayContext.dpiScale
                                                          : QueryWindowDpi(windowState.hwnd);
    const WidgetSize size = ComputeScaledSize(dpi);

    POINT desiredPt{config.floatingPosX, config.floatingPosY};
    RECT  workArea{0, 0, 0, 0};

    HMONITOR monitor = MonitorFromPoint(desiredPt, MONITOR_DEFAULTTONEAREST);
    if (monitor != nullptr) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(MONITORINFO);
        if (GetMonitorInfoW(monitor, &mi)) {
            workArea = mi.rcWork;
        }
    }

    const POINT clamped = ComputeClampedFloatingPosition(
        config.floatingPosX, config.floatingPosY, size.width, size.height, workArea);

    windowState.parentHwnd          = nullptr;
    windowState.isAttachedToTaskbar = false;
    windowState.currentX            = clamped.x;
    windowState.currentY            = clamped.y;
    windowState.widthPx             = size.width;
    windowState.heightPx            = size.height;

    if (windowState.hwnd == nullptr || !IsWindow(windowState.hwnd)) {
        return true;
    }

    // Hide and clear WS_EX_LAYERED before detaching from Shell_TrayWnd so DWM allocates a fresh
    // top-level layered redirection surface after transitioning back to WS_POPUP.
    if (IsWindowVisible(windowState.hwnd) != FALSE) {
        ShowWindow(windowState.hwnd, SW_HIDE);
    }

    LONG_PTR exStyle = GetWindowLongPtrW(windowState.hwnd, GWL_EXSTYLE);
    if ((exStyle & static_cast<LONG_PTR>(WS_EX_LAYERED)) != 0) {
        SetWindowLongPtrW(
            windowState.hwnd, GWL_EXSTYLE, exStyle & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
    }

    // MSDN SetParent ordering: detach parent first, then switch WS_CHILD -> WS_POPUP.
    SetParent(windowState.hwnd, nullptr);

    LONG_PTR style = GetWindowLongPtrW(windowState.hwnd, GWL_STYLE);
    style          = (style & ~static_cast<LONG_PTR>(WS_CHILD | WS_CLIPSIBLINGS)) |
                     static_cast<LONG_PTR>(WS_POPUP);
    SetWindowLongPtrW(windowState.hwnd, GWL_STYLE, style);

    exStyle = GetWindowLongPtrW(windowState.hwnd, GWL_EXSTYLE);
    exStyle |= static_cast<LONG_PTR>(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST);
    SetWindowLongPtrW(windowState.hwnd, GWL_EXSTYLE, exStyle);

    SetWindowPos(windowState.hwnd,
                 HWND_TOPMOST,
                 clamped.x,
                 clamped.y,
                 size.width,
                 size.height,
                 SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    return true;
}

} // namespace netspeed::taskbar
