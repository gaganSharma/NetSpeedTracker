#include "netspeed/config/ConfigManager.h"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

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

bool IsWhitespace(wchar_t ch) noexcept {
    return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n';
}

} // namespace

ConfigManager::ConfigManager(std::wstring configKeyPath,
                             std::wstring startupKeyPath,
                             std::wstring startupValName)
    : configKeyPath_(std::move(configKeyPath)),
      startupKeyPath_(std::move(startupKeyPath)),
      startupValName_(std::move(startupValName)) {}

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
           a.startWithWindows == b.startWithWindows && a.floatingPosX == b.floatingPosX &&
           a.floatingPosY == b.floatingPosY && a.refreshIntervalMs == b.refreshIntervalMs;
}

std::wstring ConfigManager::FormatStartupCommand(const std::wstring& exePath) {
    size_t start = 0;
    size_t end   = exePath.size();

    while (start < end && IsWhitespace(exePath[start])) {
        ++start;
    }
    while (end > start && IsWhitespace(exePath[end - 1])) {
        --end;
    }

    while (end - start >= 2 && exePath[start] == L'"' && exePath[end - 1] == L'"') {
        ++start;
        --end;
        while (start < end && IsWhitespace(exePath[start])) {
            ++start;
        }
        while (end > start && IsWhitespace(exePath[end - 1])) {
            --end;
        }
    }

    if (start >= end) {
        return {};
    }

    return L"\"" + exePath.substr(start, end - start) + L"\"";
}

std::wstring ConfigManager::ResolveCurrentExecutablePath() {
    DWORD                capacity = MAX_PATH;
    std::vector<wchar_t> buffer(capacity, L'\0');

    while (capacity <= 32768) {
        const DWORD len = GetModuleFileNameW(nullptr, buffer.data(), capacity);
        if (len == 0) {
            return {};
        }
        if (len < capacity - 1) {
            return std::wstring(buffer.data(), len);
        }
        capacity *= 2;
        buffer.assign(capacity, L'\0');
    }
    return {};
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
    if (ReadDwordValue(guard.key, constants::kRegValStartWithWindows, val)) {
        config.startWithWindows = (val != 0);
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
                          constants::kRegValStartWithWindows,
                          clean.startWithWindows ? 1u : 0u);
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValFloatingPosX,
                          static_cast<DWORD>(static_cast<int32_t>(clean.floatingPosX)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValFloatingPosY,
                          static_cast<DWORD>(static_cast<int32_t>(clean.floatingPosY)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValRefreshInterval,
                          static_cast<DWORD>(static_cast<int32_t>(clean.refreshIntervalMs)));

    // Keep HKCU Run key in sync (best-effort so restricted sessions don't fail config save)
    SyncStartupRegistration(clean.startWithWindows);
    return ok;
}

bool ConfigManager::SyncStartupRegistration(bool                enabled,
                                            const std::wstring& exePathOverride) const {
    RegKeyGuard guard{};
    DWORD       disposition = 0;
    const LSTATUS status = enabled
                               ? RegCreateKeyExW(HKEY_CURRENT_USER,
                                                 startupKeyPath_.c_str(),
                                                 0,
                                                 nullptr,
                                                 REG_OPTION_NON_VOLATILE,
                                                 KEY_SET_VALUE,
                                                 nullptr,
                                                 &guard.key,
                                                 &disposition)
                               : RegOpenKeyExW(HKEY_CURRENT_USER,
                                               startupKeyPath_.c_str(),
                                               0,
                                               KEY_SET_VALUE,
                                               &guard.key);

    if (!enabled && status == ERROR_FILE_NOT_FOUND) {
        return true; // Key absent => startup entry already absent
    }
    if (status != ERROR_SUCCESS || guard.key == nullptr) {
        return false;
    }

    if (enabled) {
        const std::wstring rawPath =
            exePathOverride.empty() ? ResolveCurrentExecutablePath() : exePathOverride;
        const std::wstring command = FormatStartupCommand(rawPath);
        if (command.empty()) {
            return false;
        }
        const DWORD byteLen = static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t));
        return RegSetValueExW(guard.key,
                              startupValName_.c_str(),
                              0,
                              REG_SZ,
                              reinterpret_cast<const BYTE*>(command.c_str()),
                              byteLen) == ERROR_SUCCESS;
    }

    const LSTATUS delStatus = RegDeleteValueW(guard.key, startupValName_.c_str());
    return (delStatus == ERROR_SUCCESS || delStatus == ERROR_FILE_NOT_FOUND);
}

std::wstring ConfigManager::GetRegisteredStartupCommand() const {
    RegKeyGuard guard{};
    const LSTATUS status = RegOpenKeyExW(
        HKEY_CURRENT_USER, startupKeyPath_.c_str(), 0, KEY_READ, &guard.key);
    if (status != ERROR_SUCCESS || guard.key == nullptr) {
        return {};
    }

    DWORD type  = 0;
    DWORD bytes = 0;
    if (RegQueryValueExW(guard.key, startupValName_.c_str(), nullptr, &type, nullptr, &bytes) !=
            ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ) || bytes < sizeof(wchar_t)) {
        return {};
    }

    std::vector<wchar_t> buf((bytes / sizeof(wchar_t)) + 1, L'\0');
    if (RegQueryValueExW(guard.key,
                         startupValName_.c_str(),
                         nullptr,
                         &type,
                         reinterpret_cast<LPBYTE>(buf.data()),
                         &bytes) != ERROR_SUCCESS) {
        return {};
    }

    return std::wstring(buf.data());
}

bool ConfigManager::IsStartupRegistered() const {
    return !GetRegisteredStartupCommand().empty();
}

bool ConfigManager::ResetToDefaults() const {
    const model::UserConfiguration defaults{};
    const bool                     saved = Save(defaults);
    SyncStartupRegistration(false);
    return saved;
}

} // namespace netspeed::config
