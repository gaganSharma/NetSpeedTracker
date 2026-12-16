#pragma once

#include "netspeed/core/Constants.h"
#include "netspeed/model/Types.h"

#include <string>

namespace netspeed::config {

// Manages HKCU Registry persistence for UserConfiguration (HKCU\Software\NetSpeedTaskbar).
class ConfigManager {
public:
    static constexpr int kMinRefreshMs = 250;
    static constexpr int kMaxRefreshMs = 5000;

    explicit ConfigManager(std::wstring configKeyPath = constants::kConfigRegistryPath);
    ~ConfigManager() = default;

    // Loads settings from configKeyPath_, falling back to defaults if absent or invalid.
    model::UserConfiguration Load() const;

    // Persists sanitized settings as REG_DWORD values under configKeyPath_.
    bool Save(const model::UserConfiguration& config) const;

    // Resets persisted settings to defaults.
    bool ResetToDefaults() const;

    // Pure helpers (unit-testable without Registry access):

    // Clamps refreshIntervalMs to [250, 5000] and normalizes out-of-range enum fields.
    static model::UserConfiguration Sanitize(const model::UserConfiguration& raw) noexcept;

    // Field-by-field equality comparison for UserConfiguration.
    static bool Equals(const model::UserConfiguration& a,
                       const model::UserConfiguration& b) noexcept;

private:
    std::wstring configKeyPath_;
};

} // namespace netspeed::config
