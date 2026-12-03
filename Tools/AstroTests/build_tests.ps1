# Builds and runs the standalone AstroCore tests with MSVC (no Unreal needed).
#
#   powershell -ExecutionPolicy Bypass -File Tools\AstroTests\build_tests.ps1 [-Config Debug] [-NoRun] [-Filter Orbit]
#
# Output: Intermediate\AstroTests\AstroTests.exe. Exit code is non-zero if the
# build or any test fails.
param(
    [ValidateSet('Release', 'Debug')]
    [string]$Config = 'Release',
    [switch]$NoRun,
    [string]$Filter = ''
)

$ErrorActionPreference = 'Stop'

$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$outDir = Join-Path $root 'Intermediate\AstroTests'
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) {
    throw 'vswhere.exe not found. Install Visual Studio 2022 with the C++ workload.'
}
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) {
    throw 'No Visual Studio installation with the x64 C++ tools was found.'
}
$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'

# The test cases live in the PlanetSimTests Unreal module so the same files also
# run as Unreal automation tests; this script only adds the standalone main().
$testCaseDir = Join-Path $root 'Source\PlanetSimTests\Private\AstroCore'
$vesselTestDir = Join-Path $root 'Source\PlanetSimTests\Private\VesselCore'
$terrainTestDir = Join-Path $root 'Source\PlanetSimTests\Private\TerrainCore'
$weatherTestDir = Join-Path $root 'Source\PlanetSimTests\Private\WeatherCore'
$engineTestDir = Join-Path $root 'Source\PlanetSimTests\Private\EngineCore'
$sources = @()
$sources += Get-ChildItem -Path (Join-Path $root 'Source\AstroCore\Private\Astro') -Filter '*.cpp'
$sources += Get-ChildItem -Path (Join-Path $root 'Source\VesselCore\Private\Vessel') -Filter '*.cpp'
$sources += Get-ChildItem -Path (Join-Path $root 'Source\TerrainCore\Private\Terrain') -Filter '*.cpp'
$sources += Get-ChildItem -Path (Join-Path $root 'Source\WeatherCore\Private\Weather') -Filter '*.cpp'
$sources += Get-ChildItem -Path (Join-Path $root 'Source\EngineCore\Private\Rocket') -Filter '*.cpp'
$sources += Get-ChildItem -Path $testCaseDir -Filter '*.cpp'
if (Test-Path $vesselTestDir) { $sources += Get-ChildItem -Path $vesselTestDir -Filter '*.cpp' }
if (Test-Path $terrainTestDir) { $sources += Get-ChildItem -Path $terrainTestDir -Filter '*.cpp' }
if (Test-Path $weatherTestDir) { $sources += Get-ChildItem -Path $weatherTestDir -Filter '*.cpp' }
if (Test-Path $engineTestDir) { $sources += Get-ChildItem -Path $engineTestDir -Filter '*.cpp' }
$sources += Get-Item -Path (Join-Path $PSScriptRoot 'TestMain.cpp')

$configFlags = if ($Config -eq 'Debug') { @('/Od', '/Zi', '/MDd', '/RTC1') } else { @('/O2', '/MD', '/DNDEBUG') }

# A response file avoids quoting problems with the space in the project path.
$rspLines = @('/nologo', '/std:c++20', '/EHsc', '/W4', '/WX', '/permissive-', '/utf-8', '/fp:precise') + $configFlags
$rspLines += '/I"' + (Join-Path $root 'Source\AstroCore\Public') + '"'
$rspLines += '/I"' + (Join-Path $root 'Source\VesselCore\Public') + '"'
$rspLines += '/I"' + (Join-Path $root 'Source\TerrainCore\Public') + '"'
$rspLines += '/I"' + (Join-Path $root 'Source\WeatherCore\Public') + '"'
$rspLines += '/I"' + (Join-Path $root 'Source\EngineCore\Public') + '"'
$rspLines += '/I"' + $testCaseDir + '"'
$rspLines += '/FeAstroTests.exe'
$rspLines += $sources | ForEach-Object { '"' + $_.FullName + '"' }
$rspPath = Join-Path $outDir 'build.rsp'
Set-Content -Path $rspPath -Value $rspLines -Encoding ASCII

$batPath = Join-Path $outDir 'build.bat'
$bat = @"
@echo off
set "PATH=$(Split-Path $vswhere);%PATH%"
call "$vcvars" >nul || exit /b 1
cd /d "$outDir" || exit /b 1
cl @build.rsp
"@
Set-Content -Path $batPath -Value $bat -Encoding ASCII

Write-Host "Building AstroTests ($Config)..."
& cmd.exe /c $batPath
if ($LASTEXITCODE -ne 0) {
    Write-Host 'Build failed.' -ForegroundColor Red
    exit $LASTEXITCODE
}

if ($NoRun) {
    exit 0
}

$exe = Join-Path $outDir 'AstroTests.exe'
if ($Filter) {
    & $exe $Filter
} else {
    & $exe
}
exit $LASTEXITCODE
