#include "netspeed/config/ConfigManager.h"

#include "netspeed/core/Constants.h"

#include <algorithm>
#include <string>

namespace netspeed::config {

namespace {

constexpr int kMinRefreshMs = 250;
constexpr int kMaxRefreshMs = 5000;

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

model::UserConfiguration ConfigManager::Load() const {
    model::UserConfiguration config{};

    HKEY key = nullptr;
    const LSTATUS status = RegOpenKeyExW(
        HKEY_CURRENT_USER, constants::kConfigRegistryPath, 0, KEY_READ, &key);
    if (status != ERROR_SUCCESS || key == nullptr) {
        return config;
    }

    DWORD val = 0;
    if (ReadDwordValue(key, constants::kRegValDisplayMode, val)) {
        config.displayMode = (val == static_cast<DWORD>(model::DisplayMode::Floating))
                                 ? model::DisplayMode::Floating
                                 : model::DisplayMode::Docked;
    }
    if (ReadDwordValue(key, constants::kRegValSpeedUnit, val)) {
        config.speedUnit = (val == static_cast<DWORD>(model::SpeedUnit::BitsPerSec))
                               ? model::SpeedUnit::BitsPerSec
                               : model::SpeedUnit::BytesPerSec;
    }
    if (ReadDwordValue(key, constants::kRegValStartWithWindows, val)) {
        config.startWithWindows = (val != 0);
    }
    if (ReadDwordValue(key, constants::kRegValFloatingPosX, val)) {
        config.floatingPosX = static_cast<int>(val);
    }
    if (ReadDwordValue(key, constants::kRegValFloatingPosY, val)) {
        config.floatingPosY = static_cast<int>(val);
    }
    if (ReadDwordValue(key, constants::kRegValRefreshInterval, val)) {
        config.refreshIntervalMs = std::clamp(static_cast<int>(val), kMinRefreshMs, kMaxRefreshMs);
    }

    RegCloseKey(key);
    return config;
}

bool ConfigManager::Save(const model::UserConfiguration& config) const {
    HKEY  key         = nullptr;
    DWORD disposition = 0;
    const LSTATUS status = RegCreateKeyExW(HKEY_CURRENT_USER,
                                           constants::kConfigRegistryPath,
                                           0,
                                           nullptr,
                                           REG_OPTION_NON_VOLATILE,
                                           KEY_WRITE,
                                           nullptr,
                                           &key,
                                           &disposition);
    if (status != ERROR_SUCCESS || key == nullptr) {
        return false;
    }

    bool ok = true;
    ok &= WriteDwordValue(key,
                          constants::kRegValDisplayMode,
                          static_cast<DWORD>(config.displayMode));
    ok &= WriteDwordValue(key,
                          constants::kRegValSpeedUnit,
                          static_cast<DWORD>(config.speedUnit));
    ok &= WriteDwordValue(key,
                          constants::kRegValStartWithWindows,
                          config.startWithWindows ? 1u : 0u);
    ok &= WriteDwordValue(key,
                          constants::kRegValFloatingPosX,
                          static_cast<DWORD>(config.floatingPosX));
    ok &= WriteDwordValue(key,
                          constants::kRegValFloatingPosY,
                          static_cast<DWORD>(config.floatingPosY));
    ok &= WriteDwordValue(key,
                          constants::kRegValRefreshInterval,
                          static_cast<DWORD>(
                              std::clamp(config.refreshIntervalMs, kMinRefreshMs, kMaxRefreshMs)));

    RegCloseKey(key);

    // Keep HKCU Run key in sync (best-effort so restricted sessions don't fail config save)
    SyncStartupRegistration(config.startWithWindows);
    return ok;
}

bool ConfigManager::SyncStartupRegistration(bool enabled) const {
    HKEY key = nullptr;
    const LSTATUS status = RegOpenKeyExW(
        HKEY_CURRENT_USER, constants::kStartupRegistryPath, 0, KEY_SET_VALUE, &key);
    if (status != ERROR_SUCCESS || key == nullptr) {
        return false;
    }

    bool ok = false;
    if (enabled) {
        wchar_t exePath[MAX_PATH]{};
        const DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            const std::wstring quotedPath = L"\"" + std::wstring(exePath, len) + L"\"";
            const DWORD        byteLen =
                static_cast<DWORD>((quotedPath.size() + 1) * sizeof(wchar_t));
            ok = (RegSetValueExW(key,
                                 constants::kAppName,
                                 0,
                                 REG_SZ,
                                 reinterpret_cast<const BYTE*>(quotedPath.c_str()),
                                 byteLen) == ERROR_SUCCESS);
        }
    } else {
        const LSTATUS delStatus = RegDeleteValueW(key, constants::kAppName);
        ok = (delStatus == ERROR_SUCCESS || delStatus == ERROR_FILE_NOT_FOUND);
    }

    RegCloseKey(key);
    return ok;
}

} // namespace netspeed::config
