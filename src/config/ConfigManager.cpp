#include "netspeed/config/ConfigManager.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace netspeed::config {

namespace {

// RAII wrapper guaranteeing RegCloseKey on every exit path.
struct RegKeyGuard {
    HKEY key = nullptr;

    RegKeyGuard() = default;
    ~RegKeyGuard() {
        if (key != nullptr) {
            RegCloseKey(key);
        }
    }

    RegKeyGuard(const RegKeyGuard&) = delete;
    RegKeyGuard& operator=(const RegKeyGuard&) = delete;
};

bool ReadDwordValue(HKEY key, const wchar_t* valueName, DWORD& outValue) noexcept {
    DWORD size = sizeof(DWORD);
    DWORD type = 0;
    const LSTATUS status = RegQueryValueExW(
        key, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(&outValue), &size);
    return (status == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(DWORD));
}

bool WriteDwordValue(HKEY key, const wchar_t* valueName, DWORD value) noexcept {
    const LSTATUS status = RegSetValueExW(
        key, valueName, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(DWORD));
    return status == ERROR_SUCCESS;
}

} // namespace

ConfigManager::ConfigManager(std::wstring configKeyPath)
    : configKeyPath_(std::move(configKeyPath)) {}

model::UserConfiguration ConfigManager::Sanitize(const model::UserConfiguration& raw) noexcept {
    model::UserConfiguration clean = raw;

    if (clean.displayMode != model::DisplayMode::Docked &&
        clean.displayMode != model::DisplayMode::Floating) {
        clean.displayMode = model::DisplayMode::Docked;
    }

    if (clean.speedUnit != model::SpeedUnit::BytesPerSec &&
        clean.speedUnit != model::SpeedUnit::BitsPerSec) {
        clean.speedUnit = model::SpeedUnit::BytesPerSec;
    }

    if (clean.speedVisibility != model::SpeedVisibility::Both &&
        clean.speedVisibility != model::SpeedVisibility::DownloadOnly &&
        clean.speedVisibility != model::SpeedVisibility::UploadOnly) {
        clean.speedVisibility = model::SpeedVisibility::Both;
    }

    if (clean.lastActiveTab != model::DashboardTab::Network &&
        clean.lastActiveTab != model::DashboardTab::Todo &&
        clean.lastActiveTab != model::DashboardTab::Settings) {
        clean.lastActiveTab = model::DashboardTab::Network;
    }

    if (clean.dashboardMode != model::DashboardMode::Flyout &&
        clean.dashboardMode != model::DashboardMode::AppWindow) {
        clean.dashboardMode = model::DashboardMode::Flyout;
    }

    clean.refreshIntervalMs = std::clamp(clean.refreshIntervalMs, kMinRefreshMs, kMaxRefreshMs);
    clean.appWindowWidth    = std::clamp(
        clean.appWindowWidth, constants::kMinAppWindowWidth, constants::kMaxAppWindowWidth);
    clean.appWindowHeight = std::clamp(
        clean.appWindowHeight, constants::kMinAppWindowHeight, constants::kMaxAppWindowHeight);
    return clean;
}

bool ConfigManager::Equals(const model::UserConfiguration& a,
                           const model::UserConfiguration& b) noexcept {
    return a.displayMode == b.displayMode && a.speedUnit == b.speedUnit &&
           a.speedVisibility == b.speedVisibility && a.floatingPosX == b.floatingPosX &&
           a.floatingPosY == b.floatingPosY && a.refreshIntervalMs == b.refreshIntervalMs &&
           a.lastActiveTab == b.lastActiveTab && a.dashboardMode == b.dashboardMode &&
           a.appWindowX == b.appWindowX && a.appWindowY == b.appWindowY &&
           a.appWindowWidth == b.appWindowWidth && a.appWindowHeight == b.appWindowHeight;
}

model::UserConfiguration ConfigManager::Load() const {
    model::UserConfiguration config{};

    RegKeyGuard guard{};
    const LSTATUS status = RegOpenKeyExW(
        HKEY_CURRENT_USER, configKeyPath_.c_str(), 0, KEY_READ, &guard.key);
    if (status != ERROR_SUCCESS || guard.key == nullptr) {
        return config;
    }

    DWORD val = 0;
    if (ReadDwordValue(guard.key, constants::kRegValDisplayMode, val)) {
        config.displayMode = (val == static_cast<DWORD>(model::DisplayMode::Floating))
                                 ? model::DisplayMode::Floating
                                 : model::DisplayMode::Docked;
    }
    if (ReadDwordValue(guard.key, constants::kRegValSpeedUnit, val)) {
        config.speedUnit = (val == static_cast<DWORD>(model::SpeedUnit::BitsPerSec))
                               ? model::SpeedUnit::BitsPerSec
                               : model::SpeedUnit::BytesPerSec;
    }
    if (ReadDwordValue(guard.key, constants::kRegValFloatingPosX, val)) {
        config.floatingPosX = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValFloatingPosY, val)) {
        config.floatingPosY = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValRefreshInterval, val)) {
        config.refreshIntervalMs = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValSpeedVisibility, val)) {
        if (val == static_cast<DWORD>(model::SpeedVisibility::DownloadOnly)) {
            config.speedVisibility = model::SpeedVisibility::DownloadOnly;
        } else if (val == static_cast<DWORD>(model::SpeedVisibility::UploadOnly)) {
            config.speedVisibility = model::SpeedVisibility::UploadOnly;
        } else {
            config.speedVisibility = model::SpeedVisibility::Both;
        }
    }
    if (ReadDwordValue(guard.key, constants::kRegValLastActiveTab, val)) {
        if (val == static_cast<DWORD>(model::DashboardTab::Todo)) {
            config.lastActiveTab = model::DashboardTab::Todo;
        } else if (val == static_cast<DWORD>(model::DashboardTab::Settings)) {
            config.lastActiveTab = model::DashboardTab::Settings;
        } else {
            config.lastActiveTab = model::DashboardTab::Network;
        }
    }
    if (ReadDwordValue(guard.key, constants::kRegValDashboardMode, val)) {
        config.dashboardMode = (val == static_cast<DWORD>(model::DashboardMode::AppWindow))
                                   ? model::DashboardMode::AppWindow
                                   : model::DashboardMode::Flyout;
    }
    if (ReadDwordValue(guard.key, constants::kRegValAppWindowX, val)) {
        config.appWindowX = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValAppWindowY, val)) {
        config.appWindowY = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValAppWindowWidth, val)) {
        config.appWindowWidth = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValAppWindowHeight, val)) {
        config.appWindowHeight = static_cast<int>(static_cast<int32_t>(val));
    }

    return Sanitize(config);
}

bool ConfigManager::Save(const model::UserConfiguration& config) const {
    const model::UserConfiguration clean = Sanitize(config);

    RegKeyGuard guard{};
    DWORD       disposition = 0;
    const LSTATUS status = RegCreateKeyExW(HKEY_CURRENT_USER,
                                           configKeyPath_.c_str(),
                                           0,
                                           nullptr,
                                           REG_OPTION_NON_VOLATILE,
                                           KEY_WRITE,
                                           nullptr,
                                           &guard.key,
                                           &disposition);
    if (status != ERROR_SUCCESS || guard.key == nullptr) {
        return false;
    }

    bool ok = true;
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValDisplayMode,
                          static_cast<DWORD>(clean.displayMode));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValSpeedUnit,
                          static_cast<DWORD>(clean.speedUnit));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValSpeedVisibility,
                          static_cast<DWORD>(clean.speedVisibility));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValFloatingPosX,
                          static_cast<DWORD>(static_cast<int32_t>(clean.floatingPosX)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValFloatingPosY,
                          static_cast<DWORD>(static_cast<int32_t>(clean.floatingPosY)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValRefreshInterval,
                          static_cast<DWORD>(static_cast<int32_t>(clean.refreshIntervalMs)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValLastActiveTab,
                          static_cast<DWORD>(clean.lastActiveTab));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValDashboardMode,
                          static_cast<DWORD>(clean.dashboardMode));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValAppWindowX,
                          static_cast<DWORD>(static_cast<int32_t>(clean.appWindowX)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValAppWindowY,
                          static_cast<DWORD>(static_cast<int32_t>(clean.appWindowY)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValAppWindowWidth,
                          static_cast<DWORD>(static_cast<int32_t>(clean.appWindowWidth)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValAppWindowHeight,
                          static_cast<DWORD>(static_cast<int32_t>(clean.appWindowHeight)));

    return ok;
}

bool ConfigManager::ResetToDefaults() const {
    const model::UserConfiguration defaults{};
    return Save(defaults);
}

} // namespace netspeed::config
