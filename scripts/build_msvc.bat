@echo off
setlocal

REM Direct MSVC x64 Release build matching SADD Section 8 specification.
REM Run from a "x64 Native Tools Command Prompt for VS 2022".
REM Automatically reads version from package.json and outputs to build\vX.Y.Z\msvc\.

for /f "usebackq delims=" %%V in (`powershell -NoProfile -Command "(Get-Content package.json -Raw | ConvertFrom-Json).version"`) do set APP_VER=%%V
if "%APP_VER%"=="" set APP_VER=1.1.0
set OUT_DIR=build\v%APP_VER%\msvc

if not exist "%OUT_DIR%" mkdir "%OUT_DIR%"

echo [1/3] Compiling Win32 resources (v%APP_VER% manifest + VersionInfo)...
rc /nologo /DNDEBUG /I resources /fo "%OUT_DIR%\NetSpeedTaskbar.res" resources\NetSpeedTaskbar.rc
if errorlevel 1 exit /b 1
rc /nologo /DNDEBUG /I resources /fo "%OUT_DIR%\netspeed-ctl.res" resources\netspeed-ctl.rc
if errorlevel 1 exit /b 1

echo [2/3] Compiling and linking NetSpeedTaskbar.exe...
cl /nologo /std:c++17 /O2 /MT /EHsc /W4 ^
    /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
    /I include /I resources ^
    /Fo:"%OUT_DIR%\\" ^
    /Fe:"%OUT_DIR%\NetSpeedTaskbar.exe" ^
    src\main.cpp ^
    src\app\AppController.cpp ^
    src\cli\DashboardStats.cpp ^
    src\config\ConfigManager.cpp ^
    src\taskbar\TaskbarDocker.cpp ^
    src\telemetry\HostLookupStore.cpp ^
    src\telemetry\NetworkActivityMonitor.cpp ^
    src\telemetry\TelemetryEngine.cpp ^
    src\todo\TodoStore.cpp ^
    src\ui\FlyoutMenu.cpp ^
    src\ui\WidgetRenderer.cpp ^
    "%OUT_DIR%\NetSpeedTaskbar.res" ^
    /link /SUBSYSTEM:WINDOWS /MANIFEST:NO ^
    iphlpapi.lib ws2_32.lib dwmapi.lib user32.lib gdi32.lib advapi32.lib

if errorlevel 1 exit /b 1

echo [3/3] Compiling and linking netspeed-ctl.exe...
cl /nologo /std:c++17 /O2 /MT /EHsc /W4 ^
    /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
    /I include /I resources ^
    /Fo:"%OUT_DIR%\\" ^
    /Fe:"%OUT_DIR%\netspeed-ctl.exe" ^
    src\cli\main_cli.cpp ^
    src\cli\DashboardStats.cpp ^
    src\cli\SparklineRenderer.cpp ^
    src\cli\ConsoleSession.cpp ^
    src\cli\CommandCenter.cpp ^
    src\app\AppController.cpp ^
    src\config\ConfigManager.cpp ^
    src\taskbar\TaskbarDocker.cpp ^
    src\telemetry\HostLookupStore.cpp ^
    src\telemetry\NetworkActivityMonitor.cpp ^
    src\telemetry\TelemetryEngine.cpp ^
    src\todo\TodoStore.cpp ^
    src\ui\FlyoutMenu.cpp ^
    src\ui\WidgetRenderer.cpp ^
    "%OUT_DIR%\netspeed-ctl.res" ^
    /link /SUBSYSTEM:CONSOLE ^
    iphlpapi.lib ws2_32.lib dwmapi.lib user32.lib gdi32.lib advapi32.lib

if errorlevel 1 exit /b 1

echo Build succeeded (v%APP_VER%):
echo   - %OUT_DIR%\NetSpeedTaskbar.exe
echo   - %OUT_DIR%\netspeed-ctl.exe
endlocal
