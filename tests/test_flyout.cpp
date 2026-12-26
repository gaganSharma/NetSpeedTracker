#include "netspeed/ui/FlyoutMenu.h"

#include "netspeed/cli/DashboardStats.h"
#include "netspeed/todo/TodoStore.h"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int gFlyoutFailures = 0;

void ExpectTrue(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "[FAIL] " << name << ": expected true, got false\n";
        ++gFlyoutFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectEqInt(int actual, int expected, const char* name) {
    if (actual != expected) {
        std::cerr << "[FAIL] " << name << ": expected " << expected << ", got " << actual << "\n";
        ++gFlyoutFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

POINT RectCenter(const RECT& r) noexcept {
    return POINT{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
}

void TestFlyoutScalingAndAnchor() {
    using netspeed::ui::FlyoutMenu;

    const auto s96 = FlyoutMenu::ComputeScaledSize(96);
    ExpectEqInt(s96.width, 304, "Flyout_ScaledWidth96");
    ExpectEqInt(s96.height, 336, "Flyout_ScaledHeight96");

    const auto s144 = FlyoutMenu::ComputeScaledSize(144);
    ExpectEqInt(s144.width, 456, "Flyout_ScaledWidth144");
    ExpectEqInt(s144.height, 504, "Flyout_ScaledHeight144");

    const RECT workArea{0, 0, 1920, 1032};

    const RECT  bottomWidget{1628, 1038, 1716, 1074};
    const POINT pBottom =
        FlyoutMenu::ComputeAnchorPosition(bottomWidget, workArea, s96.width, s96.height, 96);
    ExpectTrue(pBottom.y + s96.height <= workArea.bottom, "Flyout_AnchorBottomStaysAboveWorkBottom");
    ExpectTrue(pBottom.x + s96.width <= workArea.right - 8, "Flyout_AnchorBottomClampedRight");
    ExpectTrue(pBottom.x >= workArea.left + 8, "Flyout_AnchorBottomClampedLeft");

    const RECT  topWorkArea{0, 48, 1920, 1080};
    const RECT  topWidget{1628, 6, 1716, 42};
    const POINT pTop =
        FlyoutMenu::ComputeAnchorPosition(topWidget, topWorkArea, s96.width, s96.height, 96);
    ExpectTrue(pTop.y >= topWorkArea.top + 8, "Flyout_AnchorTopOpensBelow");
    ExpectTrue(pTop.y + s96.height <= topWorkArea.bottom - 8, "Flyout_AnchorTopFitsWorkArea");

    // AppWindow positioning: unset coordinates center cleanly inside work area
    netspeed::ui::AppWindowBounds unsetBounds{};
    const RECT centered = FlyoutMenu::ComputeAppWindowRect(unsetBounds, workArea, 96);
    ExpectEqInt(centered.right - centered.left, 640, "AppWindow_CenteredDefaultWidth96");
    ExpectEqInt(centered.bottom - centered.top, 460, "AppWindow_CenteredDefaultHeight96");
    ExpectEqInt(centered.left, (1920 - 640) / 2, "AppWindow_CenteredX");
    ExpectEqInt(centered.top, (1032 - 460) / 2, "AppWindow_CenteredY");

    // AppWindow positioning: off-screen saved coords clamp into work area & enforce min size
    netspeed::ui::AppWindowBounds offscreen{3500, -400, 120, 100};
    const RECT clamped = FlyoutMenu::ComputeAppWindowRect(offscreen, workArea, 96);
    ExpectEqInt(clamped.right - clamped.left, 480, "AppWindow_EnforcesMinWidth96");
    ExpectEqInt(clamped.bottom - clamped.top, 410, "AppWindow_EnforcesMinHeight96");
    ExpectTrue(clamped.right <= workArea.right && clamped.left >= workArea.left,
               "AppWindow_ClampsOffscreenX");
    ExpectTrue(clamped.top >= workArea.top && clamped.bottom <= workArea.bottom,
               "AppWindow_ClampsOffscreenY");
}

void TestFlyoutLayoutAndHitTest() {
    using netspeed::model::DashboardTab;
    using netspeed::todo::TodoItem;
    using netspeed::ui::FlyoutAction;
    using netspeed::ui::FlyoutMenu;

    const auto size      = FlyoutMenu::ComputeScaledSize(96);
    const auto netLayout = FlyoutMenu::ComputeLayout(size.width, size.height, 96, false);

    auto checkNetBtn = [&](const RECT& r, FlyoutAction expected, const char* name) {
        const POINT c = RectCenter(r);
        ExpectTrue(FlyoutMenu::HitTest(c.x, c.y, DashboardTab::Network, false, netLayout).action ==
                       expected,
                   name);
    };

    checkNetBtn(netLayout.modeSwitchBtn,
                FlyoutAction::ToggleDashboardMode,
                "Flyout_HitTestModeSwitchNetwork");
    checkNetBtn(netLayout.tabNetworkBtn, FlyoutAction::SelectTabNetwork, "Flyout_HitTestTabNetwork");
    checkNetBtn(netLayout.tabTodoBtn, FlyoutAction::SelectTabTodo, "Flyout_HitTestTabTodo");
    checkNetBtn(netLayout.tabSettingsBtn, FlyoutAction::SelectTabSettings, "Flyout_HitTestTabSettings");
    checkNetBtn(netLayout.modeDockedBtn, FlyoutAction::ModeDocked, "Flyout_HitTestModeDocked");
    checkNetBtn(netLayout.modeFloatingBtn, FlyoutAction::ModeFloating, "Flyout_HitTestModeFloating");
    checkNetBtn(netLayout.unitBytesBtn, FlyoutAction::UnitBytes, "Flyout_HitTestUnitBytes");
    checkNetBtn(netLayout.unitBitsBtn, FlyoutAction::UnitBits, "Flyout_HitTestUnitBits");
    checkNetBtn(netLayout.resetBtn, FlyoutAction::ResetStats, "Flyout_HitTestResetStats");
    checkNetBtn(netLayout.exitBtn, FlyoutAction::Exit, "Flyout_HitTestExit");

    const POINT hdr = RectCenter(netLayout.headerRect);
    ExpectTrue(FlyoutMenu::HitTest(hdr.x, hdr.y, DashboardTab::Network, false, netLayout).action ==
                   FlyoutAction::None,
               "Flyout_HitTestHeaderIsNone");

    // To-Do tab hit testing (including Add+, Accept checkmark, checkbox toggle, and delete)
    const auto todoLayout = FlyoutMenu::ComputeLayout(size.width, size.height, 96, true);
    const std::vector<TodoItem> items = {
        TodoItem{42, L"Ship To-Do dashboard", false},
        TodoItem{41, L"Write unit tests", true},
    };
    const auto rows = FlyoutMenu::ComputeTodoRows(todoLayout.todoListRect, items, 0, 96);
    ExpectEqInt(static_cast<int>(rows.size()), 2, "Flyout_TodoRowsCount");

    const POINT addPt = RectCenter(todoLayout.todoAddBtn);
    ExpectTrue(FlyoutMenu::HitTest(addPt.x, addPt.y, DashboardTab::Todo, true, todoLayout, rows)
                       .action == FlyoutAction::TodoStartAdd,
               "Flyout_HitTestTodoAddBtn");

    const POINT okPt = RectCenter(todoLayout.todoAcceptBtn);
    ExpectTrue(FlyoutMenu::HitTest(okPt.x, okPt.y, DashboardTab::Todo, true, todoLayout, rows)
                       .action == FlyoutAction::TodoAcceptInput,
               "Flyout_HitTestTodoAcceptBtn");

    const POINT chkPt = RectCenter(rows[0].checkRect);
    const auto  chkHit =
        FlyoutMenu::HitTest(chkPt.x, chkPt.y, DashboardTab::Todo, true, todoLayout, rows);
    ExpectTrue(chkHit.action == FlyoutAction::TodoToggleItem && chkHit.itemId == 42,
               "Flyout_HitTestTodoToggleCheckbox");

    const POINT delPt = RectCenter(rows[1].deleteBtn);
    const auto  delHit =
        FlyoutMenu::HitTest(delPt.x, delPt.y, DashboardTab::Todo, true, todoLayout, rows);
    ExpectTrue(delHit.action == FlyoutAction::TodoDeleteItem && delHit.itemId == 41,
               "Flyout_HitTestTodoDeleteBtn");

    const POINT switchTodoPt = RectCenter(todoLayout.modeSwitchBtn);
    ExpectTrue(FlyoutMenu::HitTest(
                   switchTodoPt.x, switchTodoPt.y, DashboardTab::Todo, true, todoLayout, rows)
                       .action == FlyoutAction::ToggleDashboardMode,
               "Flyout_HitTestModeSwitchTodo");

    // AppWindow Sidebar layout: Network tab omits options already in Settings; Settings pinned at bottom
    const auto appNetOpen = FlyoutMenu::ComputeLayout(
        640, 460, 96, false, netspeed::model::DashboardMode::AppWindow, DashboardTab::Network, true);
    const int compactGraphH = netLayout.graphCard.bottom - netLayout.graphCard.top;
    const int appGraphH     = appNetOpen.graphCard.bottom - appNetOpen.graphCard.top;
    ExpectTrue(appGraphH > compactGraphH + 100, "AppWindow_GraphCardExpandsVertically");
    ExpectTrue(appNetOpen.sidebarRect.right < appNetOpen.contentRect.left,
               "AppWindow_SidebarContentDisjoint");
    ExpectTrue(appNetOpen.tabNetworkBtn.right <= appNetOpen.sidebarRect.right &&
                   appNetOpen.tabTodoBtn.right <= appNetOpen.sidebarRect.right &&
                   appNetOpen.tabSettingsBtn.right <= appNetOpen.sidebarRect.right &&
                   appNetOpen.modeSwitchBtn.right <= appNetOpen.sidebarRect.right &&
                   appNetOpen.exitBtn.right <= appNetOpen.sidebarRect.right,
               "AppWindow_AllMenuButtonsInsideSidebar");
    ExpectTrue(appNetOpen.tabSettingsBtn.top > appNetOpen.tabTodoBtn.bottom &&
                   appNetOpen.tabSettingsBtn.bottom < appNetOpen.modeSwitchBtn.top &&
                   appNetOpen.modeSwitchBtn.bottom < appNetOpen.exitBtn.top,
               "AppWindow_SettingsPinnedAtBottomAboveFlyoutAndExit");
    ExpectTrue(appNetOpen.optionsToggleBtn.right == appNetOpen.optionsToggleBtn.left &&
                   appNetOpen.modeDockedBtn.right == appNetOpen.modeDockedBtn.left &&
                   appNetOpen.unitBytesBtn.right == appNetOpen.unitBytesBtn.left &&
                   appNetOpen.resetBtn.right == appNetOpen.resetBtn.left,
               "AppWindow_NetworkSidebarOmitsSettingsOptions");

    // AppWindow Sidebar layout: To-Do tab expanded vs. collapsed accordion
    const auto appTodoOpen = FlyoutMenu::ComputeLayout(
        640, 460, 96, true, netspeed::model::DashboardMode::AppWindow, DashboardTab::Todo, true);
    ExpectTrue(appTodoOpen.todoAddBtn.right <= appTodoOpen.sidebarRect.right &&
                   appTodoOpen.todoClearBtn.right <= appTodoOpen.sidebarRect.right &&
                   appTodoOpen.todoClearBtn.bottom < appTodoOpen.tabSettingsBtn.top,
               "AppWindow_TodoOptionsInsideSidebarAboveBottomGroup");
    ExpectTrue(appTodoOpen.todoListRect.left >= appTodoOpen.contentRect.left &&
                   appTodoOpen.todoListRect.bottom <= 460,
               "AppWindow_TodoListFillsMainPane");
    const POINT accTodoPt = RectCenter(appTodoOpen.optionsToggleBtn);
    ExpectTrue(FlyoutMenu::HitTest(accTodoPt.x, accTodoPt.y, DashboardTab::Todo, true, appTodoOpen)
                       .action == FlyoutAction::ToggleOptionsSection,
               "AppWindow_HitTestTodoOptionsToggle");
    const POINT addSidePt = RectCenter(appTodoOpen.todoAddBtn);
    ExpectTrue(FlyoutMenu::HitTest(addSidePt.x, addSidePt.y, DashboardTab::Todo, true, appTodoOpen)
                       .action == FlyoutAction::TodoStartAdd,
               "AppWindow_HitTestSidebarTodoAddExpanded");

    const auto appTodoClosed = FlyoutMenu::ComputeLayout(
        640, 460, 96, false, netspeed::model::DashboardMode::AppWindow, DashboardTab::Todo, false);
    ExpectTrue(appTodoClosed.todoAddBtn.right == appTodoClosed.todoAddBtn.left &&
                   appTodoClosed.todoClearBtn.right == appTodoClosed.todoClearBtn.left,
               "AppWindow_CollapsedTodoOptionsEmpty");
    ExpectTrue(FlyoutMenu::HitTest(addSidePt.x, addSidePt.y, DashboardTab::Todo, false, appTodoClosed)
                       .action == FlyoutAction::None,
               "AppWindow_CollapsedTodoOptionsNotClickable");
    // Direct To-Do input box & accept button are ALWAYS visible on top in AppWindow mode (even addingTodo=false)
    ExpectTrue(appTodoClosed.todoInputBox.right > appTodoClosed.todoInputBox.left &&
                   appTodoClosed.todoInputBox.bottom < appTodoClosed.todoListRect.top,
               "AppWindow_DirectTodoInputAlwaysVisibleOnTop");
    const POINT appAcceptPt = RectCenter(appTodoClosed.todoAcceptBtn);
    ExpectTrue(FlyoutMenu::HitTest(appAcceptPt.x, appAcceptPt.y, DashboardTab::Todo, false, appTodoClosed)
                       .action == FlyoutAction::TodoAcceptInput,
               "AppWindow_DirectTodoAcceptHitTestWithoutAddingFlag");

    // Settings tab hit testing (AppWindow sidebar + cards, and compact Flyout)
    const auto appSettings = FlyoutMenu::ComputeLayout(
        640, 460, 96, false, netspeed::model::DashboardMode::AppWindow, DashboardTab::Settings, true);
    ExpectTrue(appSettings.tabSettingsBtn.right <= appSettings.sidebarRect.right,
               "AppWindow_TabSettingsInsideSidebar");
    ExpectTrue(appSettings.settingsVisCard.left >= appSettings.contentRect.left &&
                   appSettings.visDownBtn.left >= appSettings.contentRect.left,
               "AppWindow_SettingsCardsInsideMainPane");
    auto checkSettingsHit = [&](const RECT& r, FlyoutAction expected, const char* name) {
        const POINT c = RectCenter(r);
        ExpectTrue(FlyoutMenu::HitTest(c.x, c.y, DashboardTab::Settings, false, appSettings).action ==
                       expected,
                   name);
    };
    checkSettingsHit(appSettings.modeFloatingBtn, FlyoutAction::ModeFloating, "Settings_HitTestFloating");
    checkSettingsHit(appSettings.unitBitsBtn, FlyoutAction::UnitBits, "Settings_HitTestBits");
    checkSettingsHit(appSettings.visBothBtn, FlyoutAction::VisBoth, "Settings_HitTestVisBoth");
    checkSettingsHit(appSettings.visDownBtn, FlyoutAction::VisDownloadOnly, "Settings_HitTestVisDown");
    checkSettingsHit(appSettings.visUpBtn, FlyoutAction::VisUploadOnly, "Settings_HitTestVisUp");
    checkSettingsHit(appSettings.resetBtn, FlyoutAction::ResetStats, "Settings_HitTestClearStats");

    const auto flyoutSettings = FlyoutMenu::ComputeLayout(
        size.width, size.height, 96, false, netspeed::model::DashboardMode::Flyout, DashboardTab::Settings, true);
    const POINT flyVisPt = RectCenter(flyoutSettings.visUpBtn);
    ExpectTrue(FlyoutMenu::HitTest(flyVisPt.x, flyVisPt.y, DashboardTab::Settings, false, flyoutSettings)
                       .action == FlyoutAction::VisUploadOnly,
               "Flyout_SettingsHitTestVisUp");
}

void TestFlyoutDibRendering() {
    using netspeed::cli::DashboardStats;
    using netspeed::model::DashboardTab;
    using netspeed::model::DisplayMode;
    using netspeed::model::SpeedUnit;
    using netspeed::model::SystemTheme;
    using netspeed::model::TelemetrySnapshot;
    using netspeed::todo::TodoItem;
    using netspeed::ui::FlyoutAction;
    using netspeed::ui::FlyoutMenu;
    using netspeed::ui::FlyoutViewModel;

    const auto darkPal  = FlyoutMenu::GetPaletteForTheme(SystemTheme::Dark);
    const auto lightPal = FlyoutMenu::GetPaletteForTheme(SystemTheme::Light);
    ExpectTrue(darkPal.background != lightPal.background, "Flyout_DistinctLightDarkBackgrounds");

    DashboardStats stats(60);
    for (int i = 0; i < 10; ++i) {
        TelemetrySnapshot snap{};
        snap.isValidDelta = true;
        snap.downloadBps  = static_cast<double>((i + 1) * 200'000);
        snap.uploadBps    = static_cast<double>((i + 1) * 50'000);
        stats.Record(snap, 1.0);
    }

    const std::vector<TodoItem> todos = {
        TodoItem{2, L"Verify long task wrapping across multiple words inside the checklist", false},
        TodoItem{1, L"Completed item with strikethrough", true},
    };

    const auto size = FlyoutMenu::ComputeScaledSize(96);

    HDC dc = CreateCompatibleDC(nullptr);
    ExpectTrue(dc != nullptr, "Flyout_CreateMemoryDc");
    if (dc == nullptr) {
        return;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = size.width;
    bmi.bmiHeader.biHeight      = -size.height;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void*   rawBits = nullptr;
    HBITMAP bmp     = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &rawBits, nullptr, 0);
    ExpectTrue(bmp != nullptr && rawBits != nullptr, "Flyout_CreateDibSection");
    if (bmp == nullptr || rawBits == nullptr) {
        DeleteDC(dc);
        return;
    }

    HGDIOBJ oldBmp = SelectObject(dc, bmp);

    FlyoutViewModel vm{};
    vm.stats       = &stats;
    vm.todos       = &todos;
    vm.activeTab   = DashboardTab::Network;
    vm.displayMode = DisplayMode::Docked;
    vm.speedUnit   = SpeedUnit::BytesPerSec;
    vm.theme       = SystemTheme::Dark;
    vm.dpiScale    = 96;
    vm.hovered     = {FlyoutAction::ResetStats, 0};

    FlyoutMenu flyout;
    ExpectTrue(flyout.PaintToDc(dc, size.width, size.height, vm), "Flyout_PaintToDcDarkNetwork");

    auto* pixels  = static_cast<uint32_t*>(rawBits);
    auto  pixelAt = [&](int x, int y) -> COLORREF {
        const uint32_t bgra = pixels[y * size.width + x];
        return RGB((bgra >> 16) & 0xFF, (bgra >> 8) & 0xFF, bgra & 0xFF);
    };

    ExpectTrue(pixelAt(0, 0) == darkPal.windowBorder, "Flyout_PaintDrawsOuterBorder");
    ExpectTrue(pixelAt(2, 2) == darkPal.background, "Flyout_PaintDrawsDarkSurface");

    // Paint To-Do tab (with Add+ input row open) in Light theme
    vm.activeTab  = DashboardTab::Todo;
    vm.addingTodo = true;
    vm.theme      = SystemTheme::Light;
    ExpectTrue(flyout.PaintToDc(dc, size.width, size.height, vm), "Flyout_PaintToDcLightTodo");
    ExpectTrue(pixelAt(2, 2) == lightPal.background, "Flyout_PaintDrawsLightSurface");

    // Paint AppWindow mode with sidebar (sidebarBackground on left, background on right, no border)
    vm.dashboardMode   = netspeed::model::DashboardMode::AppWindow;
    vm.activeTab       = DashboardTab::Network;
    vm.addingTodo      = false;
    vm.optionsExpanded = true;
    vm.theme           = SystemTheme::Dark;
    ExpectTrue(flyout.PaintToDc(dc, size.width, size.height, vm), "AppWindow_PaintToDcDarkNetwork");
    ExpectTrue(pixelAt(0, 0) == darkPal.sidebarBackground, "AppWindow_DrawsDarkSidebarSurface");
    ExpectTrue(pixelAt(size.width - 2, 2) == darkPal.background, "AppWindow_DrawsDarkMainSurface");

    vm.activeTab       = DashboardTab::Todo;
    vm.optionsExpanded = false;
    vm.theme           = SystemTheme::Light;
    ExpectTrue(flyout.PaintToDc(dc, size.width, size.height, vm), "AppWindow_PaintToDcLightTodoCollapsed");
    ExpectTrue(pixelAt(0, 0) == lightPal.sidebarBackground, "AppWindow_DrawsLightSidebarSurface");

    vm.activeTab       = DashboardTab::Settings;
    vm.speedVisibility = netspeed::model::SpeedVisibility::DownloadOnly;
    vm.theme           = SystemTheme::Dark;
    ExpectTrue(flyout.PaintToDc(dc, size.width, size.height, vm), "AppWindow_PaintToDcDarkSettings");

    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(dc);
}

} // namespace

int RunFlyoutTests() {
    TestFlyoutScalingAndAnchor();
    TestFlyoutLayoutAndHitTest();
    TestFlyoutDibRendering();
    return gFlyoutFailures;
}
