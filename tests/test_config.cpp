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

void ExpectEqWstr(const std::wstring& actual, const std::wstring& expected, const char* name) {
    if (actual != expected) {
        std::wcerr << L"[FAIL] " << name << L": expected '" << expected << L"', got '" << actual
                   << L"'\n";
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

    b.startWithWindows = true;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsStartupDiff");
    b = a;

    b.floatingPosX = -50;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsPosXDiff");
    b = a;

    b.refreshIntervalMs = 500;
    ExpectTrue(!ConfigManager::Equals(a, b), "Equals_DetectsIntervalDiff");
}

void TestFormatStartupCommand() {
    using netspeed::config::ConfigManager;

    ExpectEqWstr(ConfigManager::FormatStartupCommand(L"C:\\Program Files\\NetSpeed\\app.exe"),
                 L"\"C:\\Program Files\\NetSpeed\\app.exe\"",
                 "FormatStartupCommand_QuotesPathWithSpaces");

    ExpectEqWstr(ConfigManager::FormatStartupCommand(L"  \"C:\\Tools\\app.exe\"  "),
                 L"\"C:\\Tools\\app.exe\"",
                 "FormatStartupCommand_DeduplicatesExistingQuotes");

    ExpectEqWstr(ConfigManager::FormatStartupCommand(L""), L"", "FormatStartupCommand_Empty");
    ExpectEqWstr(ConfigManager::FormatStartupCommand(L"   \t  "),
                 L"",
                 "FormatStartupCommand_WhitespaceOnly");
    ExpectEqWstr(ConfigManager::FormatStartupCommand(L"\"\""),
                 L"",
                 "FormatStartupCommand_EmptyQuotes");
}

void TestIsolatedRegistryRoundTrip() {
    using netspeed::config::ConfigManager;
    using netspeed::model::DisplayMode;
    using netspeed::model::SpeedUnit;
    using netspeed::model::UserConfiguration;

    const std::wstring rootKey =
        L"Software\\NetSpeedTaskbar_UnitTest_" + std::to_wstring(GetCurrentProcessId());
    const std::wstring configKey  = rootKey + L"\\Config";
    const std::wstring startupKey = rootKey + L"\\Run";

    TempRegistryTreeGuard cleanup(rootKey);
    ConfigManager         mgr(configKey, startupKey, L"NetSpeedTaskbarTest");

    // 1. Missing key returns exact defaults
    const UserConfiguration missingLoaded = mgr.Load();
    ExpectTrue(ConfigManager::Equals(missingLoaded, UserConfiguration{}),
               "Registry_MissingKeyLoadsDefaults");
    ExpectTrue(!mgr.IsStartupRegistered(), "Registry_MissingRunKeyNotRegistered");

    // 2. Round-trip persistence (skipped cleanly if restricted sandbox denies HKCU writes)
    UserConfiguration custom{};
    custom.displayMode       = DisplayMode::Floating;
    custom.speedUnit         = SpeedUnit::BitsPerSec;
    custom.startWithWindows  = true;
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

    // 3. Explicit startup registration + inspection + idempotent removal
    const std::wstring fakeExe = L"C:\\Program Files\\NetSpeedTaskbar\\NetSpeedTaskbar.exe";
    ExpectTrue(mgr.SyncStartupRegistration(true, fakeExe), "Registry_StartupEnableSuccess");
    ExpectTrue(mgr.IsStartupRegistered(), "Registry_StartupIsRegisteredAfterEnable");
    ExpectEqWstr(mgr.GetRegisteredStartupCommand(),
                 L"\"C:\\Program Files\\NetSpeedTaskbar\\NetSpeedTaskbar.exe\"",
                 "Registry_StartupCommandMatchesQuotedExe");

    ExpectTrue(mgr.SyncStartupRegistration(false), "Registry_StartupDisableSuccess");
    ExpectTrue(!mgr.IsStartupRegistered(), "Registry_StartupNotRegisteredAfterDisable");
    ExpectTrue(mgr.SyncStartupRegistration(false), "Registry_StartupDisableIdempotent");

    // 4. ResetToDefaults restores defaults and clears startup entry
    ExpectTrue(mgr.ResetToDefaults(), "Registry_ResetToDefaultsSuccess");
    ExpectTrue(ConfigManager::Equals(mgr.Load(), UserConfiguration{}),
               "Registry_ResetToDefaultsRestoresValues");
    ExpectTrue(!mgr.IsStartupRegistered(), "Registry_ResetToDefaultsClearsStartup");
}

} // namespace

int RunConfigTests() {
    TestSanitizeAndEquals();
    TestFormatStartupCommand();
    TestIsolatedRegistryRoundTrip();
    return gConfigFailures;
}
