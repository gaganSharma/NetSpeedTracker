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
    ExpectEqInt(s96.width, 288, "Flyout_ScaledWidth96");
    ExpectEqInt(s96.height, 284, "Flyout_ScaledHeight96");

    const auto s144 = FlyoutMenu::ComputeScaledSize(144);
    ExpectEqInt(s144.width, 432, "Flyout_ScaledWidth144");
    ExpectEqInt(s144.height, 426, "Flyout_ScaledHeight144");

    const RECT workArea{0, 0, 1920, 1032};

    // 1. Bottom taskbar widget near right edge -> opens above widget and clamps inside right edge
    const RECT bottomWidget{1628, 1038, 1716, 1074};
    const POINT pBottom = FlyoutMenu::ComputeAnchorPosition(
        bottomWidget, workArea, s96.width, s96.height, 96);
    ExpectTrue(pBottom.y + s96.height <= workArea.bottom, "Flyout_AnchorBottomStaysAboveWorkBottom");
    ExpectTrue(pBottom.x + s96.width <= workArea.right - 8, "Flyout_AnchorBottomClampedRight");
    ExpectTrue(pBottom.x >= workArea.left + 8, "Flyout_AnchorBottomClampedLeft");

    // 2. Top taskbar widget -> opens below widget cleanly
    const RECT topWorkArea{0, 48, 1920, 1080};
    const RECT topWidget{1628, 6, 1716, 42};
    const POINT pTop = FlyoutMenu::ComputeAnchorPosition(
        topWidget, topWorkArea, s96.width, s96.height, 96);
    ExpectTrue(pTop.y >= topWorkArea.top + 8, "Flyout_AnchorTopOpensBelow");
    ExpectTrue(pTop.y + s96.height <= topWorkArea.bottom - 8, "Flyout_AnchorTopFitsWorkArea");
}

void TestFlyoutLayoutAndHitTest() {
    using netspeed::ui::FlyoutAction;
    using netspeed::ui::FlyoutMenu;

    const auto size   = FlyoutMenu::ComputeScaledSize(96);
    const auto layout = FlyoutMenu::ComputeLayout(size.width, size.height, 96);

    auto checkBtn = [&](const RECT& r, FlyoutAction expected, const char* name) {
        const POINT c = RectCenter(r);
        ExpectTrue(FlyoutMenu::HitTest(c.x, c.y, layout) == expected, name);
    };

    checkBtn(layout.modeDockedBtn, FlyoutAction::ModeDocked, "Flyout_HitTestModeDocked");
    checkBtn(layout.modeFloatingBtn, FlyoutAction::ModeFloating, "Flyout_HitTestModeFloating");
    checkBtn(layout.unitBytesBtn, FlyoutAction::UnitBytes, "Flyout_HitTestUnitBytes");
    checkBtn(layout.unitBitsBtn, FlyoutAction::UnitBits, "Flyout_HitTestUnitBits");
    checkBtn(layout.resetBtn, FlyoutAction::ResetStats, "Flyout_HitTestResetStats");
    checkBtn(layout.exitBtn, FlyoutAction::Exit, "Flyout_HitTestExit");

    // Header area is not an interactive button
    const POINT hdr = RectCenter(layout.headerRect);
    ExpectTrue(FlyoutMenu::HitTest(hdr.x, hdr.y, layout) == FlyoutAction::None,
               "Flyout_HitTestHeaderIsNone");
}

void TestFlyoutDibRendering() {
    using netspeed::cli::DashboardStats;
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
    vm.displayMode = DisplayMode::Docked;
    vm.speedUnit   = SpeedUnit::BytesPerSec;
    vm.theme       = SystemTheme::Dark;
    vm.dpiScale    = 96;
    vm.hovered     = FlyoutAction::ResetStats;

    FlyoutMenu flyout;
    ExpectTrue(flyout.PaintToDc(dc, size.width, size.height, vm), "Flyout_PaintToDcDarkSuccess");

    auto* pixels = static_cast<uint32_t*>(rawBits);
    auto  pixelAt = [&](int x, int y) -> COLORREF {
        const uint32_t bgra = pixels[y * size.width + x];
        return RGB((bgra >> 16) & 0xFF, (bgra >> 8) & 0xFF, bgra & 0xFF);
    };

    ExpectTrue(pixelAt(0, 0) == darkPal.windowBorder, "Flyout_PaintDrawsOuterBorder");
    ExpectTrue(pixelAt(2, 2) == darkPal.background, "Flyout_PaintDrawsDarkSurface");

    // Paint Light theme too to ensure clean theme switching
    vm.theme = SystemTheme::Light;
    ExpectTrue(flyout.PaintToDc(dc, size.width, size.height, vm), "Flyout_PaintToDcLightSuccess");
    ExpectTrue(pixelAt(2, 2) == lightPal.background, "Flyout_PaintDrawsLightSurface");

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
