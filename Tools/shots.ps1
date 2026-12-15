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
# profile (ProfileGPU) to Saved/Logs/PlanetSim.log, PLANETSIM_SHOT_EXTRA adds console commands,
# PLANETSIM_SHOT_DELAY changes the delay, PLANETSIM_SHOT_MACH makes the shot wait, from the
# delay on, for that Mach number, and PLANETSIM_SHOT_LATE runs console commands three seconds before it.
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
    'capsule'        = @{ Commands = 'PsOrbit 150;PsCameraFocus 28;PsCamera 10 12 30;PsHud 0'; Delay = 8 }
    'interstage'     = @{ Commands = 'PsOrbit 150;PsCameraFocus 19;PsCamera 14 8 30;PsHud 0'; Delay = 8 }
    'cluster'        = @{ Commands = 'PsOrbit 150;PsCameraFocus -24.5;PsCamera 9 -28 30;PsHud 0'; Delay = 8 }
    'gimbal'         = @{ Commands = 'PsOrbit 150;PsStage;PsThrottle 1;PsTurn 1 0 0;PsCameraFocus -24.5;PsCamera 9 -18 30;PsHud 0'; Delay = 4 }
    'upperengine'    = @{ Commands = 'PsOrbit 150;PsStage;PsStage;PsThrottle 1;PsCameraFocus -7;PsCamera 12 -12 30;PsHud 0'; Delay = 20 }
    'marslander'     = @{ Commands = 'PsCraft MarsLander;PsOrbit 150;PsCamera 22 10 30;PsHud 0'; Delay = 8 }
    'legsin'         = @{ Commands = 'PsCraft Lander;PsOrbit 150;PsLegs 0;PsCamera 16 -10 30;PsHud 0'; Delay = 8 }
    'canopy'         = @{ Commands = 'PsCraft Capsule;PsLandSunlit Earth 40 2500;PsStage;PsCameraFocus 24;PsCamera 75 -14 30;PsHud 0'; Delay = 16 }
    'lander'         = @{ Commands = 'PsCraft Lander;PsOrbit 150;PsCamera 16 -10 30;PsHud 0'; Delay = 8 }
    'liftoff'        = @{ Commands = 'PsAscent 200;PsCamera 120 -4 40;PsHud 0'; Delay = 12 }
    'ignition'       = @{ Commands = 'PsPadTime 25 1 0.5;PsAscent 200;PsCameraFocus -25;PsCamera 75 6 35;PsHud 0'; Delay = 6 }
    'padfire'        = @{ Commands = 'PsPadTime 25 1 0.5;PsAscent 200;PsCameraFocus -20;PsCamera 160 8 20;PsHud 0'; Delay = 10 }
    'padfirenight'   = @{ Commands = 'PsPadTime -12 0 0.5;PsAscent 200;PsCameraFocus -20;PsCamera 160 8 20;PsHud 0'; Delay = 10 }
    'vents'          = @{ Commands = 'PsPadTime 25 1 0.5;PsCameraFocus 12;PsCamera 34 4 20;PsHud 0'; Delay = 10 }
    'ascent'         = @{ Commands = 'PsAscent 200;PsWarp 3'; Delay = 150 }
    'plumeclose'     = @{ Commands = 'PsAscent 200;PsCameraFocus -45;PsCamera 55 -4 70;PsHud 0'; Delay = 10 }
    'maxq'           = @{ Commands = 'PsAscent 200;PsWarp 2;PsCameraFocus -10;PsCamera 70 -4 60'; Delay = 45 }
    'plume20km'      = @{ Commands = 'PsAscent 200;PsWarp 3;PsCameraFocus -50;PsCamera 90 -6 60;PsHud 0'; Delay = 106 }
    'vacuum'         = @{ Commands = 'PsOrbit 150;PsStage;PsStage;PsThrottle 1;PsCamera 90 10 60;PsHud 0'; Delay = 6 }
    'map'            = @{ Commands = 'PsOrbit 110;PsMoonTransfer 40;PsMap'; Delay = 10 }
    'reentry'        = @{ Commands = 'PsCraft Capsule;PsReentry 3415 -2.2;PsStage;PsWarp 3;PsCamera 60 10 100'; Delay = 380 }
    'lunarreturn'    = @{ Commands = 'PsCraft Capsule;PsReentry 4840 -10.5;PsStage;PsWarp 3;PsCamera 60 10 100'; Delay = 150 }
    # The glow at its strongest: by day, by night, from the Moon, and a whole rocket broadside (compare with Saved/Shots/reentry_new.jpg).
    'reentryclose'   = @{ Commands = 'PsCraft Capsule;PsReentry 3415 -2.2 42;PsCameraFocus 1;PsCamera 12 12 60;PsHud 0'; Delay = 14 }
    'reentrynight'   = @{ Commands = 'PsPadTime -25 0 1;PsCraft Capsule;PsReentry 3415 -2.2 42;PsCameraFocus 1;PsCamera 14 4 110;PsHud 0'; Delay = 14 }
    'reentrymoon'    = @{ Commands = 'PsPadTime -25 0 1;PsCraft Capsule;PsReentry 4840 -6 42;PsCameraFocus 1;PsCamera 20 4 75;PsHud 0'; Delay = 14 }
    'reentryside'    = @{ Commands = 'PsPadTime -25 0 1;PsCraft Orbiter2;PsReentry 3415 -2.2 46 80;PsCamera 120 8 60;PsHud 0'; Delay = 14 }
    'chute'          = @{ Commands = 'PsCraft Capsule;PsReentry 3415 -2.2;PsStage;PsWarp 3'; Delay = 700 }
    'earthorbit'     = @{ Commands = 'PsOrbit 150;PsCamera 40 25 200;PsHud 0'; Delay = 8 }
    'cumulus'        = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather cumulus 300 0;PsCamera 70 -12 40;PsHud 0'; Delay = 10 }
    'cumulustop'     = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather cumulus 4000 0;PsCamera 70 10 40;PsHud 0'; Delay = 10 }
    'cirrus'         = @{ Commands = 'ps.HoverVessel 1;PsLandOn Earth -25.5 -26.5 300;PsCamera 70 -28 0;PsCameraBearing 100;PsHud 0'; Delay = 10 }
    'storm'          = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather storm 2500 0;PsCamera 90 -8 0;PsHud 0'; Delay = 10 }
    'stormhigh'      = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather storm 12000 0;PsCamera 90 4 0;PsHud 0'; Delay = 10 }
    'deck'           = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather deck 3500 0;PsCamera 60 15 40;PsHud 0'; Delay = 10 }
    'sunset'         = @{ Commands = 'ps.HoverVessel 1;PsLandSunlit Earth 3 1500;PsCamera 80 -4 0;PsCameraBearing 270;PsHud 0'; Delay = 10 }
    'sunsetback'     = @{ Commands = 'ps.HoverVessel 1;PsLandSunlit Earth 3 1500;PsCamera 80 -4 0;PsCameraBearing 90;PsHud 0'; Delay = 10 }
    'dusk'           = @{ Commands = 'ps.HoverVessel 1;PsLandSunlit Earth -3 1500;PsCamera 80 -4 0;PsCameraBearing 270;PsHud 0'; Delay = 10 }
    'terminator'     = @{ Commands = 'ps.HoverVessel 1;PsLandSunlit Earth -6 150000;PsCamera 60 25 0;PsCameraBearing 270;PsHud 0'; Delay = 10 }
    'sealow'         = @{ Commands = 'ps.HoverVessel 1;PsLandOn Earth 26.5 -73 30;PsCamera 60 4 0;PsCameraBearing 170;PsHud 0'; Delay = 12 }
    'seamid'         = @{ Commands = 'ps.HoverVessel 1;PsLandOn Earth 26.5 -73 3000;PsCamera 45 20 0;PsCameraBearing 170;PsHud 0'; Delay = 12 }
    'coast'          = @{ Commands = 'ps.HoverVessel 1;PsLandOn Earth 25 -77.8 25000;PsCamera 45 40 0;PsHud 0'; Delay = 15 }
    'seasunset'      = @{ Commands = 'ps.HoverVessel 1;PsLandOn Earth 35.5 18 30;PsCamera 60 4 0;PsCameraBearing 238;PsHud 0'; Delay = 12 }
    'seasunsethigh'  = @{ Commands = 'ps.HoverVessel 1;PsLandOn Earth 35.5 18 80000;PsCamera 60 25 0;PsCameraBearing 238;PsHud 0'; Delay = 12 }
    'shore'          = @{ Commands = 'ps.HoverVessel 1;PsLandOn Earth 28.6 -80.585 250;PsCamera 60 14 0;PsCameraBearing 315;PsHud 0'; Delay = 15 }
    # The home planet (PsLandLit: an afternoon with the Sun that high over the place, less cloud than the last number)
    'home_spine'     = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit 12 30 25 4500 0.6;PsCamera 30 12 0;PsCameraBearing 90;PsHud 0'; Delay = 15 }
    'home_ringsea'   = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit 38 -111 25 150000 0.4;PsCamera 30 70 0;PsCameraBearing 0;PsHud 0'; Delay = 15 }
    'home_crater'    = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit 51.3 -103 10 12000 0.5;PsCamera 30 14 0;PsCameraBearing 0;PsHud 0'; Delay = 15 }
    'home_volcano'   = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit 15.6 -95 30 2500 0.5;PsCamera 30 14 0;PsCameraBearing 0;PsHud 0'; Delay = 15 }
    'home_whitepeak' = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -3.6 52 30 3000 0.5;PsCamera 30 2 0;PsCameraBearing 0;PsHud 0'; Delay = 15 }
    'home_lake'      = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -36.9 126 25 1500 0.5;PsCamera 30 5 0;PsCameraBearing 0;PsHud 0'; Delay = 15 }
    'home_basin'     = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit 1.602 39.54 30 3500 0.4;PsCamera 30 25 0;PsCameraBearing 0;PsHud 0'; Delay = 15 }
    'home_plateau'   = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit 24.4 40 20 1000 0.5;PsCamera 30 8 0;PsCameraBearing 180;PsHud 0'; Delay = 15 }
    'home_canyon'    = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -30.45 -57 25 200 0.5;PsCamera 30 2 0;PsCameraBearing 180;PsHud 0'; Delay = 15 }
    'home_padhills'  = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit 28.5729 -80.70 25 120 0.4;PsCamera 30 3 0;PsCameraBearing 270;PsHud 0'; Delay = 15 }
    'home_hills'     = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -2 23 25 400 0.4;PsCamera 30 5 0;PsCameraBearing 0;PsHud 0'; Delay = 15 }
    'home_alps'      = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -42.5 -148.5 30 3500 0.4;PsCamera 30 6 0;PsCameraBearing 0;PsHud 0'; Delay = 15 }
    'home_dunes'     = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -23.1 -63.4 18 60 0.2;PsCamera 30 3 0;PsCameraBearing 200;PsHud 0'; Delay = 15 }
    'home_dunesair'  = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -23.1 -63.4 18 3000 0.2;PsCamera 30 35 0;PsCameraBearing 200;PsHud 0'; Delay = 15 }
    'home_sandnear'  = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -23.1 -63.4 25 6 0.2;PsCamera 14 40 0;PsCameraBearing 200;PsHud 0'; Delay = 15 }
    'home_trees'     = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -2 23 30 3 0.4;PsCamera 16 6 0;PsCameraBearing 0;PsHud 0'; Delay = 20 }
    'home_ferns'     = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -2 23 30 2 0.4;PsCamera 9 3 0;PsCameraBearing 120;PsHud 0'; Delay = 20 }
    'home_taiga'     = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -47.6 -75.6 25 3 0.4;PsCamera 16 6 0;PsCameraBearing 0;PsHud 0'; Delay = 20 }
    'home_taigaair'  = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -47.6 -75.6 25 300 0.4;PsCamera 30 12 0;PsCameraBearing 0;PsHud 0'; Delay = 20 }
    'home_treetops'  = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -2 23 30 150 0.4;PsCamera 30 12 0;PsCameraBearing 0;PsHud 0'; Delay = 20 }
    'home_forest'    = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -2 23 30 2000 0.4;PsCamera 30 15 0;PsCameraBearing 0;PsHud 0'; Delay = 15 }
    'home_forestfar' = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit -2 23 30 30000 0.4;PsCamera 30 30 0;PsCameraBearing 0;PsHud 0'; Delay = 15 }
    'citylights'     = @{ Commands = 'ps.HoverVessel 1;PsLandOn Earth 21.5 62.5 150000;PsCamera 40 45 0;PsHud 0'; Delay = 12 }
    'nightside'      = @{ Commands = 'ps.HoverVessel 1;PsLandSunlit Earth -25 150000;PsCamera 60 20 0;PsCameraBearing 270;PsHud 0'; Delay = 10 }
    'aurora'         = @{ Commands = 'ps.HoverVessel 1;PsAurora 0.5;PsCamera 60 -20 0;PsGoToWeather aurora 300 0;PsHud 0'; Delay = 12 }
    'auroraup'       = @{ Commands = 'ps.HoverVessel 1;PsAurora 0.5;PsLandOn Earth 77 105 300;PsCamera 60 -65 0;PsCameraBearing 180;PsHud 0'; Delay = 12 }
    'auroraorbit'    = @{ Commands = 'ps.HoverVessel 1;PsAurora 0.5;PsLandOn Earth 64 95 150000;PsCamera 60 16 0;PsCameraBearing 20;PsHud 0'; Delay = 12 }
    'aurorafar'      = @{ Commands = 'ps.HoverVessel 1;PsAurora 0.7;PsLandOn Earth 64 95 150000;PsCamera 6000000 50 0;PsCameraBearing 20;PsHud 0'; Delay = 12 }
    'auroramoving'   = @{ Commands = 'ps.HoverVessel 1;PsAurora 0.7;PsLandOn Earth 64 95 150000;PsCamera 6000000 50 0;PsCameraBearing 20;ps.CameraSpin 30;PsHud 0'; Delay = 12 }
    'aurorasouth'    = @{ Commands = 'ps.HoverVessel 1;PsAurora 0.7;PsLandOn Earth -50 105 150000;PsCamera 60 30 0;PsCameraBearing 170;PsHud 0'; Delay = 12 }
    'milkyway'       = @{ Commands = 'ps.HoverVessel 1;PsLandOn Earth -20 130 150000;PsCamera 30 -15 0;PsCameraBearing 150;PsHud 0'; Delay = 10 }
    'milkywayup'     = @{ Commands = 'ps.HoverVessel 1;PsLandSunlit Earth -40 1500;PsCamera 60 -35 0;PsCameraBearing 200;PsHud 0'; Delay = 12 }
    'eclipse'        = @{ Commands = 'ps.HoverVessel 1;PsEclipse total 3000 0;PsCamera 60 5 0;PsLook Sun 18;PsHud 0;fov 45'; Delay = 14 }
    'eclipsesky'     = @{ Commands = 'ps.HoverVessel 1;PsEclipse total 3000 0;PsCamera 70 -4 40;PsHud 0'; Delay = 14 }
    'eclipseorbit'   = @{ Commands = 'ps.HoverVessel 1;PsEclipse total 300000 0;PsCamera 60 70 0;PsHud 0'; Delay = 12 }
    'lunareclipse'   = @{ Commands = 'ps.HoverVessel 1;PsEclipse lunar 1200000 0;PsCamera 60 0 0;PsLook Moon 0;PsHud 0'; Delay = 12 }
    'bloodmoon'      = @{ Commands = 'PsCraft Lander;ps.HoverVessel 1;PsEclipse lunar 15000 0;PsCamera 40 25 0;PsHud 0'; Delay = 12 }
    'behindmoon'     = @{ Commands = 'PsCraft Lander;ps.HoverVessel 1;PsLandSunlit Moon -8 60000;PsCamera 40 15 0;PsCameraBearing 270;PsHud 0'; Delay = 12 }
    'earthshine'     = @{ Commands = 'PsCraft Lander;ps.HoverVessel 1;PsLandSunlit Moon -60 150000;PsCamera 40 25 0;PsHud 0'; Delay = 12 }
    'moonlight'      = @{ Commands = 'ps.HoverVessel 1;PsEclipse lunar 100000 -600;PsLandSunlit Earth -50 3500;PsCamera 60 10 40;PsHud 0'; Delay = 12 }
    'transonic'      = @{ Commands = 'PsAscent 200;PsWarp 2;PsCameraFocus 5;PsCamera 85 -4 70;PsHud 0'; Delay = 36; Mach = 0.99 }
    'shockwaves'     = @{ Commands = 'PsAscent 200;PsWarp 2;PsCameraFocus 0;PsCamera 140 8 70;PsHud 0'; Delay = 41; Mach = 1.5 }
    'front'          = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather front 600 0;PsCamera 60 2 40;PsHud 0'; Delay = 10 }
    'earthhigh'      = @{ Commands = 'PsOrbit 2400;PsCamera 80 0 0;PsLook Earth 26;PsHud 0'; Delay = 8 }
    'earthfar'       = @{ Commands = 'PsOrbit 9000;PsCamera 80 0 0;PsLook Earth 12;PsHud 0'; Delay = 8 }
    'cloudtops'      = @{ Commands = 'ps.HoverVessel 1;PsGoToWeather cumulus 35000 0;PsCamera 60 30 0;PsHud 0'; Delay = 10 }
    'complex'        = @{ Commands = 'PsCameraFocus -10;PsCamera 210 14 50;PsHud 0'; Delay = 25 }
    'complexlow'     = @{ Commands = 'PsCameraFocus -18;PsCamera 95 3 130;PsHud 0'; Delay = 25 }
    'table'          = @{ Commands = 'PsCameraFocus -26;PsCamera 34 18 60;PsHud 0'; Delay = 25 }
    'crewarm'        = @{ Commands = 'PsCameraFocus 22;PsCamera 34 12 60;PsHud 0'; Delay = 25 }
    'complexhigh'    = @{ Commands = 'PsCamera 900 28 60;PsHud 0'; Delay = 25 }
    'complexday'     = @{ Commands = 'PsPadTime 35 1 0.5;PsCameraFocus -10;PsCamera 210 14 130;PsHud 0'; Delay = 25 }
    'spacenight'     = @{ Commands = 'PsPadTime -8 0 0.6;PsCraft Capsule;ps.HoverVessel 1;PsSite -1980 -330 120;PsCamera 40 6 0;PsCameraBearing 300;PsHud 0'; Delay = 25 }
    'scrub'          = @{ Commands = 'PsPadTime 35 0 0.5;PsCraft Capsule;ps.HoverVessel 1;PsSite -830 -285 9;PsCamera 26 9 0;PsCameraBearing 165;PsHud 0'; Delay = 25 }
    'complexnight'   = @{ Commands = 'PsPadTime -8 0 0.6;PsCameraFocus -10;PsCamera 210 8 50;PsHud 0'; Delay = 25 }
    'complexdusk'    = @{ Commands = 'PsPadTime 2 0 0.6;PsCameraFocus -10;PsCamera 230 6 100;PsHud 0'; Delay = 25 }
    'spacecenter'    = @{ Commands = 'PsPadTime 40 1 0.5;PsCraft Capsule;ps.HoverVessel 1;PsSite -1980 -330 120;PsCamera 40 6 0;PsCameraBearing 300;PsHud 0'; Delay = 25 }
    'spacecenterup'  = @{ Commands = 'PsPadTime 40 1 0.5;PsCraft Capsule;ps.HoverVessel 1;PsSite -3500 1100 450;PsCamera 40 16 0;PsCameraBearing 112;PsHud 0'; Delay = 25 }
    'teststand'      = @{ Commands = 'PsPadTime 30 0 0.5;PsCraft Capsule;ps.HoverVessel 1;PsSite -1420 1790 30;PsCamera 30 4 0;PsCameraBearing 222;PsHud 0'; Delay = 25 }
    'padterrain'     = @{ Commands = 'PsCamera 2500 25 90;PsHud 0'; Delay = 8 }
    'moonlanding'    = @{ Commands = 'PsCraft Lander;PsLand -3.0128 -23.4219 4;PsCamera 30 12 60;PsHud 0'; Delay = 10 }
    'sunhigh'        = @{ Commands = 'PsCraft Capsule;ps.HoverVessel 1;PsLandLit 28.4 -74 20 28000 0.4;PsCamera 30 0 0;PsLook Sun 12;PsHud 0'; Delay = 12 }
    'moonsun'        = @{ Commands = 'PsCraft Lander;PsLand -3.0128 -23.4219 4;PsCamera 30 5 0;PsLook Sun 0;PsHud 0'; Delay = 10 }
    'moonhorizon'    = @{ Commands = 'PsCraft Lander;PsLand -3.0128 -23.4219 4;PsCamera 60 4 150;PsHud 0'; Delay = 10 }
    'moonorbit'      = @{ Commands = 'PsCraft Lander;PsLand -3.0128 -23.4219 12000;PsCamera 40 30 60;PsHud 0'; Delay = 8 }
    'mars'           = @{ Commands = 'PsOrbit 400;PsCamera 60 0 0;PsLook Mars 14;PsHud 0'; Delay = 8 }
    'marssurface'    = @{ Commands = 'PsCraft Lander;PsLandSunlit Mars 25 4;PsCamera 40 8 60;PsHud 0'; Delay = 10 }
    'marshorizon'    = @{ Commands = 'PsCraft Lander;PsLandSunlit Mars 12 4;PsCamera 60 3 200;PsHud 0'; Delay = 10 }
    'marsorbit'      = @{ Commands = 'PsCraft Lander;PsLandSunlit Mars 35 150000;PsCamera 30 18 120;PsHud 0'; Delay = 6 }
    'saturn'         = @{ Commands = 'PsCraft Lander;PsLandSunlit Saturn 40 400000000;PsCamera 30 0 0;PsLook Saturn 25;PsHud 0'; Delay = 25 }
    'jupiter'        = @{ Commands = 'PsCraft Lander;PsLandSunlit Jupiter 40 300000000;PsCamera 30 0 0;PsLook Jupiter 0;PsHud 0'; Delay = 6 }
    'lab'            = @{ Commands = ''; Delay = 14; Mode = 'enginelab?engine=custom_kestrel_booster' }
    'lababove'       = @{ Commands = 'PsLabLook 20 30 2 0'; Delay = 14; Mode = 'enginelab?engine=custom_kestrel_booster' }
    'labclose'       = @{ Commands = 'PsLabLook -40 8 0.4 0.25'; Delay = 14; Mode = 'enginelab?engine=custom_kestrel_booster' }
    'labback'        = @{ Commands = 'PsLabLook 200 6 1 0'; Delay = 14; Mode = 'enginelab?engine=custom_kestrel_booster' }
    'standready'     = @{ Commands = 'PsTest abort 0'; Delay = 25; Mode = 'teststand?engine=custom_kestrel_booster' }
    'standfire'      = @{ Commands = 'PsTest abort 0;PsTest start 0;PsTest run 4'; Delay = 25; Mode = 'teststand?engine=custom_kestrel_booster' }
    'standclose'     = @{ Commands = 'PsTest abort 0;PsTest start 0;PsTest run 4;PsCameraFocus -0.5;PsCamera 5 0 0;PsCameraBearing 182'; Delay = 25; Mode = 'teststand?engine=custom_kestrel_booster' }
    'standwide'      = @{ Commands = 'PsTest start 0;PsTest run 4;PsCameraFocus -8;PsCamera 75 6 0;PsCameraBearing 220'; Delay = 25; Mode = 'teststand?engine=custom_kestrel_booster' }
    'standnight'     = @{ Commands = 'PsTest night 1;PsTest start 0;PsTest run 4;PsCameraFocus -8;PsCamera 75 6 0;PsCameraBearing 220'; Delay = 25; Mode = 'teststand?engine=custom_kestrel_booster' }
    'standmethane'   = @{ Commands = 'PsTest start 0;PsTest run 4'; Delay = 25; Mode = 'teststand?engine=custom_swift_250' }
    'standhydrogen'  = @{ Commands = 'PsTest night 1;PsTest start 0;PsTest run 6'; Delay = 25; Mode = 'teststand?engine=custom_heron' }
    'standgoliath'   = @{ Commands = 'PsTest start 0;PsTest run 6'; Delay = 25; Mode = 'teststand?engine=custom_goliath' }
    'standgimbal'    = @{ Commands = 'PsTest start 0;PsTest run 4;PsTest gimbal 5'; Delay = 14; Mode = 'teststand?engine=custom_kestrel_booster' }
    'standfail'      = @{ Commands = 'PsTest abort 0;PsTest start 0'; Delay = 19; Mode = 'teststand?engine=custom_tern_vacuum' }
    'standcell'      = @{ Commands = 'PsTest altitude 40;PsTest start 0;PsTest run 4'; Delay = 25; Mode = 'teststand?engine=custom_tern_vacuum' }
    'menu'           = @{ Commands = 'PsMenuShot 0 0.5'; Delay = 25; Mode = 'menu?scene=0' }
    'menucape1'      = @{ Commands = 'PsMenuShot 1 0.5'; Delay = 25; Mode = 'menu?scene=0' }
    'menucape2'      = @{ Commands = 'PsMenuShot 2 0.5'; Delay = 25; Mode = 'menu?scene=0' }
    'menucape3'      = @{ Commands = 'PsMenuShot 3 0.5'; Delay = 25; Mode = 'menu?scene=0' }
    'menucape4'      = @{ Commands = 'PsMenuShot 4 0.5'; Delay = 25; Mode = 'menu?scene=0' }
    'menucape5'      = @{ Commands = 'PsMenuShot 5 0.5'; Delay = 25; Mode = 'menu?scene=0' }
    'menunight'      = @{ Commands = 'PsMenuShot 0 0.5'; Delay = 25; Mode = 'menu?scene=1' }
    'menunight1'      = @{ Commands = 'PsMenuShot 1 0.5'; Delay = 25; Mode = 'menu?scene=1' }
    'menunight2'      = @{ Commands = 'PsMenuShot 2 0.5'; Delay = 25; Mode = 'menu?scene=1' }
    'menunight4'      = @{ Commands = 'PsMenuShot 4 0.5'; Delay = 25; Mode = 'menu?scene=1' }
    'menuorbit'      = @{ Commands = 'PsMenuShot 0 0.5'; Delay = 20; Mode = 'menu?scene=2' }
    'menuorbit1'     = @{ Commands = 'PsMenuShot 1 0.5'; Delay = 20; Mode = 'menu?scene=2' }
    'menuorbit2'     = @{ Commands = 'PsMenuShot 2 0.5'; Delay = 20; Mode = 'menu?scene=2' }
    'menumoon'       = @{ Commands = 'PsMenuShot 0 0.5'; Delay = 20; Mode = 'menu?scene=3' }
    'menumoon1'      = @{ Commands = 'PsMenuShot 1 0.5'; Delay = 20; Mode = 'menu?scene=3' }
    'menumoon2'      = @{ Commands = 'PsMenuShot 2 0.5'; Delay = 20; Mode = 'menu?scene=3' }
    'menulaunch'     = @{ Commands = 'PsMenuShot 0 0.5;PsMenu launch'; Delay = 20; Mode = 'menu?scene=0' }
    'menumissions'   = @{ Commands = 'PsMenuShot 0 0.5;PsMenu missions'; Delay = 20; Mode = 'menu?scene=0' }
    'menuflights'    = @{ Commands = 'PsMenuShot 0 0.5;PsMenu flights'; Delay = 20; Mode = 'menu?scene=0' }
    'menusettings'   = @{ Commands = 'PsMenuShot 0 0.5;PsMenu settings'; Delay = 20; Mode = 'menu?scene=0' }
    'menudisplay'    = @{ Commands = 'PsMenuShot 0 0.5;PsMenu display'; Delay = 20; Mode = 'menu?scene=0' }
    'menusound'      = @{ Commands = 'PsMenuShot 0 0.5;PsMenu sound'; Delay = 20; Mode = 'menu?scene=0' }
    'menucontrols'   = @{ Commands = 'PsMenuShot 0 0.5;PsMenu controls'; Delay = 20; Mode = 'menu?scene=0' }
    'menucredits'    = @{ Commands = 'PsMenuShot 0 0.5;PsMenu credits'; Delay = 20; Mode = 'menu?scene=0' }
    'menucover'      = @{ Commands = 'PsMenuShot 0 0.5;PsMenu cover'; Delay = 12; Mode = 'menu?scene=0' }
    # The menu's pictures (Tools/pictures.py turns them into Data/UI/Pictures).
    'pic_orbit'      = @{ Commands = 'PsPadTime 14 1 0.5;PsAscent 200;PsCameraFocus -12;PsCamera 190 -2 320;PsHud 0;fov 60'; Delay = 26; Bare = $true; Quality = '3' }
    'pic_reentry'    = @{ Commands = 'PsCraft Capsule;PsReentry 3415 -2.2;PsStage;PsWarp 3;PsCameraFocus 1;PsCamera 15 -4 115;PsHud 0;r.MotionBlurQuality 0'; Delay = 380; Bare = $true }
    'pic_lunarreturn' = @{ Commands = 'PsCraft Capsule;PsReentry 4840 -10.5;PsStage;PsWarp 3;PsCameraFocus 1;PsCamera 15 10 55;PsHud 0;r.MotionBlurQuality 0'; Delay = 130; Bare = $true }
    'pic_flight'     = @{ Commands = 'PsPadTime 25 1 0.5;PsCraft FC-1;PsFly 420 190;PsThrottle 1;PsCamera 15 7 142;PsHud 0;fov 60'; Delay = 9; Bare = $true; Quality = '3' }
    'pic_landing'    = @{ Commands = 'PsPadTime 22 0 0.5;PsCraft FC-1;PsApproach 700;PsThrottle 0.35;PsCamera 26 4 172;PsHud 0;fov 60'; Delay = 3.5; Bare = $true; Quality = '3' }
    'pic_moon'       = @{ Commands = 'PsCraft Lander;ps.HoverVessel 1;PsLand -3.0128 -23.4219 120;PsStage;PsThrottle 0.5;PsCamera 22 12 240;PsHud 0;fov 60'; Delay = 12; Bare = $true }
    'pic_mars'       = @{ Commands = 'PsMenuShot 0 0.2'; Delay = 20; Bare = $true; Mode = 'menu?scene=2' }
    'pic_marsentry'  = @{ Commands = 'PsCraft MarsLander;PsStage;PsStage;ps.HoverVessel 1;PsLandSunlit Mars 30 260000;PsCamera 20 22 140;PsHud 0;fov 60'; Delay = 12; Bare = $true }
    'pic_pad'        = @{ Commands = 'PsMenuShot 1 0.5'; Delay = 25; Bare = $true; Quality = '3'; Mode = 'menu?scene=0' }
    'pic_hangar'     = @{ Commands = 'PsHangarLook 35 -9 34 -12'; Delay = 12; Bare = $true; Mode = 'hangar' }
    'pic_lab'        = @{ Commands = 'PsLabLook -40 8 0.75 0.1'; Delay = 14; Bare = $true; Mode = 'enginelab?engine=custom_kestrel_booster' }
    'pic_stand'      = @{ Commands = 'PsTest start 0;PsTest run 4;PsCameraFocus -1.5;PsCamera 9 2 0;PsCameraBearing 190;PsHud 0'; Delay = 25; Bare = $true; Mode = 'teststand?engine=custom_kestrel_booster' }
    # The FC-1 (PsPlane flaps airbrake wheelbrake parkingbrake help; PsFly height speed; PsView 0 behind, 1 cockpit, 2 round it).
    'plane'          = @{ Commands = 'PsPadTime 35 1 0.5;PsCraft FC-1'; Delay = 14 }
    'planecockpit'   = @{ Commands = 'PsPadTime 35 1 0.5;PsCraft FC-1;PsView 1'; Delay = 14 }
    'planeclose'     = @{ Commands = 'PsPadTime 35 1 0.5;PsCraft FC-1;PsCamera 13 6 50;PsHud 0'; Delay = 14 }
    'planeflight'    = @{ Commands = 'PsPadTime 35 1 0.5;PsCraft FC-1;PsFly 600 150;PsStick 0 0 0 0.8'; Delay = 8 }
    'planereheat'    = @{ Commands = 'PsPadTime 35 1 0.5;PsCraft FC-1;PsFly 600 200;PsThrottle 1;PsCamera 16 8 140;PsHud 0'; Delay = 9 }
    'planeapproach'  = @{ Commands = 'PsPadTime 35 1 0.5;PsCraft FC-1;PsApproach 1500;PsThrottle 0.4;PsView 1'; Delay = 7 }
    'planesettings'  = @{ Commands = 'PsCraft FC-1;PsMenu stick'; Delay = 12; PauseAt = 99 }
    'planehud'       = @{ Commands = 'PsPadTime 35 1 0.5;PsCraft FC-1;PsFly 1500 180;PsThrottle 0.75;PsView 1'; Delay = 5 }
    'planevapor'     = @{ Commands = 'PsPadTime 35 1 0.5;PsCraft FC-1;PsFly 800 328;PsThrottle 1;PsView 1'; Delay = 10 }
    'planepanel'     = @{ Commands = 'PsPadTime 35 1 0.5;PsCraft FC-1;PsFly 1500 180;PsThrottle 0.75;PsView 1;PsLookAround 0 -28'; Delay = 6 }
    'planevaporout'  = @{ Commands = 'PsPadTime 35 1 0.5;PsCraft FC-1;PsFly 800 328;PsThrottle 1;PsView 0;PsHud 0'; Delay = 4 }
    'planebelly'     = @{ Commands = 'PsPadTime 35 1 0.5;PsCraft FC-1;PsFly 600 140;PsThrottle 0.6;PsCamera 14 -35 60;PsHud 0'; Delay = 6 }
    # (PauseAt: the menu pauses the game, so the shot has to go by real time.)
    'pausemenu'      = @{ Commands = 'PsOrbit 150;PsMenu none'; Delay = 12; PauseAt = 99 }
    'pausesave'      = @{ Commands = 'PsOrbit 150;PsMenu save'; Delay = 12; PauseAt = 99 }
    'pausehangar'    = @{ Commands = 'PsMenu settings'; Delay = 12; PauseAt = 99; Mode = 'hangar' }
}
if (-not $Names -or $Names.Count -eq 0) { $Names = @($shots.Keys) }

foreach ($name in $Names) {
    if (-not $shots.Contains($name)) { Write-Host "Unknown shot '$name' (known: $($shots.Keys -join ', '))"; continue }
    $shot = $shots[$name]
    if ($env:PLANETSIM_SHOT_MACH) { $shot.Mach = $env:PLANETSIM_SHOT_MACH }
    # A longer wait before the shot, in seconds (e.g. to see whether terrain is still loading).
    if ($env:PLANETSIM_SHOT_DELAY) { $shot.Delay = [int]$env:PLANETSIM_SHOT_DELAY }
    $file = Join-Path $root "Saved\Shots\$name.png"
    $mode = if ($shot.Mode) { $shot.Mode } else { 'flight' }
    $resolution = if ($env:PLANETSIM_SHOT_RES) { $env:PLANETSIM_SHOT_RES.Split('x') } else { @('1600', '900') }
    $arguments = @("`"$root\PlanetSim.uproject`"", "/Engine/Maps/Entry?mode=$($mode)?craft=Orbiter2", '-game', '-windowed', "-ResX=$($resolution[0])", "-ResY=$($resolution[1])",
        '-unattended', "-PsScreenshot=`"$file`"", "-PsScreenshotDelay=$($shot.Delay)")
    if ($env:PLANETSIM_SHOT_PROFILE -eq '1') { $arguments += '-PsProfileGPU' }
    # Console commands three seconds before the shot (e.g. PLANETSIM_SHOT_LATE='ListTextures' for texture memory).
    if ($env:PLANETSIM_SHOT_LATE) { $arguments += "-PsLateCommands=`"$($env:PLANETSIM_SHOT_LATE)`"" }
    # From the delay on, wait until the vessel is at this Mach number (a slow GPU runs the game slower).
    if ($shot.Mach) { $arguments += "-PsShotMach=$($shot.Mach)" }
    if ($shot.Bare) { $arguments += '-PsNoUi' }  # without menus and panels
    # Scenes placed in mid-air pause once set up, so the shot shows the clouds, not the fall.
    if ($shot.PauseAt) { $arguments += "-PsPauseAt=$($shot.PauseAt)" }
    # Shots use the Medium preset (the GTX 1060 budget) unless PLANETSIM_SHOT_QUALITY says otherwise.
    $quality = if ($env:PLANETSIM_SHOT_QUALITY) { $env:PLANETSIM_SHOT_QUALITY } elseif ($shot.Quality) { $shot.Quality } else { '1' }
    $commands = "ps.Quality $quality" + $(if ($shot.Commands) { ";$($shot.Commands)" } else { '' })
    # Extra console commands for experiments (e.g. PLANETSIM_SHOT_EXTRA='r.VolumetricRenderTarget.Mode 1').
    if ($env:PLANETSIM_SHOT_EXTRA) { $commands += ";$($env:PLANETSIM_SHOT_EXTRA)" }
    $arguments += "-PsCommands=`"$commands`""
    $process = Start-Process -FilePath $editor -ArgumentList $arguments -PassThru
    if (-not $process.WaitForExit(600000)) { $process.Kill(); Write-Host "$name : timed out" ; continue }
    $timing = Select-String -Path (Join-Path $root 'Saved\Logs\PlanetSim.log') -Pattern 'Frame .* ms' | Select-Object -Last 1
    Write-Host "$name : $file $(if ($timing) { $timing.Line.Substring($timing.Line.IndexOf('Frame')) })"
}
