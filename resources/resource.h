#pragma once

// Application version
#define VER_MAJOR 1
#define VER_MINOR 0
#define VER_PATCH 0
#define VER_BUILD 0

#define VER_FILEVERSION        VER_MAJOR,VER_MINOR,VER_PATCH,VER_BUILD
#define VER_PRODUCTVERSION     VER_MAJOR,VER_MINOR,VER_PATCH,VER_BUILD
#define VER_FILEVERSION_STR    "1.0.0.0"
#define VER_PRODUCTVERSION_STR "1.0.0.0"

// Shared Windows VersionInfo metadata
#define VER_COMPANYNAME_STR    "Gagan Sharma"
#define VER_PRODUCTNAME_STR    "NetSpeedTaskbar"
#define VER_LEGALCOPYRIGHT_STR "Copyright (C) 2026 Gagan Sharma"
#define VER_COMMENTS_STR       "Zero-dependency native C++17 Win32 network speed monitor"

// Context menu command IDs
#define IDM_MODE_DOCKED        1001
#define IDM_MODE_FLOATING      1002
#define IDM_UNIT_BYTES         1010
#define IDM_UNIT_BITS          1011
// #define IDM_START_WITH_WINDOWS 1020 // Startup registration disabled
#define IDM_EXIT               1099
