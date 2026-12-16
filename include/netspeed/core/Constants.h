#pragma once

#include "netspeed/core/Platform.h"

#include <cstdint>

namespace netspeed::constants {

// Application identity & window class
inline constexpr wchar_t kAppName[]                 = L"NetSpeedTaskbar";
inline constexpr wchar_t kWindowClassName[]         = L"NetSpeedTaskbarWidgetWnd";
inline constexpr wchar_t kSentinelWindowClassName[] = L"NetSpeedTaskbarSentinelWnd";
inline constexpr wchar_t kMutexName[]               = L"Local\\NetSpeedTaskbar_SingleInstance";
inline constexpr wchar_t kTaskbarCreatedMsg[]       = L"TaskbarCreated";

// Registry persistence paths (HKCU)
inline constexpr wchar_t kConfigRegistryPath[] = L"Software\\NetSpeedTaskbar";
// Startup registration disabled: app does not modify Windows Run entries.
// inline constexpr wchar_t kStartupRegistryPath[] =
//     L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

// Registry value names
inline constexpr wchar_t kRegValDisplayMode[]      = L"DisplayMode";
inline constexpr wchar_t kRegValSpeedUnit[]        = L"SpeedUnit";
// inline constexpr wchar_t kRegValStartWithWindows[] = L"StartWithWindows";
inline constexpr wchar_t kRegValFloatingPosX[]     = L"FloatingPosX";
inline constexpr wchar_t kRegValFloatingPosY[]     = L"FloatingPosY";
inline constexpr wchar_t kRegValRefreshInterval[]  = L"RefreshIntervalMs";

// Timer & telemetry thresholds
inline constexpr UINT_PTR kTelemetryTimerId     = 1;
inline constexpr UINT_PTR kRecoveryTimerId      = 2;
inline constexpr int      kDefaultRefreshMs     = 1000;
inline constexpr int      kRecoveryIntervalMs   = 2000;
inline constexpr double   kMaxValidElapsedSec   = 5.0;

// Base DPI & geometry (at 96 DPI / 100% scale)
inline constexpr int      kBaseDpi              = 96;
inline constexpr int      kBaseWidgetWidthPx    = 88;
inline constexpr int      kBaseWidgetHeightPx   = 36;
inline constexpr uint8_t  kFloatingOpacityAlpha = 230;

// Transparency colour key (ADR-002: near-black to avoid ClearType/alpha artifacts)
inline constexpr COLORREF kTransparencyColorKey = RGB(1, 1, 1);

} // namespace netspeed::constants
