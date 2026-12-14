#pragma once

#include "netspeed/model/Types.h"

namespace netspeed::config {

// Manages HKCU Registry persistence for UserConfiguration and Windows startup registration
// (ADR-003: HKCU\Software\NetSpeedTaskbar + HKCU Run key sync).
class ConfigManager {
public:
    ConfigManager() = default;
    ~ConfigManager() = default;

    // Loads settings from HKCU\Software\NetSpeedTaskbar, falling back to defaults if absent.
    model::UserConfiguration Load() const;

    // Persists settings as REG_DWORD values under HKCU\Software\NetSpeedTaskbar
    // and synchronises the HKCU Run key when startWithWindows changes.
    bool Save(const model::UserConfiguration& config) const;

    // Updates or removes the application's entry in HKCU\...\CurrentVersion\Run.
    bool SyncStartupRegistration(bool enabled) const;
};

} // namespace netspeed::config
