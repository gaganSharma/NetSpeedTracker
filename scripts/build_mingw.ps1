param(
    [switch]$DebugBuild,
    [switch]$RunTests
)

$ErrorActionPreference = "Stop"

$buildDir = "build"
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
    "src/config/ConfigManager.cpp",
    "src/taskbar/TaskbarDocker.cpp",
    "src/telemetry/TelemetryEngine.cpp",
    "src/ui/WidgetRenderer.cpp"
)

$winLibs = @("-liphlpapi", "-ldwmapi", "-luser32", "-lgdi32", "-ladvapi32")
$linkFlags = @("-static-libgcc", "-static-libstdc++")

Write-Host "[1/3] Compiling Win32 resources..."
$resObj = Join-Path $objDir "NetSpeedTaskbar.res.o"
& windres -Iresources resources/NetSpeedTaskbar.rc -O coff -o $resObj
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "[2/3] Building NetSpeedTaskbar.exe..."
$appExe = Join-Path $buildDir "NetSpeedTaskbar.exe"
& g++ @commonFlags -municode -mwindows src/main.cpp @coreSources $resObj -o $appExe @linkFlags @winLibs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host "Built: $appExe"

if ($RunTests) {
    Write-Host "[3/3] Building and running unit tests..."
    $testExe = Join-Path $buildDir "netspeed_tests.exe"
    & g++ @commonFlags tests/test_main.cpp tests/test_telemetry.cpp @coreSources -o $testExe @linkFlags @winLibs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $testExe
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
