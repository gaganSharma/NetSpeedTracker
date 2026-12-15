#pragma once

#include "netspeed/core/Constants.h"
#include "netspeed/model/Types.h"

#include <string>

namespace netspeed::config {

// Manages HKCU Registry persistence for UserConfiguration and Windows startup registration
// (ADR-003: HKCU\Software\NetSpeedTaskbar + HKCU Run key sync).
class ConfigManager {
public:
    static constexpr int kMinRefreshMs = 250;
    static constexpr int kMaxRefreshMs = 5000;

    explicit ConfigManager(std::wstring configKeyPath  = constants::kConfigRegistryPath,
                           std::wstring startupKeyPath = constants::kStartupRegistryPath,
                           std::wstring startupValName = constants::kAppName);
    ~ConfigManager() = default;

    // Loads settings from configKeyPath_, falling back to defaults if absent or invalid.
    model::UserConfiguration Load() const;

    // Persists sanitized settings as REG_DWORD values under configKeyPath_
    // and synchronises the HKCU Run key (best-effort) to match startWithWindows.
    bool Save(const model::UserConfiguration& config) const;

    // Updates or removes startupValName_ under startupKeyPath_.
    // Uses exePathOverride when non-empty; otherwise resolves the running executable path.
    bool SyncStartupRegistration(bool                enabled,
                                 const std::wstring& exePathOverride = {}) const;

    // Returns true if startupValName_ exists as a non-empty REG_SZ under startupKeyPath_.
    bool IsStartupRegistered() const;

    // Returns the registered startup command string, or empty if absent.
    std::wstring GetRegisteredStartupCommand() const;

    // Resets persisted settings to defaults and removes startup registration.
    bool ResetToDefaults() const;

    // Pure helpers (unit-testable without Registry access):

    // Clamps refreshIntervalMs to [250, 5000] and normalizes out-of-range enum fields.
    static model::UserConfiguration Sanitize(const model::UserConfiguration& raw) noexcept;

    // Field-by-field equality comparison for UserConfiguration.
    static bool Equals(const model::UserConfiguration& a,
                       const model::UserConfiguration& b) noexcept;

    // Trims whitespace/existing quotes and wraps an executable path in double quotes.
    // Returns an empty string if exePath is empty or whitespace-only.
    static std::wstring FormatStartupCommand(const std::wstring& exePath);

private:
    static std::wstring ResolveCurrentExecutablePath();

    std::wstring configKeyPath_;
    std::wstring startupKeyPath_;
    std::wstring startupValName_;
};

} // namespace netspeed::config
