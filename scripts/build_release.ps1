param(
    [ValidateSet("", "major", "minor", "patch")]
    [string]$Bump = "",
    [string]$Version = "",
    [switch]$DebugBuild,
    [switch]$RunTests,
    [switch]$SkipGui,
    [switch]$SyncOnly
)

$ErrorActionPreference = "Stop"

$repoRoot     = Split-Path -Parent $PSScriptRoot
$packagePath  = Join-Path $repoRoot "package.json"
$resourcePath = Join-Path $repoRoot "resources\resource.h"
$cmakePath    = Join-Path $repoRoot "CMakeLists.txt"

if (-not (Test-Path $packagePath)) {
    throw "package.json not found at $packagePath"
}

$pkg = Get-Content -Path $packagePath -Raw | ConvertFrom-Json

function Parse-SemVer([string]$verStr) {
    if ($verStr -notmatch '^(\d+)\.(\d+)\.(\d+)$') {
        throw "Invalid SemVer '$verStr'. Expected MAJOR.MINOR.PATCH (e.g., 1.1.0)."
    }
    return @{
        Major = [int]$Matches[1]
        Minor = [int]$Matches[2]
        Patch = [int]$Matches[3]
    }
}

$cur = Parse-SemVer $pkg.version

if ($Version -ne "") {
    $cur = Parse-SemVer $Version
} elseif ($Bump -eq "major") {
    $cur.Major += 1; $cur.Minor = 0; $cur.Patch = 0
} elseif ($Bump -eq "minor") {
    $cur.Minor += 1; $cur.Patch = 0
} elseif ($Bump -eq "patch") {
    $cur.Patch += 1
}

$newVersion = "$($cur.Major).$($cur.Minor).$($cur.Patch)"
$versionTag = "v$newVersion"
$verFour    = "$newVersion.0"

# 1. Update package.json if version changed
if ($pkg.version -ne $newVersion) {
    $pkgText = Get-Content -Path $packagePath -Raw
    $pkgText = [regex]::Replace($pkgText, '("version"\s*:\s*)"[^"]+"', "`$1`"$newVersion`"", 1)
    [System.IO.File]::WriteAllText($packagePath, $pkgText, [System.Text.UTF8Encoding]::new($false))
    Write-Host "[version] Updated package.json -> $newVersion"
}

# 2. Sync resources/resource.h so Windows VS_VERSION_INFO matches package.json
if (Test-Path $resourcePath) {
    $resText = Get-Content -Path $resourcePath -Raw
    $resText = [regex]::Replace($resText, '(#define\s+VER_MAJOR\s+)\d+', "`${1}$($cur.Major)")
    $resText = [regex]::Replace($resText, '(#define\s+VER_MINOR\s+)\d+', "`${1}$($cur.Minor)")
    $resText = [regex]::Replace($resText, '(#define\s+VER_PATCH\s+)\d+', "`${1}$($cur.Patch)")
    $resText = [regex]::Replace($resText, '(#define\s+VER_FILEVERSION_STR\s+)"[^"]+"', "`${1}`"$verFour`"")
    $resText = [regex]::Replace($resText, '(#define\s+VER_PRODUCTVERSION_STR\s+)"[^"]+"', "`${1}`"$verFour`"")
    [System.IO.File]::WriteAllText($resourcePath, $resText, [System.Text.UTF8Encoding]::new($false))
    Write-Host "[version] Synced resources/resource.h -> $verFour"
}

# 3. Sync CMakeLists.txt project VERSION
if (Test-Path $cmakePath) {
    $cmakeText = Get-Content -Path $cmakePath -Raw
    $cmakeText = [regex]::Replace($cmakeText, '(VERSION\s+)\d+\.\d+\.\d+', "`${1}$newVersion", 1)
    [System.IO.File]::WriteAllText($cmakePath, $cmakeText, [System.Text.UTF8Encoding]::new($false))
    Write-Host "[version] Synced CMakeLists.txt -> $newVersion"
}

if ($SyncOnly) {
    Write-Host "[version] Sync complete for $versionTag (SyncOnly set; skipping compilation)."
    exit 0
}

# 4. Build directly into build/vX.Y.Z
$outDir = Join-Path "build" $versionTag
Write-Host "[build] Target version: $versionTag -> $outDir"

$mingwScript = Join-Path $PSScriptRoot "build_mingw.ps1"
$buildArgs = @{
    OutDir     = $outDir
    DebugBuild = [bool]$DebugBuild
    RunTests   = [bool]$RunTests
    SkipGui    = [bool]$SkipGui
}

& $mingwScript @buildArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# 5. Write build metadata manifest inside build/vX.Y.Z/build-info.json
$gitCommit = ""
try {
    $gitCommit = (& git rev-parse --short HEAD 2>$null).Trim()
} catch {
    $gitCommit = "unknown"
}

$artifacts = @{}
foreach ($bin in @($pkg.binaries.gui, $pkg.binaries.cli, $pkg.binaries.tests)) {
    $fullBin = Join-Path (Join-Path $repoRoot $outDir) $bin
    if (Test-Path $fullBin) {
        $item = Get-Item $fullBin
        $artifacts[$bin] = @{
            bytes       = $item.Length
            fileVersion = $item.VersionInfo.FileVersion
        }
    }
}

$buildInfo = [ordered]@{
    name        = $pkg.displayName
    version     = $newVersion
    tag         = $versionTag
    config      = if ($DebugBuild) { "Debug" } else { "Release" }
    commit      = $gitCommit
    builtAtUtc  = (Get-Date).ToUniversalTime().ToString("yyyy-MM-ddTHH:mm:ssZ")
    testsPassed = [bool]$RunTests
    artifacts   = $artifacts
}

$infoPath = Join-Path (Join-Path $repoRoot $outDir) "build-info.json"
[System.IO.File]::WriteAllText(
    $infoPath,
    ($buildInfo | ConvertTo-Json -Depth 4),
    [System.Text.UTF8Encoding]::new($false)
)
Write-Host "[build] Wrote $outDir\build-info.json"
