#pragma once

#include "netspeed/core/Constants.h"
#include "netspeed/model/Types.h"

#include <string>

namespace netspeed::config {

// Manages HKCU Registry persistence for UserConfiguration
// (ADR-003: HKCU\Software\NetSpeedTaskbar).
// Note: Windows Run-key startup registration is intentionally commented out so the
// application never modifies system startup entries on its own.
class ConfigManager {
public:
    static constexpr int kMinRefreshMs = 250;
    static constexpr int kMaxRefreshMs = 5000;

    explicit ConfigManager(std::wstring configKeyPath = constants::kConfigRegistryPath
                           /*,
                           std::wstring startupKeyPath = constants::kStartupRegistryPath,
                           std::wstring startupValName = constants::kAppName
                           */);
    ~ConfigManager() = default;

    // Loads settings from configKeyPath_, falling back to defaults if absent or invalid.
    model::UserConfiguration Load() const;

    // Persists sanitized settings as REG_DWORD values under configKeyPath_.
    bool Save(const model::UserConfiguration& config) const;

    /*
    // Startup registration disabled: app does not set up its own startup environment.
    bool SyncStartupRegistration(bool                enabled,
                                 const std::wstring& exePathOverride = {}) const;
    bool IsStartupRegistered() const;
    std::wstring GetRegisteredStartupCommand() const;
    */

    // Resets persisted settings to defaults.
    bool ResetToDefaults() const;

    // Pure helpers (unit-testable without Registry access):

    // Clamps refreshIntervalMs to [250, 5000] and normalizes out-of-range enum fields.
    static model::UserConfiguration Sanitize(const model::UserConfiguration& raw) noexcept;

    // Field-by-field equality comparison for UserConfiguration.
    static bool Equals(const model::UserConfiguration& a,
                       const model::UserConfiguration& b) noexcept;

    /*
    // Startup command formatting disabled alongside startup registration.
    static std::wstring FormatStartupCommand(const std::wstring& exePath);
    */

private:
    /*
    static std::wstring ResolveCurrentExecutablePath();
    */

    std::wstring configKeyPath_;
    /*
    std::wstring startupKeyPath_;
    std::wstring startupValName_;
    */
};

} // namespace netspeed::config
