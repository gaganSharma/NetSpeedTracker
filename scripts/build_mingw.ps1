param(
    [switch]$DebugBuild,
    [switch]$RunTests,
    [switch]$SkipGui,
    [string]$OutDir = ""
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($OutDir)) {
    $pkgFile = Join-Path (Split-Path -Parent $PSScriptRoot) "package.json"
    if (Test-Path $pkgFile) {
        $pkgVer = (Get-Content $pkgFile -Raw | ConvertFrom-Json).version
        $OutDir = Join-Path "build" ("v" + $pkgVer)
    } else {
        $OutDir = "build"
    }
}

$buildDir = $OutDir
$objDir   = Join-Path $buildDir "obj"
New-Item -ItemType Directory -Force -Path $objDir | Out-Null

$optFlags = if ($DebugBuild) { @("-g", "-O0") } else { @("-O2", "-DNDEBUG") }
$commonFlags = @(
    "-std=c++17",
    "-Wall", "-Wextra", "-Wpedantic",
    "-DUNICODE", "-D_UNICODE", "-DWIN32_LEAN_AND_MEAN", "-DNOMINMAX",
    "-Iinclude", "-Iresources"
) + $optFlags

$coreSources = @(
    "src/app/AppController.cpp",
    "src/cli/DashboardStats.cpp",
    "src/config/ConfigManager.cpp",
    "src/taskbar/TaskbarDocker.cpp",
    "src/telemetry/HostLookupStore.cpp",
    "src/telemetry/NetworkActivityMonitor.cpp",
    "src/telemetry/TelemetryEngine.cpp",
    "src/todo/TodoStore.cpp",
    "src/ui/FlyoutMenu.cpp",
    "src/ui/WidgetRenderer.cpp"
)

$cliCoreSources = @(
    "src/cli/SparklineRenderer.cpp",
    "src/cli/ConsoleSession.cpp",
    "src/cli/CommandCenter.cpp"
)

$winLibs = @("-liphlpapi", "-lws2_32", "-ldwmapi", "-luser32", "-lgdi32", "-ladvapi32")
$linkFlags = @("-static-libgcc", "-static-libstdc++")

$rcDefines = if ($DebugBuild) { @("-D", "_DEBUG") } else { @("-D", "NDEBUG") }

if (-not $SkipGui) {
    Write-Host "[1/4] Compiling Win32 resources..."
    $resObj = Join-Path $objDir "NetSpeedTaskbar.res.o"
    & windres -Iresources @rcDefines resources/NetSpeedTaskbar.rc -O coff -o $resObj
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "[2/4] Building NetSpeedTaskbar.exe..."
    $appExe = Join-Path $buildDir "NetSpeedTaskbar.exe"
    & g++ @commonFlags -municode -mwindows src/main.cpp @coreSources $resObj -o $appExe @linkFlags @winLibs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    Write-Host "Built: $appExe"
}

Write-Host "[3/4] Building netspeed-ctl.exe..."
$cliResObj = Join-Path $objDir "netspeed-ctl.res.o"
& windres -Iresources @rcDefines resources/netspeed-ctl.rc -O coff -o $cliResObj
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$cliExe = Join-Path $buildDir "netspeed-ctl.exe"
& g++ @commonFlags -municode src/cli/main_cli.cpp @cliCoreSources @coreSources $cliResObj -o $cliExe @linkFlags @winLibs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host "Built: $cliExe"

if ($RunTests) {
    Write-Host "[4/4] Building and running unit tests..."
    $testExe = Join-Path $buildDir "netspeed_tests.exe"
    & g++ @commonFlags tests/test_main.cpp tests/test_telemetry.cpp tests/test_host_lookup.cpp tests/test_network_activity.cpp tests/test_cli.cpp tests/test_taskbar.cpp tests/test_renderer.cpp tests/test_flyout.cpp tests/test_todo.cpp tests/test_config.cpp tests/test_app.cpp @cliCoreSources @coreSources -o $testExe @linkFlags @winLibs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $testExe
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
