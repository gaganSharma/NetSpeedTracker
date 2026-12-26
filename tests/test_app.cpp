#include "netspeed/app/AppController.h"

#include "resource.h"

#include <iostream>
#include <string>

namespace {

int gAppFailures = 0;

void ExpectTrue(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "[FAIL] " << name << ": expected true, got false\n";
        ++gAppFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void TestReduceCommand() {
    using netspeed::app::AppController;
    using netspeed::model::DisplayMode;
    using netspeed::model::SpeedUnit;
    using netspeed::model::UserConfiguration;

    UserConfiguration cfg{};

    // Docked -> Docked is a no-op
    const auto sameDocked = AppController::ReduceCommand(IDM_MODE_DOCKED, cfg);
    ExpectTrue(!sameDocked.configChanged && !sameDocked.modeChanged && !sameDocked.requestExit,
               "ReduceCommand_AlreadyDockedNoOp");

    // Docked -> Floating changes mode
    const auto toFloating = AppController::ReduceCommand(IDM_MODE_FLOATING, cfg);
    ExpectTrue(toFloating.configChanged && toFloating.modeChanged &&
                   cfg.displayMode == DisplayMode::Floating,
               "ReduceCommand_SwitchToFloating");

    // Floating -> Docked changes mode back
    const auto toDocked = AppController::ReduceCommand(IDM_MODE_DOCKED, cfg);
    ExpectTrue(toDocked.configChanged && toDocked.modeChanged &&
                   cfg.displayMode == DisplayMode::Docked,
               "ReduceCommand_SwitchToDocked");

    // Bytes -> Bits changes unit
    const auto toBits = AppController::ReduceCommand(IDM_UNIT_BITS, cfg);
    ExpectTrue(toBits.configChanged && toBits.unitChanged && cfg.speedUnit == SpeedUnit::BitsPerSec,
               "ReduceCommand_SwitchToBits");

    // Bits -> Bits is a no-op
    const auto sameBits = AppController::ReduceCommand(IDM_UNIT_BITS, cfg);
    ExpectTrue(!sameBits.configChanged && !sameBits.unitChanged, "ReduceCommand_AlreadyBitsNoOp");

    // Bits -> Bytes changes unit back
    const auto toBytes = AppController::ReduceCommand(IDM_UNIT_BYTES, cfg);
    ExpectTrue(toBytes.configChanged && toBytes.unitChanged &&
                   cfg.speedUnit == SpeedUnit::BytesPerSec,
               "ReduceCommand_SwitchToBytes");

    // DashboardMode: Flyout -> Flyout is a no-op
    const auto sameFlyout = AppController::ReduceCommand(IDM_DASHBOARD_FLYOUT, cfg);
    ExpectTrue(!sameFlyout.configChanged && !sameFlyout.dashboardModeChanged,
               "ReduceCommand_AlreadyFlyoutNoOp");

    // DashboardMode: Flyout -> AppWindow
    const auto toAppWindow = AppController::ReduceCommand(IDM_DASHBOARD_APPWINDOW, cfg);
    ExpectTrue(toAppWindow.configChanged && toAppWindow.dashboardModeChanged &&
                   cfg.dashboardMode == netspeed::model::DashboardMode::AppWindow,
               "ReduceCommand_SwitchToAppWindow");

    // DashboardMode: AppWindow -> Flyout
    const auto backToFlyout = AppController::ReduceCommand(IDM_DASHBOARD_FLYOUT, cfg);
    ExpectTrue(backToFlyout.configChanged && backToFlyout.dashboardModeChanged &&
                   cfg.dashboardMode == netspeed::model::DashboardMode::Flyout,
               "ReduceCommand_SwitchToFlyout");

    // SpeedVisibility: Both -> Both (no-op), DownloadOnly, UploadOnly, Both
    const auto sameVis = AppController::ReduceCommand(IDM_VIS_BOTH, cfg);
    ExpectTrue(!sameVis.configChanged && !sameVis.visibilityChanged,
               "ReduceCommand_AlreadyBothVisNoOp");

    const auto toDownOnly = AppController::ReduceCommand(IDM_VIS_DOWNLOAD, cfg);
    ExpectTrue(toDownOnly.configChanged && toDownOnly.visibilityChanged &&
                   cfg.speedVisibility == netspeed::model::SpeedVisibility::DownloadOnly,
               "ReduceCommand_SwitchToDownloadOnly");

    const auto toUpOnly = AppController::ReduceCommand(IDM_VIS_UPLOAD, cfg);
    ExpectTrue(toUpOnly.configChanged && toUpOnly.visibilityChanged &&
                   cfg.speedVisibility == netspeed::model::SpeedVisibility::UploadOnly,
               "ReduceCommand_SwitchToUploadOnly");

    const auto backToBoth = AppController::ReduceCommand(IDM_VIS_BOTH, cfg);
    ExpectTrue(backToBoth.configChanged && backToBoth.visibilityChanged &&
                   cfg.speedVisibility == netspeed::model::SpeedVisibility::Both,
               "ReduceCommand_SwitchBackToBothVis");

    // Exit requests shutdown without marking config changed
    const auto exitCmd = AppController::ReduceCommand(IDM_EXIT, cfg);
    ExpectTrue(exitCmd.requestExit && !exitCmd.configChanged, "ReduceCommand_ExitRequestsShutdown");

    // Unknown command ID is a no-op
    const auto unknownCmd = AppController::ReduceCommand(9999, cfg);
    ExpectTrue(!unknownCmd.configChanged && !unknownCmd.modeChanged && !unknownCmd.unitChanged &&
                   !unknownCmd.requestExit,
               "ReduceCommand_UnknownNoOp");
}

void TestLifecycleHelpers() {
    using netspeed::app::AppController;
    using netspeed::app::WidgetDestroyAction;
    using netspeed::model::DisplayMode;
    using netspeed::model::WidgetWindowState;

    WidgetWindowState state{};
    state.isAttachedToTaskbar = true;
    ExpectTrue(AppController::ResolveEffectiveMode(state) == DisplayMode::Docked,
               "ResolveEffectiveMode_AttachedIsDocked");

    state.isAttachedToTaskbar = false;
    ExpectTrue(AppController::ResolveEffectiveMode(state) == DisplayMode::Floating,
               "ResolveEffectiveMode_DetachedIsFloating");

    ExpectTrue(!AppController::ShouldExitOnWidgetDestroy(false),
               "ShouldExitOnWidgetDestroy_FalseSurvivesExplorerCrash");
    ExpectTrue(AppController::ShouldExitOnWidgetDestroy(true),
               "ShouldExitOnWidgetDestroy_TrueExitsOnUserRequest");

    ExpectTrue(AppController::ClassifyWidgetDestroy(true, false) == WidgetDestroyAction::ExitApp,
               "ClassifyWidgetDestroy_UserExitWins");
    ExpectTrue(AppController::ClassifyWidgetDestroy(true, true) == WidgetDestroyAction::ExitApp,
               "ClassifyWidgetDestroy_UserExitOverridesRecreate");
    ExpectTrue(AppController::ClassifyWidgetDestroy(false, true) ==
                   WidgetDestroyAction::IgnoreForRecreate,
               "ClassifyWidgetDestroy_IntentionalModeSwitchRecreate");
    ExpectTrue(AppController::ClassifyWidgetDestroy(false, false) ==
                   WidgetDestroyAction::RecoverExplorer,
               "ClassifyWidgetDestroy_UnexpectedDestroyRecoversExplorer");
}

void TestSingleInstanceMutex() {
    using netspeed::app::AppController;

    const std::wstring testMutex =
        L"Local\\NetSpeedTaskbar_UnitTest_" + std::to_wstring(GetCurrentProcessId());

    AppController first(testMutex);
    AppController second(testMutex);

    ExpectTrue(first.AcquireSingleInstanceMutex(), "SingleInstance_FirstAcquiresMutex");
    ExpectTrue(!second.AcquireSingleInstanceMutex(), "SingleInstance_SecondRejectedWhileHeld");

    first.ReleaseSingleInstanceMutex();
    ExpectTrue(second.AcquireSingleInstanceMutex(), "SingleInstance_SecondAcquiresAfterRelease");
    second.ReleaseSingleInstanceMutex();
}

} // namespace

int RunAppTests() {
    TestReduceCommand();
    TestLifecycleHelpers();
    TestSingleInstanceMutex();
    return gAppFailures;
}
