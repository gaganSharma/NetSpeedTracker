#pragma once

// Application version
#define VER_MAJOR 1
#define VER_MINOR 4
#define VER_PATCH 2
#define VER_BUILD 0

#define VER_FILEVERSION        VER_MAJOR,VER_MINOR,VER_PATCH,VER_BUILD
#define VER_PRODUCTVERSION     VER_MAJOR,VER_MINOR,VER_PATCH,VER_BUILD
#define VER_FILEVERSION_STR    "1.4.2.0"
#define VER_PRODUCTVERSION_STR "1.4.2.0"

// Shared Windows VersionInfo metadata
#define VER_COMPANYNAME_STR    "Gagan Sharma"
#define VER_PRODUCTNAME_STR    "NetSpeedTaskbar"
#define VER_LEGALCOPYRIGHT_STR "Copyright (C) 2026 Gagan Sharma"
#define VER_COMMENTS_STR       "Zero-dependency native C++17 Win32 network speed monitor"

// Application icon resource ID (lowest ID ensures Explorer uses it as the .exe icon)
#define IDI_APP_ICON            101

// Context menu command IDs
#define IDM_OPEN_FLYOUT         1000
#define IDM_MODE_DOCKED         1001
#define IDM_MODE_FLOATING       1002
#define IDM_UNIT_BYTES          1010
#define IDM_UNIT_BITS           1011
#define IDM_DASHBOARD_FLYOUT    1020
#define IDM_DASHBOARD_APPWINDOW 1021
#define IDM_VIS_BOTH            1030
#define IDM_VIS_DOWNLOAD        1031
#define IDM_VIS_UPLOAD          1032
#define IDM_EXIT                1099
