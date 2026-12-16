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

/*
bool IsWhitespace(wchar_t ch) noexcept {
    return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n';
}
*/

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

    clean.refreshIntervalMs = std::clamp(clean.refreshIntervalMs, kMinRefreshMs, kMaxRefreshMs);
    return clean;
}

bool ConfigManager::Equals(const model::UserConfiguration& a,
                           const model::UserConfiguration& b) noexcept {
    return a.displayMode == b.displayMode && a.speedUnit == b.speedUnit &&
           /* a.startWithWindows == b.startWithWindows && */
           a.floatingPosX == b.floatingPosX && a.floatingPosY == b.floatingPosY &&
           a.refreshIntervalMs == b.refreshIntervalMs;
}

/*
// Startup registration helpers intentionally disabled: app does not modify HKCU Run keys.
std::wstring ConfigManager::FormatStartupCommand(const std::wstring& exePath) { ... }
std::wstring ConfigManager::ResolveCurrentExecutablePath() { ... }
*/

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
    /*
    if (ReadDwordValue(guard.key, constants::kRegValStartWithWindows, val)) {
        config.startWithWindows = (val != 0);
    }
    */
    if (ReadDwordValue(guard.key, constants::kRegValFloatingPosX, val)) {
        config.floatingPosX = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValFloatingPosY, val)) {
        config.floatingPosY = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValRefreshInterval, val)) {
        config.refreshIntervalMs = static_cast<int>(static_cast<int32_t>(val));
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
    /*
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValStartWithWindows,
                          clean.startWithWindows ? 1u : 0u);
    */
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValFloatingPosX,
                          static_cast<DWORD>(static_cast<int32_t>(clean.floatingPosX)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValFloatingPosY,
                          static_cast<DWORD>(static_cast<int32_t>(clean.floatingPosY)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValRefreshInterval,
                          static_cast<DWORD>(static_cast<int32_t>(clean.refreshIntervalMs)));

    // SyncStartupRegistration(clean.startWithWindows); // Disabled
    return ok;
}

/*
// Startup registration methods intentionally commented out:
bool ConfigManager::SyncStartupRegistration(bool enabled,
                                            const std::wstring& exePathOverride) const { ... }
std::wstring ConfigManager::GetRegisteredStartupCommand() const { ... }
bool ConfigManager::IsStartupRegistered() const { ... }
*/

bool ConfigManager::ResetToDefaults() const {
    const model::UserConfiguration defaults{};
    return Save(defaults);
}

} // namespace netspeed::config
