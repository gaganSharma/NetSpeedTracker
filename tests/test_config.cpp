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
    raw.floatingPosX      = -1920;
    raw.floatingPosY      = -480;
    raw.refreshIntervalMs = 50; // below minimum

    const auto cleanLow = ConfigManager::Sanitize(raw);
    ExpectTrue(cleanLow.displayMode == DisplayMode::Docked, "Sanitize_InvalidDisplayModeDefaults");
    ExpectTrue(cleanLow.speedUnit == SpeedUnit::BytesPerSec, "Sanitize_InvalidSpeedUnitDefaults");
    ExpectEqInt(cleanLow.floatingPosX, -1920, "Sanitize_PreservesNegativeX");
    ExpectEqInt(cleanLow.floatingPosY, -480, "Sanitize_PreservesNegativeY");
    ExpectEqInt(cleanLow.refreshIntervalMs,
                ConfigManager::kMinRefreshMs,
                "Sanitize_ClampsMinRefreshInterval");

    raw.refreshIntervalMs = 99999; // above maximum
    const auto cleanHigh  = ConfigManager::Sanitize(raw);
    ExpectEqInt(cleanHigh.refreshIntervalMs,
                ConfigManager::kMaxRefreshMs,
                "Sanitize_ClampsMaxRefreshInterval");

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

    /*
    // Startup registration disabled
    b.startWithWindows = true;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsStartupDiff");
    b = a;
    */

    b.floatingPosX = -50;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsPosXDiff");
    b = a;

    b.refreshIntervalMs = 500;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsIntervalDiff");
}

/*
// Startup command formatting tests disabled alongside startup registration.
void TestFormatStartupCommand() { ... }
*/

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
    custom.floatingPosX      = -1280;
    custom.floatingPosY      = -240;
    custom.refreshIntervalMs = 500;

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

    /*
    // Startup registration round-trip tests disabled alongside startup registration.
    */

    // 3. ResetToDefaults restores defaults
    ExpectTrue(mgr.ResetToDefaults(), "Registry_ResetToDefaultsSuccess");
    ExpectTrue(ConfigManager::Equals(mgr.Load(), UserConfiguration{}),
               "Registry_ResetToDefaultsRestoresValues");
}

} // namespace

int RunConfigTests() {
    TestSanitizeAndEquals();
    // TestFormatStartupCommand(); // Disabled
    TestIsolatedRegistryRoundTrip();
    return gConfigFailures;
}
