# PlanetSim

A sandbox rocket building and spaceflight game in Unreal Engine 5.8, set in the real Solar System at 1:1 scale.

- Design: [docs/GDD.md](docs/GDD.md)
- Architecture: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- Third-party code: [ThirdParty/SebLague/NOTICE.md](ThirdParty/SebLague/NOTICE.md)
- Imagery and data credits: [ThirdParty/DATA_CREDITS.md](ThirdParty/DATA_CREDITS.md)

## Status
Phases 0–14 are built (Phase 8 without docking and rovers): project setup, the orbital core and universe, part-built vessels, the hangar (vehicle editor), the flight UI with the map view and maneuver nodes, the atmosphere (drag, reentry heating, heat shields, parachutes, splashdown), effects and sound (engine plumes that widen with altitude, smoke, reentry plasma, explosions, the vapour cone, procedural audio), planets (quadtree terrain from real Earth and Moon height data, Blue Marble and LROC colours, oceans with sun glint, a cloud shell, the star catalogue and the planets in the sky, scaled space), and the Solar System (Mars with MOLA terrain, Viking colours and a dusty sky; every planet drawn, Saturn's rings; interplanetary transfers; a Mars lander; a main menu), and a visual quality pass (a cinematic camera with bloom, lens flares and local exposure; ray-marched engine plumes with shock diamonds and Mach disks from the real nozzle physics; ray-marched reentry fire; a condensation collar at Mach 1; lit, billowing smoke; textured spacecraft with panel seams that soot up and char; ground detail on every body; relief maps that show craters from orbit; waves and surf on Earth's seas; graphics presets), and weather (a global weather model driving volumetric clouds: cumulus fields, stratocumulus decks, cumulonimbus towers with anvils, altostratus and cirrus; cyclones with fronts and comma clouds, tropical cyclones in season, the rain belt following the seasons; clouds that drift, evolve and cast shadows).
- Phase 11 (space realism) is built: the Sun (a diffraction starburst that fades behind planets, the vessel, air and cloud; no stars in a daylight sky), the sea (wind waves whose glitter matches from a boat and from orbit), coastlines with beaches and breakers, a sharper Earth, city lights on the night side, and rebuilt clouds (separate, torn cumulus with billows that shade each other, cirrus at every latitude, much less grain, a pattern that doesn't repeat), the aurora borealis and australis with the airglow on the limb, and sunlight coloured at each place, so ships are white in orbit and the Earth has its real colours. To come: the Milky Way, Earthshine, eclipse shadows.
- Phase 12 (parts overhaul) is built: every fixed part is a detailed model made by Blender scripts, tanks carry flanges, stringers, a cable tunnel and a feed line, an interstage hides the upper engine until it separates, nozzles glow and swing with the gimbal, the nine flames of the KL-9 merge, landing legs slide out (G) and parachutes open into striped canopies.
- Phase 13 (launch complex) is built: a pad with a flame trench, a launch table with hold-down arms, a service tower that fits the rocket and swings its arms back at liftoff, deluge water and steam, venting tanks, lightning masts, tanks and roads; a space center with the assembly building (the hangar is its high bay), launch control, the Engine Lab and the engine test stand; palms, pines and scrub; floodlights and street lamps at night. The arms really hold the rocket: press Space with the throttle up and the engines take 2.6 s to build their thrust, then it is let go (a rocket too heavy for its engines stays held).
- Phase 14 (Engine Lab and test stand) is built: design rocket engines from real parameters (propellants, cycle, thrust, chamber pressure, mixture ratio, expansion ratio and more), see at once what comes of them, save them as parts for the hangar, and fire them on the stand: sea level or altitude cell, throttle, gimbal, live read-outs, and failures if the design is too bold. Open it with **Engine Lab** on the main menu or in the hangar. Eight engines to start from are under **Open ..**.
- Test stand console: `PsTest <start|stop|throttle 0-1|altitude km|gimbal deg|night 0/1|speed 1-10|abort 0/1|run seconds>`. `PsLabLook <yaw> <pitch> <zoom> <height share>` places the Lab's camera.
- The launch site: `PsPadTime <sun elevation> <1 morning | 0 evening> <most cloud cover, 0: any>` moves the clock on until the Sun is that high over the pad on a clear enough day, and puts a new craft there; `PsSite <east m> <north m> <height m>` hangs the vessel in the air by the pad (with `ps.HoverVessel 1` it stays there).
- Weather: `PsGoToWeather <cumulus|storm|deck|front|hurricane> <height m> <km south>` takes you to a sunlit place with that weather (for `storm`, to clear air 60–120 km from the towers with the camera facing them and the Sun behind you; `hurricane` moves the clock on until the Sun is up over the strongest cyclone); `PsWeather <days>` shows the sky that many days ahead (`PsWeather 283.3`, then `PsGoToWeather hurricane 60000 75`: over the eye of a strong September hurricane); `PsCloudParam <name> <value>` tunes the cloud material live (Extinction, Albedo, MultiScattering, MultiScatteringOcclusion, MultiScatteringEccentricity); `ps.CloudViewSamples <n>` / `ps.CloudShadowSamples <n>` override the preset's cloud ray samples, `ps.CloudTraceKm <km>` how far rays go.
- The Sun and the night side: `ps.SunGlare <strength>` scales the starburst (1; 0 is off); `PsWorldParam CityLights <0-1>` sets how bright the city lights are (0.6). The aurora: `PsAurora <0-1>` sets how active it is (-1: what the date says), `ps.AuroraBrightness <x>` how bright; for a look, `PsAurora 0.5` then `PsGoToWeather aurora 300 0`, which finds a dark, clear place by the curtains.
- Eclipses: `PsEclipse <solar|total|lunar> <height m> <minutes later>` moves the clock to the next one (2027-02-06, a ring; the next total one is on 2027-08-02) and the vessel to the middle of it; `PsLook Sun 8` turns the camera to it. `ps.MilkyWay <x>` sets the Milky Way's brightness, `ps.NightLight <x>` that of moonlight and earthshine, `ps.Haze <x>` how hazy the Earth's air is (1 follows the weather), `ps.EclipseSky <x>` how much daylight is left in a total eclipse (0.035), `ps.HeatHaze <-1|0|1>` air that bends light behind engines and at shock waves (-1: High and Epic only; 1 needs `r.RefractionQuality 2`).
- Screenshot aids: `ps.HoverVessel 1` holds the active vessel still relative to the ground (mid-air views); `PsCameraBearing <deg>` turns the camera to look along a compass bearing; `PsLandSunlit Earth <sun elevation> <height m>` puts you where the Sun is that high (negative: past the terminator).
- Graphics presets: **Graphics** on the main menu cycles Low, Medium (the default, 8–16 ms a frame at 1080p on a GTX 1060), High and Epic; on Low and Medium the resolution drops for a moment when a frame would take too long; or `PsQuality 0-3` in flight, or the `ps.Quality` console variable. The choice is saved.
- `PsTurn <pitch> <yaw> <roll>` (-1 to 1 each; `PsTurn 0 0 0` lets go) holds the stick over, to see the nozzles swing.
- Cinematic shots: `PsCameraFocus <m>` moves the point the camera circles along the vessel (negative towards the engines), so `PsCameraFocus -40` then `PsCamera 55 -4 70` frames a booster's plume.
- The standalone game opens on the main menu (the Space Center): fly the rocket on the pad, open the hangar, continue from the quicksave, or start a mission to land on Mars or the Moon. Esc (F10 in the editor) returns to it from flight.
- Fly to Mars: choose **Mission: land on Mars** (or `PsCraft MarsLander` then `PsParking Mars`). In the map (M), press **Mars** in the planner to plan the transfer, stage once to light the transfer engine, **Warp to node** and **Execute**. On the way, plan a **Correct**ion (target periapsis 25 km) a month out and again two weeks before arrival, and once more inside Mars's SOI. Stage again to drop the transfer stage, hold retrograde, warp to the atmosphere and let the 9 m shield take the entry. Below about 12 km and 520 m/s stage again (shield off, parachute armed); near 1 km stage once more to light the descent engine and `PsCutChute`, then land.
- Press Play in the editor and a two-stage rocket ("Orbiter 2") stands on a pad in Florida on a 1:1 Earth.
- Fly it yourself with the navball, or press F8 for the ascent autopilot.
- Press M for the map. Click your orbit to add a maneuver node, drag its handles, or use the planners (circularize, transfer to the Moon, course correction, capture), then **Warp to node** and **Execute**.
- Press H to open the hangar, build or edit a rocket, and press Launch.
- F5 saves the flight, F9 loads it.
- Try a reentry: in the console (~) type `PsCraft Capsule`, then `PsReentry 7800 -1.2` (or `PsReentry 11000 -6` for a lunar return), stage to arm the parachute, and use physics warp (`.` up to 4x). `PsCraft CapsuleNoShield` shows what the heat shield is for.
- `Orbiter3` is Orbiter 2 with a recoverable capsule (heat shield and parachute).
- Land on the Moon: `PsCraft Lander`, then `PsLand -3.01 -23.42 300` hovers it 300 m above the Apollo 12 site (`PsLand 0.674 23.473 300` is Tranquility Base). Stage to light the descent engine and fly it down; the HUD shows the height above the ground.
- Look at the sky: `PsLook Mars 14` turns the camera towards Mars, 14° to the side of the vessel.
- Visit anywhere: `PsLandOn <body> <latitude> <longitude> <height m>` hovers the vessel above any body; `PsLandSunlit <body> <sun elevation> <height m>` picks a spot in afternoon light (`PsLandSunlit Saturn 40 400000000` for a look at the rings).

## Hangar controls
| Input | Action |
|---|---|
| Click a part in the left list | Pick it up |
| Left click | Place the held part (on a green node or a part's surface) / pick up a placed part with everything below it |
| Right click | Select a part (resize procedural parts, see its stage) / drop the held part |
| Esc, Delete | Drop the held part / delete the selected part |
| X / Shift+X | Radial symmetry 1, 2, 3, 4, 6, 8× |
| R / Shift+R | Rotate the held part 15° |
| Ctrl+Z / Ctrl+Y | Undo / redo |
| Right drag, wheel, middle drag | Orbit, zoom, move up/down |

## Engine Lab and test stand controls
| Input | Action |
|---|---|
| Right drag, wheel, middle drag | Turn, zoom, move up and down |
| F (Lab) | See the whole engine |
| Space (stand) | Start and stop the engine |
| Shift / Ctrl (stand) | Throttle up and down |

## Data
- `Data/Parts/custom/*.json`: engines saved in the Engine Lab (the design; the part and its model are made from it).
- `Data/Parts/*.json`: the part catalog (shape profile, mass, attach nodes, engine, tank, decoupler, command, heat-shield, parachute and leg modules; maximum temperature and crash tolerance).
- `Data/Crafts/*.craft.json`: craft designs, as a tree of parts with stages.
- `Data/Terrain/<Body>/`: heights on the six cube faces (`heights.r16`, 1537 × 1537 int16 per face) and `terrain.json` (resolution, height scale, probe heights for tests). Made by `Tools/Terrain/make_tiles.py` from the downloads in `Data/Raw` (not in git):
  - Moon: NASA SVS CGI Moon Kit, `ldem_16_uint.tif` (LRO LOLA, 16 px/deg) and `lroc_color_poles_8k.tif`.
  - Earth: NOAA ETOPO1 ice surface (3-arcminute subset from the ERDDAP `etopo180` dataset) and Blue Marble Next Generation, December (`world.200412.3x21600x10800.jpg`), as 4096 px faces.
  - Earth at night: NASA Black Marble 2016, 3 km, grey (`earth_lights/BlackMarble_2016_3km_gray_geo.tif`).
  - The Milky Way (downloaded, not used yet): NASA SVS Deep Star Maps 2020 (`milky_way/milkyway_2020_8k.exr`).
  - Mars: MGS MOLA MEGDR 16 px/deg (`megt90n000eb.img`, PDS Geosciences) and the USGS Viking global colour mosaic, 925 m (`Mars_Viking_ClrMosaic_global_925m.tif`).
  - Venus, Jupiter, Saturn, Neptune: NASA 3D Resources colour maps (small). Mercury and Uranus are procedural.
  - Clouds come from the weather model (WeatherCore); no cloud imagery is downloaded.
- `Data/Stars/bsc5.csv`: the Yale Bright Star Catalog (9,096 stars), from `bsc5.dat.gz`.
- Rebuilding the planet data: put the downloads in `Data/Raw/<folder>/` (see `make_tiles.py`), run `python -I Tools/Terrain/make_tiles.py`, then `Tools/ue.ps1 content` to import the face textures into `Content/PlanetSim/Bodies`. `make_tiles.py normals` bakes the relief maps (craters and ridges seen from afar) from `Data/Terrain` alone; `coast` makes the coast map, `earthcolor` only Earth's colour faces and `lights` the city lights.
- `Data/Terrain/Earth/coast.bin`: the distance to the coast near the shores, on a 2.4 km grid, from the colour map (git-lfs, 10.7 MB). Without it the coastline follows the coarser height data.
- The Sun's starburst and the sea's waves are baked too: `python -I Tools/Content/make_glare.py` and `make_waves.py` (into `Data/Raw/derived`), then `Tools/ue.ps1 content`. So is the Milky Way: `python Tools/Content/make_milkyway.py` (needs OpenCV) from `Data/Raw/milky_way/milkyway_2020_8k.exr`.
- `Tools/ue.ps1 content` rebuilds every material but imports only the textures whose source or settings changed (`Tools/Content/imports.json` remembers); delete an entry there to force an import.
- `Data/Weather/earth_climate.bin`: Earth's climate grid for the weather (land, elevation, distance to the coast, smoothed land, cool upwelling coasts), made by `make_tiles.py climate` from `Data/Terrain` alone.
- Cloud noise: `python -I Tools/Content/make_noise.py` bakes the 3D Perlin–Worley and Worley noise the clouds are carved from (into `Data/Raw/derived/Noise`), and `Tools/ue.ps1 content` turns it into volume textures.
- After editing `Shaders/Public/Clouds.ush` or running `Tools/ue.ps1 content`, run `Tools/warm_shaders.ps1` once: the cloud shaders take about 25 minutes to compile the first time, and the clouds stay hidden until they are ready. Shape the clouds in the offline viewer first, where a change takes a second: `python Tools/CloudLab/cloudlab.py --sheet look orbit cumulus storm cirrus` (pictures in `Intermediate/CloudLab`; see `docs/ARCHITECTURE.md`).
- Surface textures (spacecraft finishes, the launch site and ground detail): twenty CC0 sets from ambientCG (see `ThirdParty/ambientCG/NOTICE.md`) in `Data/Raw/ambientcg/<Set>/`; `python -I Tools/Content/make_textures.py` prepares them and `Tools/ue.ps1 content` imports them into `Content/PlanetSim/Surfaces`.
- Each part in `Data/Parts/*.json` has a `finish` (`paint`, `foam`, `metal`, `ablator`, `tiles` or `concrete`) that picks its material; `color` tints it. Engines can say how their nozzles look (`nozzleRadius`, `nozzleRing` and `nozzleRingRadius` for clusters, `nozzleTemperature` in K for bells that glow), and where they swing from (`gimbalZ` in m; the model is then in two files, `SM_<id>` and `SM_<id>_gimbal`), legs how far they slide in and how long that takes (`travel` in m, `moveTime` in s).
- Part models: `Tools/Blender/build_parts.py` (Blender 4.2, headless) models the fixed parts into `Data/Raw/derived/Parts`: `& "C:\Program Files\Blender Foundation\Blender 4.2\blender.exe" -b --factory-startup -P Tools\Blender\build_parts.py -- engine_kv980 --preview` (no ids: all of them; previews in `Intermediate/Parts`). Then `$env:PLANETSIM_ASSETS='parts'; Tools\ue.ps1 content`. A part without a model shows its profile turned round its axis.
- The launch site: `Tools/Blender/build_site.py` models it in the same way (`-- TowerStorey Vab --preview`; no ids: all of it, about two minutes), and `Data/Sites/cape.json` says where things stand. After moving roads, buildings or lamps there, run `python Tools/Content/make_site_ground.py`, which draws the ground map and the lamps' light and scatters the plants (`cape_plants.json`). Then `$env:PLANETSIM_ASSETS='site,terrain'; Tools\ue.ps1 content`.

## Flight controls
| Keys | Action |
|---|---|
| W/S, A/D, Q/E | Pitch, yaw, roll (on the pad, W tips the nose over to the east) |
| Shift / Ctrl, Z, X | Throttle up/down, full, cut |
| Space | Next stage |
| T | Toggle SAS (modes are the buttons beside the navball) |
| G | Landing legs out or in (they come out by themselves below 500 m on the way down) |
| , . / | Time warp down, up, stop |
| [ ] | Switch vessel |
| M | Map view |
| F5 / F9 | Quicksave / quickload |
| R | Relaunch |
| H | Back to the hangar |
| F8 | Ascent autopilot to 200 km |
| F6 | Cheat: jump to a 400 km orbit |
| F7 | Cheat: jump onto a lunar transfer |
| F1, F3 | Hide the UI, frame debug info |
| Right mouse drag, wheel | Orbit camera, zoom |

Click the speed box above the navball to switch between surface, orbit and target speed.

## Map view
| Input | Action |
|---|---|
| Right mouse drag, wheel | Rotate, zoom |
| Tab | Focus the vessel, Earth or the Moon |
| Click an orbit | Add a maneuver node there |
| Drag a node handle | Change prograde (yellow), normal (purple) or radial (cyan) Δv; the farther you pull, the faster it changes |
| Delete | Delete the selected node |

The node panel (top right) edits the selected node in steps, shows the burn time and the resulting orbit and encounter, and has **Execute** (the node autopilot flies it), **Warp to node** and the planners. The tracking list (left) lets you fly or target any vessel, and target or focus the Moon.

Console commands (~): `PsOrbit <km>`, `PsMoon`, `PsMoonTransfer <periapsis km>`, `PsExecuteNode`, `PsWarpToNode`, `PsMap`, `PsSave <name>`, `PsLoad <name>`, `PsWarp <index>`, `PsAscent <km>`, `PsRelaunch`, `PsCraft <name>` (relaunch with another craft), `PsReentry <m/s> <flight-path degrees>`, `PsStage`, `PsThrottle <0-1>`, `PsCamera <distance m> <pitch> <yaw>`, `PsHud <0|1>`, `PsLand <latitude> <longitude> <height m>` (Moon), `PsLandOn <body> <lat> <lon> <height m>`, `PsLandSunlit <body> <sun elevation> <height m>`, `PsLook <body> <offset degrees>`, `PsParking <planet>` (parking orbit lined up with the next transfer window), `PsCutChute`, `PsWorldParam <name> <value>` (a look constant shared by the planet materials).

## Prerequisites
- Unreal Engine 5.8
- Visual Studio 2022 17.14+ with the "Game development with C++" workload and a Windows SDK
- git + git-lfs

## Modules
| Module | Type | Purpose |
|---|---|---|
| `AstroCore` | Runtime | Plain C++20 orbital maths, no Unreal types |
| `VesselCore` | Runtime | Plain C++20 vessel logic: parts, crafts, mass, fuel flow, staging |
| `TerrainCore` | Runtime | Plain C++20 planet surfaces: cube-sphere mapping, height maps, noise and craters, quadtree, chunk meshes |
| `WeatherCore` | Runtime | Plain C++20 weather of the Earth, as a function of time |
| `EngineCore` | Runtime | Plain C++20 rocket engine design: combustion, cycles, masses, test runs, models |
| `PlanetSimShaders` | Runtime (PostConfigInit) | Maps `Shaders/` to the virtual path `/PlanetSim` |
| `PlanetSim` | Runtime (primary) | The game; `Universe/AstroConversions.h` converts AstroCore ↔ Unreal space |
| `PlanetSimEditor` | Editor | Editor tools (later phases) |
| `PlanetSimTests` | Editor | Automation tests, including the shared AstroCore cases |

## Working with the Unreal project
`Tools/ue.ps1` finds the engine on its own: from `PLANETSIM_UE_ROOT`, then the Epic Launcher's install list, then common folders on every drive (for example `G:\UE\UE_5.8`). Run these from the project folder:

```powershell
powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 build
```

```powershell
powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 test
```

```powershell
powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 editor
```

```powershell
powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 projectfiles
```

- `build` compiles the editor.
- `test` builds, then runs every `PlanetSim.*` automation test headless and exits non-zero on any failure.
- `editor` opens the editor.
- `projectfiles` generates the Visual Studio solution.
- `content` regenerates the materials in `Content/PlanetSim/Materials` from `Tools/Content/make_assets.py` (headless editor; log in `Saved/Logs/MakeAssets.log`).

## Screenshot a scene without playing
`-PsScreenshot=<file.png>` saves a screenshot, including the UI, after `-PsScreenshotDelay` seconds (default 8), then quits. `-PsCommands="PsOrbit 200;PsMap"` runs console commands two seconds after the scene starts. Add `-unattended` so no dialog (such as a graphics-driver warning) can block the run. Choose the scene with the map URL options:

```powershell
& "G:\UE\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "$PWD\PlanetSim.uproject" "/Engine/Maps/Entry?mode=hangar?craft=Orbiter2" -game -windowed -ResX=1600 -ResY=900 -unattended -PsScreenshot="$PWD\Saved\Shots\hangar.png"
```

Named scenes, saved to `Saved/Shots/<name>.png` (pad, padclose, vents, ignition, padfire, padfirenight, complex, complexday, complexlow, complexhigh, complexdusk, complexnight, table, crewarm, scrub, spacecenter, spacecenterup, spacenight, teststand, lab, lababove, labclose, labback, standready, standfire, standclose, standwide, standnight, standmethane, standhydrogen, standgoliath, standgimbal, standfail, standcell, hangar, capsule, interstage, cluster, gimbal, upperengine, marslander, legsin, canopy, lander, liftoff, ascent, plumeclose, maxq, plume20km, vacuum, map, reentry, lunarreturn, chute, earthorbit, cumulus, cumulustop, cirrus, storm, stormhigh, deck, sunset, sunsetback, dusk, terminator, nightside, front, hurricane, eye, milkyway, milkywayup, eclipse, eclipsesky, eclipseorbit, lunareclipse, bloodmoon, behindmoon, earthshine, moonlight, transonic, shockwaves, earthhigh, sealow, seamid, seasunset, seasunsethigh, shore, coast, citylights, aurora, auroraup, auroraorbit, aurorasouth, earthfar, cloudtops, moonsun, padterrain, moonlanding, moonhorizon, moonorbit, mars, marssurface, marshorizon, marsorbit, saturn, jupiter, menu). Shots are 1600 × 900 unless `PLANETSIM_SHOT_RES` is set (for example `1920x1080` to check the frame budget), at the Medium preset unless `PLANETSIM_SHOT_QUALITY` is set (0–3). The log also lists where each planet appears on screen, and the last line printed for each shot is its frame time, averaged over the two seconds before the shot. `PLANETSIM_SHOT_PROFILE=1` also writes a GPU profile (ProfileGPU) to `Saved/Logs/PlanetSim.log`, and `PLANETSIM_SHOT_EXTRA` adds console commands (for example `r.VolumetricRenderTarget.Mode 1`) for experiments. `PLANETSIM_SHOT_MACH` (as the transonic and shockwaves scenes do by themselves) makes the shot wait, from its delay on, until the vessel is at that Mach number. Screenshot runs ignore the mouse and keyboard and leave the saved graphics preset alone:

```powershell
powershell -ExecutionPolicy Bypass -File Tools\shots.ps1 liftoff vacuum reentry
```

## AstroCore tests without Unreal
These need only Visual Studio 2022:

```powershell
powershell -ExecutionPolicy Bypass -File Tools\AstroTests\build_tests.ps1
```

The test cases live in `Source/PlanetSimTests/Private/AstroCore/`. The same files compile here, through `Tools/AstroTests/TestMain.cpp`, and in Unreal, through `AstroCoreAutomation.cpp`.
