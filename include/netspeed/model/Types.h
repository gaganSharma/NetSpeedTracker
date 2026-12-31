#pragma once

#include "netspeed/core/Constants.h"
#include "netspeed/core/Platform.h"

#include <cstdint>
#include <string>
#include <vector>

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

// Active tab inside the Application Window Dashboard
enum class DashboardTab : uint32_t {
    Network  = 0,
    Settings = 1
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

// Internet / network link connectivity status
enum class ConnectionStatus : uint8_t {
    Online    = 0, // Active physical NIC + default route + internet connectivity
    LocalOnly = 1, // Connected to local network / router, no upstream internet (Windows NCSI)
    Offline   = 2  // No active hardware NIC or no default route (disconnected / airplane mode)
};

// Aggregated 1 Hz telemetry snapshot (ERD: TELEMETRY_SNAPSHOT)
struct TelemetrySnapshot {
    uint64_t         tickTimestampMs    = 0;
    uint64_t         totalInOctets      = 0;
    uint64_t         totalOutOctets     = 0;
    double           downloadBps        = 0.0; // Bytes/sec
    double           uploadBps          = 0.0; // Bytes/sec
    size_t           activeAdapterCount = 0;
    ConnectionStatus connectionStatus   = ConnectionStatus::Online;
    bool             isValidDelta       = false;
};

// Formatted display strings ready for rendering
struct FormattedSpeeds {
    std::wstring     downloadText;
    std::wstring     uploadText;
    ConnectionStatus connectionStatus = ConnectionStatus::Online;
};

// Per-connection / per-app live network activity monitoring models (Window Mode)
enum class NetworkDirection : uint8_t {
    Outbound = 0,
    Inbound  = 1
};

enum class NetworkProtocol : uint8_t {
    Tcp = 0,
    Udp = 1
};

enum class ProcessCategory : uint8_t {
    Browser    = 0, // Chrome, Edge, Firefox, Brave, Opera, Vivaldi, Arc, etc.
    App        = 1, // Visible desktop application
    Background = 2  // Headless background agent / OS service (OneDrive, svchost, updaters)
};

enum class ActivityViewMode : uint8_t {
    Domains     = 0, // Default: Prioritized operated domains (Recognized vs. Unrecognized) with browser badge
    ByApp       = 1,
    Connections = 2
};

enum class ActivityFilter : uint8_t {
    BrowserDomains = 0, // Default: Prioritized browser-operated domains only
    All            = 1,
    Apps           = 2,
    Background     = 3
};

struct ConnectionEntry {
    uint32_t         pid              = 0;
    std::wstring     processName;
    ProcessCategory  category         = ProcessCategory::App;
    NetworkProtocol  protocol         = NetworkProtocol::Tcp;
    NetworkDirection direction        = NetworkDirection::Outbound;
    std::wstring     remoteIp;
    std::wstring     remoteHost; // Resolved domain/hostname (or remoteIp if unresolved)
    uint16_t         localPort        = 0;
    uint16_t         remotePort       = 0;
    double           downloadBps      = 0.0;
    double           uploadBps        = 0.0;
    bool             isNew            = false;
    bool             isHostRecognized = false; // True when domain/site was confidently recognized
    uint8_t          hostConfidence   = 0;     // 3=LocalDns, 2=BrowserTab, 1=ReverseDns, 0=Unknown
};

struct AppNetworkSummary {
    uint32_t                  pid               = 0;
    std::wstring              processName;
    ProcessCategory           category          = ProcessCategory::App;
    uint32_t                  activeConnections = 0;
    uint32_t                  outboundCount     = 0;
    uint32_t                  inboundCount      = 0;
    std::vector<std::wstring> topHosts;
    std::vector<std::wstring> recognizedHosts;
    std::vector<std::wstring> unrecognizedHosts;
    uint32_t                  recognizedCount   = 0;
    uint32_t                  unrecognizedCount = 0;
    double                    downloadBps       = 0.0;
    double                    uploadBps         = 0.0;
    bool                      hasRecentActivity = false;
};

struct DomainActivityEntry {
    std::wstring     domain;
    std::wstring     processName;
    std::wstring     browserName; // Human-friendly browser/app label (e.g. "Chrome", "Edge", "Firefox")
    ProcessCategory  category          = ProcessCategory::App;
    NetworkProtocol  protocol          = NetworkProtocol::Tcp;
    NetworkDirection direction         = NetworkDirection::Outbound;
    uint16_t         remotePort        = 0;
    uint32_t         connectionCount   = 0;
    bool             isRecognized      = false;
    uint8_t          hostConfidence    = 0;
    bool             hasRecentActivity = false;
};

struct NetworkActivitySnapshot {
    std::vector<ConnectionEntry>   connections;
    std::vector<AppNetworkSummary> apps;
    bool                           hasPerAppByteRates = false;
    uint64_t                       capturedAtMs       = 0;
};

} // namespace netspeed::model
