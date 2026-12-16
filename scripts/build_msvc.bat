@echo off
setlocal

REM Direct MSVC x64 Release build matching SADD Section 8 specification.
REM Run from a "x64 Native Tools Command Prompt for VS 2022".

if not exist build\msvc mkdir build\msvc

echo [1/3] Compiling Win32 resources (manifest + VersionInfo)...
rc /nologo /DNDEBUG /I resources /fo build\msvc\NetSpeedTaskbar.res resources\NetSpeedTaskbar.rc
if errorlevel 1 exit /b 1
rc /nologo /DNDEBUG /I resources /fo build\msvc\netspeed-ctl.res resources\netspeed-ctl.rc
if errorlevel 1 exit /b 1

echo [2/3] Compiling and linking NetSpeedTaskbar.exe...
cl /nologo /std:c++17 /O2 /MT /EHsc /W4 ^
    /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
    /I include /I resources ^
    /Fo:build\msvc\ ^
    /Fe:build\msvc\NetSpeedTaskbar.exe ^
    src\main.cpp ^
    src\app\AppController.cpp ^
    src\cli\DashboardStats.cpp ^
    src\config\ConfigManager.cpp ^
    src\taskbar\TaskbarDocker.cpp ^
    src\telemetry\TelemetryEngine.cpp ^
    src\ui\FlyoutMenu.cpp ^
    src\ui\WidgetRenderer.cpp ^
    build\msvc\NetSpeedTaskbar.res ^
    /link /SUBSYSTEM:WINDOWS /MANIFEST:NO ^
    iphlpapi.lib dwmapi.lib user32.lib gdi32.lib advapi32.lib

if errorlevel 1 exit /b 1

echo [3/3] Compiling and linking netspeed-ctl.exe...
cl /nologo /std:c++17 /O2 /MT /EHsc /W4 ^
    /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
    /I include /I resources ^
    /Fo:build\msvc\ ^
    /Fe:build\msvc\netspeed-ctl.exe ^
    src\cli\main_cli.cpp ^
    src\cli\DashboardStats.cpp ^
    src\cli\SparklineRenderer.cpp ^
    src\cli\ConsoleSession.cpp ^
    src\cli\CommandCenter.cpp ^
    src\app\AppController.cpp ^
    src\config\ConfigManager.cpp ^
    src\taskbar\TaskbarDocker.cpp ^
    src\telemetry\TelemetryEngine.cpp ^
    src\ui\FlyoutMenu.cpp ^
    src\ui\WidgetRenderer.cpp ^
    build\msvc\netspeed-ctl.res ^
    /link /SUBSYSTEM:CONSOLE ^
    iphlpapi.lib dwmapi.lib user32.lib gdi32.lib advapi32.lib

if errorlevel 1 exit /b 1

echo Build succeeded:
echo   - build\msvc\NetSpeedTaskbar.exe
echo   - build\msvc\netspeed-ctl.exe
endlocal
