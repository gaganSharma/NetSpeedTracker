@echo off
setlocal EnableExtensions

REM Reads version and GUI executable name from package.json and launches the latest build.
set "ROOT_DIR=%~dp0"
set "PKG_JSON=%ROOT_DIR%package.json"

if not exist "%PKG_JSON%" (
    echo [ERROR] package.json not found at: %PKG_JSON%
    exit /b 1
)

for /f "usebackq tokens=1,2 delims=|" %%A in (`powershell -NoProfile -Command "$p = Get-Content -LiteralPath $env:PKG_JSON -Raw | ConvertFrom-Json; Write-Output ($p.version + '|' + $p.binaries.gui)"`) do (
    set "APP_VER=%%A"
    set "GUI_BIN=%%B"
)

if "%APP_VER%"=="" (
    echo [ERROR] Could not read version from package.json.
    exit /b 1
)
if "%GUI_BIN%"=="" set "GUI_BIN=NetSpeedTaskbar.exe"

set "EXE_PATH=%ROOT_DIR%build\v%APP_VER%\%GUI_BIN%"
if not exist "%EXE_PATH%" (
    set "EXE_PATH=%ROOT_DIR%build\v%APP_VER%\msvc\%GUI_BIN%"
)

if not exist "%EXE_PATH%" (
    echo [ERROR] Latest build v%APP_VER% not found:
    echo         %ROOT_DIR%build\v%APP_VER%\%GUI_BIN%
    echo Run scripts\build_release.ps1 to build v%APP_VER% first.
    exit /b 1
)

REM Stop any older running instance so the single-instance mutex does not block the latest build.
taskkill /IM "%GUI_BIN%" /F >nul 2>&1

echo Launching %GUI_BIN% (v%APP_VER%)...
start "" "%EXE_PATH%"
endlocal
exit /b 0
