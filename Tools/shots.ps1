# Captures named game screenshots for visual checks (Saved/Shots/<name>.png).
#
#   powershell -ExecutionPolicy Bypass -File Tools\shots.ps1 liftoff vacuum reentry
#
# Each shot starts the game in flight with Orbiter 2 on the pad, runs console
# commands two seconds in, and saves a screenshot after the delay. Delays count
# game time, so time warp makes them pass faster than real time. Shots are
# 1600x900 unless PLANETSIM_SHOT_RES is set (e.g. 1920x1080 for frame budgets), at the
# Medium preset unless PLANETSIM_SHOT_QUALITY is set (0-3). The logged frame time is the
# mean over the two seconds before the shot; PLANETSIM_SHOT_PROFILE=1 also logs a GPU
# profile (ProfileGPU) to Saved/Logs/PlanetSim.log.
param([Parameter(ValueFromRemainingArguments = $true)][string[]]$Names)

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$editor = $null
foreach ($candidate in @($env:PLANETSIM_UE_ROOT, 'G:\UE\UE_5.8', 'C:\Program Files\Epic Games\UE_5.8')) {
    if ($candidate -and (Test-Path (Join-Path $candidate 'Engine\Binaries\Win64\UnrealEditor.exe'))) {
        $editor = Join-Path $candidate 'Engine\Binaries\Win64\UnrealEditor.exe'
        break
    }
}
if (-not $editor) { throw 'Unreal Editor not found; set PLANETSIM_UE_ROOT.' }

$shots = [ordered]@{
    'pad'            = @{ Commands = ''; Delay = 8 }
    'padclose'       = @{ Commands = 'PsCameraFocus 12;PsCamera 30 8 35;PsHud 0'; Delay = 25 }
    'hangar'         = @{ Commands = ''; Delay = 8; Mode = 'hangar' }
    'liftoff'        = @{ Commands = 'PsAscent 200;PsCamera 120 -4 40;PsHud 0'; Delay = 9 }
    'ascent'         = @{ Commands = 'PsAscent 200;PsWarp 3'; Delay = 150 }
    'plumeclose'     = @{ Commands = 'PsAscent 200;PsCameraFocus -45;PsCamera 55 -4 70;PsHud 0'; Delay = 7 }
    'maxq'           = @{ Commands = 'PsAscent 200;PsWarp 2;PsCameraFocus -10;PsCamera 70 -4 60'; Delay = 44 }
    'plume20km'      = @{ Commands = 'PsAscent 200;PsWarp 3;PsCameraFocus -50;PsCamera 90 -6 60;PsHud 0'; Delay = 105 }
    'vacuum'         = @{ Commands = 'PsOrbit 300;PsStage;PsStage;PsThrottle 1;PsCamera 90 10 60;PsHud 0'; Delay = 6 }
    'map'            = @{ Commands = 'PsOrbit 200;PsMoonTransfer 100;PsMap'; Delay = 10 }
    'reentry'        = @{ Commands = 'PsCraft Capsule;PsReentry 7800 -1.2;PsStage;PsWarp 3;PsCamera 60 10 100'; Delay = 380 }
    'lunarreturn'    = @{ Commands = 'PsCraft Capsule;PsReentry 11000 -6;PsStage;PsWarp 3;PsCamera 60 10 100'; Delay = 150 }
    'chute'          = @{ Commands = 'PsCraft Capsule;PsReentry 7800 -1.2;PsStage;PsWarp 3'; Delay = 700 }
    'earthorbit'     = @{ Commands = 'PsOrbit 400;PsCamera 40 25 200;PsHud 0'; Delay = 8 }
    'cumulus'        = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather cumulus 300 0;PsCamera 70 -12 40;PsHud 0'; Delay = 10 }
    'cumulustop'     = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather cumulus 4000 0;PsCamera 70 10 40;PsHud 0'; Delay = 10 }
    'storm'          = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather storm 2500 0;PsCamera 90 -8 0;PsHud 0'; Delay = 10 }
    'stormhigh'      = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather storm 12000 0;PsCamera 90 4 0;PsHud 0'; Delay = 10 }
    'deck'           = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather deck 3500 0;PsCamera 60 15 40;PsHud 0'; Delay = 10 }
    'sunset'         = @{ Commands = 'ps.HoverVessel 1;PsLandSunlit Earth 3 1500;PsCamera 80 -4 0;PsCameraBearing 270;PsHud 0'; Delay = 10 }
    'sunsetback'     = @{ Commands = 'ps.HoverVessel 1;PsLandSunlit Earth 3 1500;PsCamera 80 -4 0;PsCameraBearing 90;PsHud 0'; Delay = 10 }
    'dusk'           = @{ Commands = 'ps.HoverVessel 1;PsLandSunlit Earth -3 1500;PsCamera 80 -4 0;PsCameraBearing 270;PsHud 0'; Delay = 10 }
    'terminator'     = @{ Commands = 'ps.HoverVessel 1;PsLandSunlit Earth -6 400000;PsCamera 60 25 0;PsCameraBearing 270;PsHud 0'; Delay = 10 }
    'nightside'      = @{ Commands = 'ps.HoverVessel 1;PsLandSunlit Earth -25 400000;PsCamera 60 20 0;PsCameraBearing 270;PsHud 0'; Delay = 10 }
    'front'          = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather front 600 0;PsCamera 60 2 40;PsHud 0'; Delay = 10 }
    'hurricane'      = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather hurricane 700000 650;PsCamera 40 38 0;PsCameraBearing 335;PsHud 0'; Delay = 10 }
    'earthhigh'      = @{ Commands = 'PsOrbit 12000;PsCamera 30 0 0;PsLook Earth 0;PsHud 0'; Delay = 8 }
    'padterrain'     = @{ Commands = 'PsCamera 2500 25 90;PsHud 0'; Delay = 8 }
    'moonlanding'    = @{ Commands = 'PsCraft Lander;PsLand -3.0128 -23.4219 4;PsCamera 30 12 60;PsHud 0'; Delay = 10 }
    'moonhorizon'    = @{ Commands = 'PsCraft Lander;PsLand -3.0128 -23.4219 4;PsCamera 60 4 150;PsHud 0'; Delay = 10 }
    'moonorbit'      = @{ Commands = 'PsCraft Lander;PsLand -3.0128 -23.4219 12000;PsCamera 40 30 60;PsHud 0'; Delay = 8 }
    'mars'           = @{ Commands = 'PsOrbit 400;PsCamera 60 0 0;PsLook Mars 14;PsHud 0'; Delay = 8 }
    'marssurface'    = @{ Commands = 'PsCraft Lander;PsLandSunlit Mars 25 4;PsCamera 40 8 60;PsHud 0'; Delay = 10 }
    'marshorizon'    = @{ Commands = 'PsCraft Lander;PsLandSunlit Mars 12 4;PsCamera 60 3 200;PsHud 0'; Delay = 10 }
    'marsorbit'      = @{ Commands = 'PsCraft Lander;PsLandSunlit Mars 35 400000;PsCamera 30 18 120;PsHud 0'; Delay = 6 }
    'saturn'         = @{ Commands = 'PsCraft Lander;PsLandSunlit Saturn 40 400000000;PsCamera 30 0 0;PsLook Saturn 25;PsHud 0'; Delay = 25 }
    'jupiter'        = @{ Commands = 'PsCraft Lander;PsLandSunlit Jupiter 40 300000000;PsCamera 30 0 0;PsLook Jupiter 0;PsHud 0'; Delay = 6 }
    'menu'           = @{ Commands = ''; Delay = 8; Mode = 'menu' }
}
if (-not $Names -or $Names.Count -eq 0) { $Names = @($shots.Keys) }

foreach ($name in $Names) {
    if (-not $shots.Contains($name)) { Write-Host "Unknown shot '$name' (known: $($shots.Keys -join ', '))"; continue }
    $shot = $shots[$name]
    $file = Join-Path $root "Saved\Shots\$name.png"
    $mode = if ($shot.Mode) { $shot.Mode } else { 'flight' }
    $resolution = if ($env:PLANETSIM_SHOT_RES) { $env:PLANETSIM_SHOT_RES.Split('x') } else { @('1600', '900') }
    $arguments = @("`"$root\PlanetSim.uproject`"", "/Engine/Maps/Entry?mode=$($mode)?craft=Orbiter2", '-game', '-windowed', "-ResX=$($resolution[0])", "-ResY=$($resolution[1])",
        '-unattended', "-PsScreenshot=`"$file`"", "-PsScreenshotDelay=$($shot.Delay)")
    if ($env:PLANETSIM_SHOT_PROFILE -eq '1') { $arguments += '-PsProfileGPU' }
    # Scenes placed in mid-air pause once set up, so the shot shows the clouds, not the fall.
    if ($shot.PauseAt) { $arguments += "-PsPauseAt=$($shot.PauseAt)" }
    # Shots use the Medium preset (the GTX 1060 budget) unless PLANETSIM_SHOT_QUALITY says otherwise.
    $quality = if ($env:PLANETSIM_SHOT_QUALITY) { $env:PLANETSIM_SHOT_QUALITY } else { '1' }
    $commands = "PsQuality $quality" + $(if ($shot.Commands) { ";$($shot.Commands)" } else { '' })
    # Extra console commands for experiments (e.g. PLANETSIM_SHOT_EXTRA='r.VolumetricRenderTarget.Mode 1').
    if ($env:PLANETSIM_SHOT_EXTRA) { $commands += ";$($env:PLANETSIM_SHOT_EXTRA)" }
    $arguments += "-PsCommands=`"$commands`""
    $process = Start-Process -FilePath $editor -ArgumentList $arguments -PassThru
    if (-not $process.WaitForExit(600000)) { $process.Kill(); Write-Host "$name : timed out" ; continue }
    $timing = Select-String -Path (Join-Path $root 'Saved\Logs\PlanetSim.log') -Pattern 'Frame .* ms' | Select-Object -Last 1
    Write-Host "$name : $file $(if ($timing) { $timing.Line.Substring($timing.Line.IndexOf('Frame')) })"
}
