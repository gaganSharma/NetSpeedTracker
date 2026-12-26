#pragma once

#include "netspeed/core/Platform.h"

#include <cstdint>

namespace netspeed::constants {

// Application identity & window class
inline constexpr wchar_t kAppName[]                 = L"NetSpeedTaskbar";
inline constexpr wchar_t kWindowClassName[]         = L"NetSpeedTaskbarWidgetWnd";
inline constexpr wchar_t kSentinelWindowClassName[] = L"NetSpeedTaskbarSentinelWnd";
inline constexpr wchar_t kFlyoutWindowClassName[]   = L"NetSpeedTaskbarFlyoutWnd";
inline constexpr wchar_t kMutexName[]               = L"Local\\NetSpeedTaskbar_SingleInstance";
inline constexpr wchar_t kTaskbarCreatedMsg[]       = L"TaskbarCreated";

// Registry persistence path (HKCU)
inline constexpr wchar_t kConfigRegistryPath[] = L"Software\\NetSpeedTaskbar";

// Registry value names
inline constexpr wchar_t kRegValDisplayMode[]      = L"DisplayMode";
inline constexpr wchar_t kRegValSpeedUnit[]        = L"SpeedUnit";
inline constexpr wchar_t kRegValFloatingPosX[]     = L"FloatingPosX";
inline constexpr wchar_t kRegValFloatingPosY[]     = L"FloatingPosY";
inline constexpr wchar_t kRegValRefreshInterval[]  = L"RefreshIntervalMs";
inline constexpr wchar_t kRegValLastActiveTab[]    = L"LastActiveTab";
inline constexpr wchar_t kRegValDashboardMode[]    = L"DashboardMode";
inline constexpr wchar_t kRegValSpeedVisibility[]  = L"SpeedVisibility";
inline constexpr wchar_t kRegValAppWindowX[]       = L"AppWindowX";
inline constexpr wchar_t kRegValAppWindowY[]       = L"AppWindowY";
inline constexpr wchar_t kRegValAppWindowWidth[]   = L"AppWindowWidth";
inline constexpr wchar_t kRegValAppWindowHeight[]  = L"AppWindowHeight";

// Timer & telemetry thresholds
inline constexpr UINT_PTR kTelemetryTimerId     = 1;
inline constexpr UINT_PTR kRecoveryTimerId      = 2;
inline constexpr int      kDefaultRefreshMs     = 1000;
inline constexpr int      kRecoveryIntervalMs   = 2000;
inline constexpr double   kMaxValidElapsedSec   = 5.0;

// Base DPI & geometry (at 96 DPI / 100% scale)
inline constexpr int      kBaseDpi                 = 96;
inline constexpr int      kBaseWidgetWidthPx       = 88;
inline constexpr int      kBaseWidgetHeightPx      = 36;
inline constexpr uint8_t  kFloatingOpacityAlpha    = 230;
inline constexpr int      kDefaultAppWindowWidth   = 700;
inline constexpr int      kDefaultAppWindowHeight  = 540;
inline constexpr int      kMinAppWindowWidth       = 520;
inline constexpr int      kMinAppWindowHeight      = 440;
inline constexpr int      kMaxAppWindowWidth       = 2400;
inline constexpr int      kMaxAppWindowHeight      = 1600;
inline constexpr int      kUnsetWindowCoord        = -2147483647 - 1; // INT32_MIN sentinel

// Transparency colour key (ADR-002: near-black to avoid ClearType/alpha artifacts)
inline constexpr COLORREF kTransparencyColorKey = RGB(1, 1, 1);

} // namespace netspeed::constants
