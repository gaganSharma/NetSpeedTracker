#include "netspeed/config/ConfigManager.h"

#include "netspeed/core/Constants.h"

namespace netspeed::config {

model::UserConfiguration ConfigManager::Load() const {
    model::UserConfiguration config{};

    // TODO: Open HKCU\Software\NetSpeedTaskbar via RegOpenKeyExW and read REG_DWORD values:
    //   - DisplayMode, SpeedUnit, StartWithWindows, FloatingPosX, FloatingPosY, RefreshIntervalMs.
    return config;
}

bool ConfigManager::Save(const model::UserConfiguration& config) const {
    // TODO: Persist REG_DWORD fields via RegCreateKeyExW / RegSetValueExW under
    // HKCU\Software\NetSpeedTaskbar and call SyncStartupRegistration(config.startWithWindows).
    (void)config;
    return true;
}

bool ConfigManager::SyncStartupRegistration(bool enabled) const {
    // TODO: Write or delete the executable path under HKCU\Software\Microsoft\Windows\CurrentVersion\Run.
    (void)enabled;
    return true;
}

} // namespace netspeed::config
