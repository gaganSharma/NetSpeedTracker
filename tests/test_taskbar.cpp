#include "netspeed/taskbar/TaskbarDocker.h"

#include <iostream>

namespace {

int gTaskbarFailures = 0;

void ExpectTrue(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "[FAIL] " << name << ": expected true, got false\n";
        ++gTaskbarFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectEqInt(int actual, int expected, const char* name) {
    if (actual != expected) {
        std::cerr << "[FAIL] " << name << ": expected " << expected << ", got " << actual << "\n";
        ++gTaskbarFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void TestComputeScaledSize() {
    using netspeed::taskbar::TaskbarDocker;

    const auto s96 = TaskbarDocker::ComputeScaledSize(96);
    ExpectEqInt(s96.width, 88, "ComputeScaledSize_96DpiWidth");
    ExpectEqInt(s96.height, 36, "ComputeScaledSize_96DpiHeight");

    const auto s120 = TaskbarDocker::ComputeScaledSize(120);
    ExpectEqInt(s120.width, 110, "ComputeScaledSize_120DpiWidth");
    ExpectEqInt(s120.height, 45, "ComputeScaledSize_120DpiHeight");

    const auto s144 = TaskbarDocker::ComputeScaledSize(144);
    ExpectEqInt(s144.width, 132, "ComputeScaledSize_144DpiWidth");
    ExpectEqInt(s144.height, 54, "ComputeScaledSize_144DpiHeight");

    const auto s192 = TaskbarDocker::ComputeScaledSize(192);
    ExpectEqInt(s192.width, 176, "ComputeScaledSize_192DpiWidth");
    ExpectEqInt(s192.height, 72, "ComputeScaledSize_192DpiHeight");

    // Invalid DPI <= 0 safely falls back to 96 DPI
    const auto sZero = TaskbarDocker::ComputeScaledSize(0);
    ExpectEqInt(sZero.width, 88, "ComputeScaledSize_ZeroFallbackWidth");
    ExpectEqInt(sZero.height, 36, "ComputeScaledSize_ZeroFallbackHeight");
}

void TestComputeDockedGeometry() {
    using netspeed::taskbar::TaskbarDocker;

    // 1. Standard 1080p bottom horizontal taskbar @ 96 DPI (48px tall)
    {
        const RECT taskbar{0, 1032, 1920, 1080};
        const RECT tray{1720, 1032, 1920, 1080};
        const auto rect = TaskbarDocker::ComputeDockedGeometry(taskbar, tray, 96);

        // 1720 - 88 - 4 = 1628 (relative X = 1628 - 0), centered Y = (48 - 36)/2 = 6
        ExpectEqInt(rect.x, 1628, "DockedGeometry_1080pBottomX");
        ExpectEqInt(rect.y, 6, "DockedGeometry_1080pBottomY");
        ExpectEqInt(rect.width, 88, "DockedGeometry_1080pBottomWidth");
        ExpectEqInt(rect.height, 36, "DockedGeometry_1080pBottomHeight");
    }

    // 2. 4K bottom horizontal taskbar @ 144 DPI (72px tall)
    {
        const RECT taskbar{0, 2088, 3840, 2160};
        const RECT tray{3500, 2088, 3840, 2160};
        const auto rect = TaskbarDocker::ComputeDockedGeometry(taskbar, tray, 144);

        // gap = 6, width = 132, height = 54 -> X = 3500 - 132 - 6 = 3362, Y = (72 - 54)/2 = 9
        ExpectEqInt(rect.x, 3362, "DockedGeometry_4K144DpiX");
        ExpectEqInt(rect.y, 9, "DockedGeometry_4K144DpiY");
        ExpectEqInt(rect.width, 132, "DockedGeometry_4K144DpiWidth");
        ExpectEqInt(rect.height, 54, "DockedGeometry_4K144DpiHeight");
    }

    // 3. Top horizontal taskbar @ 96 DPI (40px tall)
    {
        const RECT taskbar{0, 0, 1920, 40};
        const RECT tray{1700, 0, 1920, 40};
        const auto rect = TaskbarDocker::ComputeDockedGeometry(taskbar, tray, 96);

        ExpectEqInt(rect.x, 1608, "DockedGeometry_TopTaskbarX");
        ExpectEqInt(rect.y, 2, "DockedGeometry_TopTaskbarY");
    }

    // 4. Thin horizontal taskbar clamps height so it never clips outside taskbar
    {
        const RECT taskbar{0, 1050, 1920, 1080}; // 30px tall < 36px base widget height
        const RECT tray{1750, 1050, 1920, 1080};
        const auto rect = TaskbarDocker::ComputeDockedGeometry(taskbar, tray, 96);

        ExpectEqInt(rect.height, 28, "DockedGeometry_ThinTaskbarClampsHeight");
        ExpectEqInt(rect.y, 1, "DockedGeometry_ThinTaskbarCentersY");
    }

    // 5. Missing/empty trayBounds falls back to right edge of taskbar
    {
        const RECT taskbar{0, 1032, 1920, 1080};
        const RECT emptyTray{0, 0, 0, 0};
        const auto rect = TaskbarDocker::ComputeDockedGeometry(taskbar, emptyTray, 96);

        // 1920 - 88 - 4 = 1828
        ExpectEqInt(rect.x, 1828, "DockedGeometry_EmptyTrayFallbackX");
    }

    // 6. Multi-monitor negative-coordinate taskbar (left monitor -1920..0)
    {
        const RECT taskbar{-1920, 1032, 0, 1080};
        const RECT tray{-200, 1032, 0, 1080};
        const auto rect = TaskbarDocker::ComputeDockedGeometry(taskbar, tray, 96);

        // screenX = -200 - 88 - 4 = -292 -> parent-relative X = -292 - (-1920) = 1628
        ExpectEqInt(rect.x, 1628, "DockedGeometry_NegativeMonitorRelativeX");
        ExpectEqInt(rect.y, 6, "DockedGeometry_NegativeMonitorRelativeY");
    }

    // 7. Right vertical taskbar (Windows 10: 62px wide x 1080px tall)
    {
        const RECT taskbar{1858, 0, 1920, 1080};
        const RECT tray{1858, 900, 1920, 1080};
        const auto rect = TaskbarDocker::ComputeDockedGeometry(taskbar, tray, 96);

        // width clamped to 62 - 4 = 58, centered X = (62 - 58)/2 = 2
        // Y = 900 - 36 - 4 = 860
        ExpectEqInt(rect.width, 58, "DockedGeometry_VerticalClampedWidth");
        ExpectEqInt(rect.x, 2, "DockedGeometry_VerticalCenteredX");
        ExpectEqInt(rect.y, 860, "DockedGeometry_VerticalAboveTrayY");
    }
}

void TestComputeClampedFloatingPosition() {
    using netspeed::taskbar::TaskbarDocker;

    const RECT workArea{0, 0, 1920, 1040};

    // In-bounds coordinates remain unchanged
    const POINT inBounds =
        TaskbarDocker::ComputeClampedFloatingPosition(400, 300, 88, 36, workArea);
    ExpectEqInt(inBounds.x, 400, "FloatingClamp_InBoundsX");
    ExpectEqInt(inBounds.y, 300, "FloatingClamp_InBoundsY");

    // Off-screen negative coordinates clamp to top-left of work area
    const POINT tooLow =
        TaskbarDocker::ComputeClampedFloatingPosition(-500, -100, 88, 36, workArea);
    ExpectEqInt(tooLow.x, 0, "FloatingClamp_NegativeX");
    ExpectEqInt(tooLow.y, 0, "FloatingClamp_NegativeY");

    // Off-screen positive coordinates (disconnected monitor) clamp inside right/bottom edge
    const POINT tooHigh =
        TaskbarDocker::ComputeClampedFloatingPosition(3500, 2000, 88, 36, workArea);
    ExpectEqInt(tooHigh.x, 1920 - 88, "FloatingClamp_OverflowX");
    ExpectEqInt(tooHigh.y, 1040 - 36, "FloatingClamp_OverflowY");
}

void TestHasGeometryChanged() {
    using netspeed::model::WidgetWindowState;
    using netspeed::taskbar::TaskbarDocker;
    using netspeed::taskbar::WidgetRect;

    WidgetWindowState state{};
    state.currentX = 1628;
    state.currentY = 6;
    state.widthPx  = 88;
    state.heightPx = 36;

    const WidgetRect same{1628, 6, 88, 36};
    const WidgetRect movedX{1600, 6, 88, 36};
    const WidgetRect resized{1628, 6, 110, 45};

    ExpectTrue(!TaskbarDocker::HasGeometryChanged(state, same),
               "HasGeometryChanged_FalseWhenUnchanged");
    ExpectTrue(TaskbarDocker::HasGeometryChanged(state, movedX),
               "HasGeometryChanged_TrueWhenMoved");
    ExpectTrue(TaskbarDocker::HasGeometryChanged(state, resized),
               "HasGeometryChanged_TrueWhenResized");
}

void TestLiveTaskbarReadOnlySmoke() {
    using netspeed::model::DisplayContext;
    using netspeed::model::DisplayMode;
    using netspeed::model::UserConfiguration;
    using netspeed::model::WidgetWindowState;
    using netspeed::taskbar::TaskbarDocker;

    const UINT msgId = TaskbarDocker::RegisterTaskbarCreatedMessage();
    ExpectTrue(msgId != 0, "LiveTaskbarSmoke_TaskbarCreatedMsgRegistered");

    TaskbarDocker  docker;
    DisplayContext ctx{};
    // Non-destructive read-only query against Shell_TrayWnd.
    // In headless CI or restricted desktop sessions, GetWindowRect(Shell_TrayWnd) may be denied;
    // verify either valid geometry on an interactive desktop or clean zeroed fallback otherwise.
    if (docker.RefreshTaskbarGeometry(ctx)) {
        ExpectTrue(ctx.taskbarBounds.right > ctx.taskbarBounds.left &&
                       ctx.taskbarBounds.bottom > ctx.taskbarBounds.top,
                   "LiveTaskbarSmoke_ValidTaskbarBounds");
        ExpectTrue(ctx.dpiScale >= 96, "LiveTaskbarSmoke_ValidDpiScale");
    } else {
        ExpectEqInt(ctx.taskbarBounds.right - ctx.taskbarBounds.left,
                    0,
                    "LiveTaskbarSmoke_RestrictedSessionCleanZeroBounds");
    }

    // ADR-001 fallback check: when docking cannot attach (null HWND), falls back cleanly to Floating
    WidgetWindowState state{};
    UserConfiguration cfg{};
    cfg.displayMode  = DisplayMode::Docked;
    cfg.floatingPosX = 120;
    cfg.floatingPosY = 140;
    ExpectTrue(docker.ApplyDisplayMode(state, ctx, cfg), "ApplyDisplayMode_FallbackToFloatingOk");
    ExpectTrue(!state.isAttachedToTaskbar, "ApplyDisplayMode_FallbackNotAttached");
}

} // namespace

int RunTaskbarTests() {
    TestComputeScaledSize();
    TestComputeDockedGeometry();
    TestComputeClampedFloatingPosition();
    TestHasGeometryChanged();
    TestLiveTaskbarReadOnlySmoke();
    return gTaskbarFailures;
}
