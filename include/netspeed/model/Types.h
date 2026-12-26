#pragma once

#include "netspeed/core/Constants.h"
#include "netspeed/core/Platform.h"

#include <cstdint>
#include <string>

namespace netspeed::model {

// Display placement mode (ERD: USER_CONFIGURATION.display_mode)
enum class DisplayMode : uint32_t {
    Docked   = 0, // WS_CHILD attached to Shell_TrayWnd
    Floating = 1  // WS_POPUP topmost draggable window
};

// Display speed units (ERD: USER_CONFIGURATION.speed_unit)
enum class SpeedUnit : uint32_t {
    BytesPerSec = 0, // B/s, KB/s, MB/s, GB/s
    BitsPerSec  = 1  // bps, Kbps, Mbps, Gbps
};

// Windows shell theme (ERD: DISPLAY_CONTEXT.system_theme)
enum class SystemTheme : uint32_t {
    Dark  = 0,
    Light = 1
};

// Active tab inside the in-app Dashboard (Flyout & App Window)
enum class DashboardTab : uint32_t {
    Network  = 0,
    Todo     = 1,
    Settings = 2
};

// Which speed rows are displayed inside the taskbar / floating widget
enum class SpeedVisibility : uint32_t {
    Both         = 0, // ↓ Download and ↑ Upload
    DownloadOnly = 1, // ↓ Download only (vertically centered)
    UploadOnly   = 2  // ↑ Upload only (vertically centered)
};

// Dashboard presentation style (compact anchored Flyout vs. resizable App Window)
enum class DashboardMode : uint32_t {
    Flyout    = 0,
    AppWindow = 1
};

// Persistent user settings stored under HKCU\Software\NetSpeedTaskbar
// (ERD: USER_CONFIGURATION)
struct UserConfiguration {
    DisplayMode     displayMode       = DisplayMode::Docked;
    SpeedUnit       speedUnit         = SpeedUnit::BytesPerSec;
    SpeedVisibility speedVisibility   = SpeedVisibility::Both;
    int             floatingPosX      = 100;
    int             floatingPosY      = 100;
    int             refreshIntervalMs = constants::kDefaultRefreshMs;
    DashboardTab    lastActiveTab     = DashboardTab::Network;
    DashboardMode   dashboardMode     = DashboardMode::Flyout;
    int             appWindowX        = constants::kUnsetWindowCoord;
    int             appWindowY        = constants::kUnsetWindowCoord;
    int             appWindowWidth    = constants::kDefaultAppWindowWidth;
    int             appWindowHeight   = constants::kDefaultAppWindowHeight;
};

// Runtime Win32 window state (ERD: WIDGET_WINDOW_STATE)
struct WidgetWindowState {
    HWND    hwnd                = nullptr;
    HWND    parentHwnd          = nullptr;
    int     widthPx             = constants::kBaseWidgetWidthPx;
    int     heightPx            = constants::kBaseWidgetHeightPx;
    int     currentX            = 0;
    int     currentY            = 0;
    uint8_t opacityAlpha        = constants::kFloatingOpacityAlpha;
    bool    isAttachedToTaskbar = false;
};

// Monitor, DPI, taskbar geometry, and theme state (ERD: DISPLAY_CONTEXT)
struct DisplayContext {
    HMONITOR    monitorHandle = nullptr;
    int         dpiScale      = constants::kBaseDpi;
    RECT        taskbarBounds = {0, 0, 0, 0};
    RECT        trayBounds    = {0, 0, 0, 0};
    SystemTheme systemTheme   = SystemTheme::Dark;
};

// Metadata for a single physical network interface (ERD: NETWORK_ADAPTER)
struct NetworkAdapterInfo {
    uint64_t     interfaceLuid = 0;
    uint32_t     interfaceType = 0;
    bool         isHardware    = false;
    bool         isOperational = false;
    std::wstring description;
};

// Transient per-tick octet sample for one NIC (ERD: ADAPTER_READING)
struct AdapterReading {
    uint64_t tickTimestampMs = 0;
    uint64_t interfaceLuid   = 0;
    uint64_t inOctets        = 0;
    uint64_t outOctets       = 0;
};

// Aggregated 1 Hz telemetry snapshot (ERD: TELEMETRY_SNAPSHOT)
struct TelemetrySnapshot {
    uint64_t tickTimestampMs = 0;
    uint64_t totalInOctets   = 0;
    uint64_t totalOutOctets  = 0;
    double   downloadBps     = 0.0; // Bytes/sec
    double   uploadBps       = 0.0; // Bytes/sec
    bool     isValidDelta    = false;
};

// Formatted display strings ready for rendering
struct FormattedSpeeds {
    std::wstring downloadText;
    std::wstring uploadText;
};

} // namespace netspeed::model
