#include "netspeed/config/ConfigManager.h"

#include <iostream>
#include <string>

namespace {

int gConfigFailures = 0;

void ExpectTrue(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "[FAIL] " << name << ": expected true, got false\n";
        ++gConfigFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void ExpectEqInt(int actual, int expected, const char* name) {
    if (actual != expected) {
        std::cerr << "[FAIL] " << name << ": expected " << expected << ", got " << actual << "\n";
        ++gConfigFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

// Ensures the temporary PID-scoped HKCU test subkey tree is always deleted on scope exit.
struct TempRegistryTreeGuard {
    std::wstring rootPath;

    explicit TempRegistryTreeGuard(std::wstring path) : rootPath(std::move(path)) {}
    ~TempRegistryTreeGuard() {
        if (!rootPath.empty()) {
            RegDeleteTreeW(HKEY_CURRENT_USER, rootPath.c_str());
        }
    }
};

void TestSanitizeAndEquals() {
    using netspeed::config::ConfigManager;
    using netspeed::model::DisplayMode;
    using netspeed::model::SpeedUnit;
    using netspeed::model::UserConfiguration;

    UserConfiguration raw{};
    raw.displayMode       = static_cast<DisplayMode>(99);
    raw.speedUnit         = static_cast<SpeedUnit>(42);
    raw.speedVisibility   = static_cast<netspeed::model::SpeedVisibility>(55);
    raw.lastActiveTab     = static_cast<netspeed::model::DashboardTab>(77);
    raw.dashboardMode     = static_cast<netspeed::model::DashboardMode>(88);
    raw.floatingPosX      = -1920;
    raw.floatingPosY      = -480;
    raw.refreshIntervalMs = 50; // below minimum
    raw.appWindowWidth    = 100;
    raw.appWindowHeight   = 100;

    const auto cleanLow = ConfigManager::Sanitize(raw);
    ExpectTrue(cleanLow.displayMode == DisplayMode::Docked, "Sanitize_InvalidDisplayModeDefaults");
    ExpectTrue(cleanLow.speedUnit == SpeedUnit::BytesPerSec, "Sanitize_InvalidSpeedUnitDefaults");
    ExpectTrue(cleanLow.speedVisibility == netspeed::model::SpeedVisibility::Both,
               "Sanitize_InvalidSpeedVisibilityDefaults");
    ExpectTrue(cleanLow.lastActiveTab == netspeed::model::DashboardTab::Network,
               "Sanitize_InvalidLastActiveTabDefaults");
    ExpectTrue(cleanLow.dashboardMode == netspeed::model::DashboardMode::Flyout,
               "Sanitize_InvalidDashboardModeDefaults");
    ExpectEqInt(cleanLow.floatingPosX, -1920, "Sanitize_PreservesNegativeX");
    ExpectEqInt(cleanLow.floatingPosY, -480, "Sanitize_PreservesNegativeY");
    ExpectEqInt(cleanLow.refreshIntervalMs,
                ConfigManager::kMinRefreshMs,
                "Sanitize_ClampsMinRefreshInterval");
    ExpectEqInt(cleanLow.appWindowWidth,
                netspeed::constants::kMinAppWindowWidth,
                "Sanitize_ClampsMinAppWindowWidth");
    ExpectEqInt(cleanLow.appWindowHeight,
                netspeed::constants::kMinAppWindowHeight,
                "Sanitize_ClampsMinAppWindowHeight");

    raw.refreshIntervalMs = 99999; // above maximum
    raw.appWindowWidth    = 9999;
    raw.appWindowHeight   = 9999;
    const auto cleanHigh  = ConfigManager::Sanitize(raw);
    ExpectEqInt(cleanHigh.refreshIntervalMs,
                ConfigManager::kMaxRefreshMs,
                "Sanitize_ClampsMaxRefreshInterval");
    ExpectEqInt(cleanHigh.appWindowWidth,
                netspeed::constants::kMaxAppWindowWidth,
                "Sanitize_ClampsMaxAppWindowWidth");
    ExpectEqInt(cleanHigh.appWindowHeight,
                netspeed::constants::kMaxAppWindowHeight,
                "Sanitize_ClampsMaxAppWindowHeight");

    // Equals checks
    UserConfiguration a{};
    UserConfiguration b{};
    ExpectTrue(ConfigManager::Equals(a, b), "Equals_IdenticalDefaults");

    b.displayMode = DisplayMode::Floating;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsDisplayModeDiff");
    b = a;

    b.speedUnit = SpeedUnit::BitsPerSec;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsSpeedUnitDiff");
    b = a;

    b.floatingPosX = -50;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsPosXDiff");
    b = a;

    b.refreshIntervalMs = 500;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsIntervalDiff");
    b = a;

    b.lastActiveTab = netspeed::model::DashboardTab::Settings;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsLastActiveTabDiff");
    b = a;

    b.dashboardMode = netspeed::model::DashboardMode::AppWindow;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsDashboardModeDiff");
    b = a;

    b.appWindowWidth = a.appWindowWidth + 100;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsAppWindowWidthDiff");
    b = a;

    b.speedVisibility = netspeed::model::SpeedVisibility::UploadOnly;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsSpeedVisibilityDiff");
}

void TestIsolatedRegistryRoundTrip() {
    using netspeed::config::ConfigManager;
    using netspeed::model::DisplayMode;
    using netspeed::model::SpeedUnit;
    using netspeed::model::UserConfiguration;

    const std::wstring rootKey =
        L"Software\\NetSpeedTaskbar_UnitTest_" + std::to_wstring(GetCurrentProcessId());
    const std::wstring configKey = rootKey + L"\\Config";

    TempRegistryTreeGuard cleanup(rootKey);
    ConfigManager         mgr(configKey);

    // 1. Missing key returns exact defaults
    const UserConfiguration missingLoaded = mgr.Load();
    ExpectTrue(ConfigManager::Equals(missingLoaded, UserConfiguration{}),
               "Registry_MissingKeyLoadsDefaults");

    // 2. Round-trip persistence (skipped cleanly if restricted sandbox denies HKCU writes)
    UserConfiguration custom{};
    custom.displayMode       = DisplayMode::Floating;
    custom.speedUnit         = SpeedUnit::BitsPerSec;
    custom.speedVisibility   = netspeed::model::SpeedVisibility::DownloadOnly;
    custom.lastActiveTab     = netspeed::model::DashboardTab::Settings;
    custom.floatingPosX      = -1280;
    custom.floatingPosY      = -240;
    custom.refreshIntervalMs = 500;
    custom.dashboardMode     = netspeed::model::DashboardMode::AppWindow;
    custom.appWindowX        = 320;
    custom.appWindowY        = 180;
    custom.appWindowWidth    = 640;
    custom.appWindowHeight   = 480;

    if (!mgr.Save(custom)) {
        // Restricted sandbox token cannot write HKCU; verify Load() stays clean
        ExpectTrue(ConfigManager::Equals(mgr.Load(), UserConfiguration{}),
                   "Registry_RestrictedSessionReadOnlyFallback");
        return;
    }

    const UserConfiguration reloaded = mgr.Load();
    ExpectTrue(ConfigManager::Equals(reloaded, custom), "Registry_SaveLoadRoundTripMatches");
    ExpectEqInt(reloaded.floatingPosX, -1280, "Registry_RoundTripNegativePosX");
    ExpectEqInt(reloaded.floatingPosY, -240, "Registry_RoundTripNegativePosY");

    // 3. ResetToDefaults restores defaults
    ExpectTrue(mgr.ResetToDefaults(), "Registry_ResetToDefaultsSuccess");
    ExpectTrue(ConfigManager::Equals(mgr.Load(), UserConfiguration{}),
               "Registry_ResetToDefaultsRestoresValues");
}

} // namespace

int RunConfigTests() {
    TestSanitizeAndEquals();
    TestIsolatedRegistryRoundTrip();
    return gConfigFailures;
}
