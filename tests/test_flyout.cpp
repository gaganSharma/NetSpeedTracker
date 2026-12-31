#include "netspeed/ui/FlyoutMenu.h"

#include "netspeed/cli/DashboardStats.h"

#include <cstdint>
#include <iostream>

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
    ExpectEqInt(s96.height, 312, "Flyout_ScaledHeight96");

    const auto s144 = FlyoutMenu::ComputeScaledSize(144);
    ExpectEqInt(s144.width, 456, "Flyout_ScaledWidth144");
    ExpectEqInt(s144.height, 468, "Flyout_ScaledHeight144");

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

    netspeed::ui::AppWindowBounds unsetBounds{};
    const RECT centered = FlyoutMenu::ComputeAppWindowRect(unsetBounds, workArea, 96);
    ExpectEqInt(centered.right - centered.left, 700, "AppWindow_CenteredDefaultWidth96");
    ExpectEqInt(centered.bottom - centered.top, 540, "AppWindow_CenteredDefaultHeight96");
    ExpectEqInt(centered.left, (1920 - 700) / 2, "AppWindow_CenteredX");
    ExpectEqInt(centered.top, (1032 - 540) / 2, "AppWindow_CenteredY");

    netspeed::ui::AppWindowBounds offscreen{3500, -400, 120, 100};
    const RECT clamped = FlyoutMenu::ComputeAppWindowRect(offscreen, workArea, 96);
    ExpectEqInt(clamped.right - clamped.left, 520, "AppWindow_EnforcesMinWidth96");
    ExpectEqInt(clamped.bottom - clamped.top, 440, "AppWindow_EnforcesMinHeight96");
    ExpectTrue(clamped.right <= workArea.right && clamped.left >= workArea.left,
               "AppWindow_ClampsOffscreenX");
    ExpectTrue(clamped.top >= workArea.top && clamped.bottom <= workArea.bottom,
               "AppWindow_ClampsOffscreenY");
}

void TestFlyoutLayoutAndHitTest() {
    using netspeed::model::DashboardTab;
    using netspeed::ui::FlyoutAction;
    using netspeed::ui::FlyoutMenu;

    const auto size      = FlyoutMenu::ComputeScaledSize(96);
    const auto netLayout = FlyoutMenu::ComputeLayout(size.width, size.height, 96);

    const POINT swPt = RectCenter(netLayout.modeSwitchBtn);
    ExpectTrue(FlyoutMenu::HitTest(swPt.x, swPt.y, DashboardTab::Network, netLayout).action ==
                   FlyoutAction::ToggleDashboardMode,
               "Flyout_HitTestModeSwitchNetwork");

    // Compact Flyout is a pure single-view Network popup (no tabs, Exit, Activity card, or extra controls)
    ExpectTrue(netLayout.tabNetworkBtn.right == netLayout.tabNetworkBtn.left &&
                   netLayout.tabSettingsBtn.right == netLayout.tabSettingsBtn.left &&
                   netLayout.exitBtn.right == netLayout.exitBtn.left &&
                   netLayout.activityCard.right == netLayout.activityCard.left &&
                   netLayout.modeDockedBtn.right == netLayout.modeDockedBtn.left &&
                   netLayout.resetBtn.right == netLayout.resetBtn.left,
               "Flyout_SingleViewPureNetworkPopup");

    const POINT hdr = RectCenter(netLayout.headerRect);
    ExpectTrue(FlyoutMenu::HitTest(hdr.x, hdr.y, DashboardTab::Network, netLayout).action ==
                   FlyoutAction::None,
               "Flyout_HitTestHeaderIsNone");

    // AppWindow Sidebar layout: Network tab splits graph + live Network Activity card; Settings pinned at bottom
    const auto appNet = FlyoutMenu::ComputeLayout(
        700, 540, 96, netspeed::model::DashboardMode::AppWindow, DashboardTab::Network);
    ExpectTrue(appNet.graphCard.bottom < appNet.activityCard.top &&
                   appNet.activityCard.bottom <= 540 &&
                   appNet.activityCard.left >= appNet.contentRect.left,
               "AppWindow_GraphAndActivityCardPartitionMainPane");

    auto checkActBtn = [&](const RECT& r, FlyoutAction expected, const char* name) {
        const POINT c = RectCenter(r);
        ExpectTrue(FlyoutMenu::HitTest(c.x, c.y, DashboardTab::Network, appNet).action == expected,
                   name);
    };
    // Default FlyoutViewModel uses Prioritized Browser Domains view + BrowserDomains filter
    netspeed::ui::FlyoutViewModel defaultVm{};
    ExpectTrue(defaultVm.activityView == netspeed::model::ActivityViewMode::Domains,
               "Flyout_DefaultActivityViewIsDomains");
    ExpectTrue(defaultVm.activityFilter == netspeed::model::ActivityFilter::BrowserDomains,
               "Flyout_DefaultActivityFilterIsBrowserDomains");

    checkActBtn(appNet.activityViewDomBtn, FlyoutAction::ActivityViewDomains, "AppWindow_HitTestActivityDomains");
    checkActBtn(appNet.activityViewAppBtn, FlyoutAction::ActivityViewByApp, "AppWindow_HitTestActivityByApp");
    checkActBtn(appNet.activityViewConnsBtn, FlyoutAction::ActivityViewConnections, "AppWindow_HitTestActivityConns");
    checkActBtn(appNet.activityFilterWebBtn, FlyoutAction::ActivityFilterBrowsers, "AppWindow_HitTestActivityFilterBrowsers");
    checkActBtn(appNet.activityFilterAllBtn, FlyoutAction::ActivityFilterAll, "AppWindow_HitTestActivityFilterAll");
    checkActBtn(appNet.activityFilterAppsBtn, FlyoutAction::ActivityFilterApps, "AppWindow_HitTestActivityFilterApps");
    checkActBtn(appNet.activityFilterBgBtn, FlyoutAction::ActivityFilterBackground, "AppWindow_HitTestActivityFilterBg");

    ExpectTrue(appNet.sidebarRect.right < appNet.contentRect.left,
               "AppWindow_SidebarContentDisjoint");
    ExpectTrue(appNet.tabNetworkBtn.right <= appNet.sidebarRect.right &&
                   appNet.tabSettingsBtn.right <= appNet.sidebarRect.right &&
                   appNet.modeSwitchBtn.right <= appNet.sidebarRect.right &&
                   appNet.exitBtn.right <= appNet.sidebarRect.right,
               "AppWindow_AllMenuButtonsInsideSidebar");
    ExpectTrue(appNet.tabSettingsBtn.top > appNet.tabNetworkBtn.bottom &&
                   appNet.tabSettingsBtn.bottom < appNet.modeSwitchBtn.top &&
                   appNet.modeSwitchBtn.bottom < appNet.exitBtn.top,
               "AppWindow_SettingsPinnedAtBottomAboveFlyoutAndExit");

    // Settings tab hit testing
    const auto appSettings = FlyoutMenu::ComputeLayout(
        640, 460, 96, netspeed::model::DashboardMode::AppWindow, DashboardTab::Settings);
    ExpectTrue(appSettings.settingsVisCard.left >= appSettings.contentRect.left &&
                   appSettings.visDownBtn.left >= appSettings.contentRect.left,
               "AppWindow_SettingsCardsInsideMainPane");
    auto checkSettingsHit = [&](const RECT& r, FlyoutAction expected, const char* name) {
        const POINT c = RectCenter(r);
        ExpectTrue(FlyoutMenu::HitTest(c.x, c.y, DashboardTab::Settings, appSettings).action ==
                       expected,
                   name);
    };
    checkSettingsHit(appSettings.tabNetworkBtn, FlyoutAction::SelectTabNetwork, "AppWindow_HitTestTabNetwork");
    checkSettingsHit(appSettings.tabSettingsBtn, FlyoutAction::SelectTabSettings, "AppWindow_HitTestTabSettings");
    checkSettingsHit(appSettings.exitBtn, FlyoutAction::Exit, "AppWindow_HitTestExit");
    checkSettingsHit(appSettings.modeFloatingBtn, FlyoutAction::ModeFloating, "Settings_HitTestFloating");
    checkSettingsHit(appSettings.unitBitsBtn, FlyoutAction::UnitBits, "Settings_HitTestBits");
    checkSettingsHit(appSettings.visBothBtn, FlyoutAction::VisBoth, "Settings_HitTestVisBoth");
    checkSettingsHit(appSettings.visDownBtn, FlyoutAction::VisDownloadOnly, "Settings_HitTestVisDown");
    checkSettingsHit(appSettings.visUpBtn, FlyoutAction::VisUploadOnly, "Settings_HitTestVisUp");
    checkSettingsHit(appSettings.resetBtn, FlyoutAction::ResetStats, "Settings_HitTestClearStats");
    checkSettingsHit(appSettings.clearHostCacheBtn,
                     FlyoutAction::ClearHostCache,
                     "Settings_HitTestClearIpCache");
}

void TestFlyoutDibRendering() {
    using netspeed::cli::DashboardStats;
    using netspeed::model::DashboardTab;
    using netspeed::model::DisplayMode;
    using netspeed::model::SpeedUnit;
    using netspeed::model::SystemTheme;
    using netspeed::model::TelemetrySnapshot;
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
    vm.activeTab   = DashboardTab::Network;
    vm.displayMode = DisplayMode::Docked;
    vm.speedUnit   = SpeedUnit::BytesPerSec;
    vm.theme       = SystemTheme::Dark;
    vm.dpiScale    = 96;
    vm.hovered     = {FlyoutAction::ToggleDashboardMode};

    FlyoutMenu flyout;
    ExpectTrue(flyout.PaintToDc(dc, size.width, size.height, vm), "Flyout_PaintToDcDarkNetwork");

    auto* pixels  = static_cast<uint32_t*>(rawBits);
    auto  pixelAt = [&](int x, int y) -> COLORREF {
        const uint32_t bgra = pixels[y * size.width + x];
        return RGB((bgra >> 16) & 0xFF, (bgra >> 8) & 0xFF, bgra & 0xFF);
    };

    ExpectTrue(pixelAt(0, 0) == darkPal.windowBorder, "Flyout_PaintDrawsOuterBorder");
    ExpectTrue(pixelAt(2, 2) == darkPal.background, "Flyout_PaintDrawsDarkSurface");

    vm.theme = SystemTheme::Light;
    ExpectTrue(flyout.PaintToDc(dc, size.width, size.height, vm), "Flyout_PaintToDcLightNetwork");
    ExpectTrue(pixelAt(2, 2) == lightPal.background, "Flyout_PaintDrawsLightSurface");

    netspeed::model::NetworkActivitySnapshot mockAct{};
    mockAct.connections.push_back(netspeed::model::ConnectionEntry{
        101,
        L"chrome.exe",
        netspeed::model::ProcessCategory::Browser,
        netspeed::model::NetworkProtocol::Tcp,
        netspeed::model::NetworkDirection::Outbound,
        L"142.250.193.78",
        L"youtube.com",
        51234,
        443,
        0.0,
        0.0,
        true,
        true,
        3});
    mockAct.connections.push_back(netspeed::model::ConnectionEntry{
        101,
        L"msedge.exe",
        netspeed::model::ProcessCategory::Browser,
        netspeed::model::NetworkProtocol::Tcp,
        netspeed::model::NetworkDirection::Outbound,
        L"104.18.32.7",
        L"104.18.32.7 (Cloudflare CDN)",
        51235,
        443,
        0.0,
        0.0,
        false,
        false,
        0});

    vm.activity       = &mockAct;
    vm.dashboardMode  = netspeed::model::DashboardMode::AppWindow;
    vm.activeTab      = DashboardTab::Network;
    vm.activityView   = netspeed::model::ActivityViewMode::Domains;
    vm.activityFilter = netspeed::model::ActivityFilter::BrowserDomains;
    vm.theme          = SystemTheme::Dark;
    ExpectTrue(flyout.PaintToDc(dc, size.width, size.height, vm), "AppWindow_PaintToDcDarkDomainsDefault");
    ExpectTrue(pixelAt(0, 0) == darkPal.sidebarBackground, "AppWindow_DrawsDarkSidebarSurface");
    ExpectTrue(pixelAt(size.width - 2, 2) == darkPal.background, "AppWindow_DrawsDarkMainSurface");

    vm.activityView = netspeed::model::ActivityViewMode::ByApp;
    ExpectTrue(flyout.PaintToDc(dc, size.width, size.height, vm), "AppWindow_PaintToDcDarkNetwork");

    vm.activityView = netspeed::model::ActivityViewMode::Connections;
    ExpectTrue(flyout.PaintToDc(dc, size.width, size.height, vm), "AppWindow_PaintToDcConnectionsView");

    vm.activeTab       = DashboardTab::Settings;
    vm.speedVisibility = netspeed::model::SpeedVisibility::DownloadOnly;
    vm.theme           = SystemTheme::Light;
    ExpectTrue(flyout.PaintToDc(dc, size.width, size.height, vm), "AppWindow_PaintToDcLightSettings");
    ExpectTrue(pixelAt(0, 0) == lightPal.sidebarBackground, "AppWindow_DrawsLightSidebarSurface");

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
