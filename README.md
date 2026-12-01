# PlanetSim

A sandbox rocket building and spaceflight game in Unreal Engine 5.8, set in the real Solar System at 1:1 scale.

- Design: [docs/GDD.md](docs/GDD.md)
- Architecture: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- Third-party code: [ThirdParty/SebLague/NOTICE.md](ThirdParty/SebLague/NOTICE.md)

## Status
Phases 0–8 are built (Phase 8 without docking and rovers): project setup, the orbital core and universe, part-built vessels, the hangar (vehicle editor), the flight UI with the map view and maneuver nodes, the atmosphere (drag, reentry heating, heat shields, parachutes, splashdown), effects and sound (engine plumes that widen with altitude, smoke, reentry plasma, explosions, the vapour cone, procedural audio), planets (quadtree terrain from real Earth and Moon height data, Blue Marble and LROC colours, oceans with sun glint, a cloud shell, the star catalogue and the planets in the sky, scaled space), and the Solar System (Mars with MOLA terrain, Viking colours and a dusty sky; every planet drawn, Saturn's rings; interplanetary transfers; a Mars lander; a main menu).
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

## Data
- `Data/Parts/*.json`: the part catalog (shape profile, mass, attach nodes, engine, tank, decoupler, command, heat-shield, parachute and leg modules; maximum temperature and crash tolerance).
- `Data/Crafts/*.craft.json`: craft designs, as a tree of parts with stages.
- `Data/Terrain/<Body>/`: heights on the six cube faces (`heights.r16`, 1537 × 1537 int16 per face) and `terrain.json` (resolution, height scale, probe heights for tests). Made by `Tools/Terrain/make_tiles.py` from the downloads in `Data/Raw` (not in git):
  - Moon: NASA SVS CGI Moon Kit, `ldem_16_uint.tif` (LRO LOLA, 16 px/deg) and `lroc_color_poles_8k.tif`.
  - Earth: NOAA ETOPO1 ice surface (3-arcminute subset from the ERDDAP `etopo180` dataset) and Blue Marble Next Generation, December (`world.200412.3x21600x10800.jpg`).
  - Mars: MGS MOLA MEGDR 16 px/deg (`megt90n000eb.img`, PDS Geosciences) and the USGS Viking global colour mosaic, 925 m (`Mars_Viking_ClrMosaic_global_925m.tif`).
  - Venus, Jupiter, Saturn, Neptune: NASA 3D Resources colour maps (small). Mercury and Uranus are procedural.
  - Clouds are procedural (NASA's cloud map host is offline).
- `Data/Stars/bsc5.csv`: the Yale Bright Star Catalog (9,096 stars), from `bsc5.dat.gz`.
- Rebuilding the planet data: put the downloads in `Data/Raw/<folder>/` (see `make_tiles.py`), run `python -I Tools/Terrain/make_tiles.py`, then `Tools/ue.ps1 content` to import the face textures into `Content/PlanetSim/Bodies`.

## Flight controls
| Keys | Action |
|---|---|
| W/S, A/D, Q/E | Pitch, yaw, roll (on the pad, W tips the nose over to the east) |
| Shift / Ctrl, Z, X | Throttle up/down, full, cut |
| Space | Next stage |
| T | Toggle SAS (modes are the buttons beside the navball) |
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

Console commands (~): `PsOrbit <km>`, `PsMoon`, `PsMoonTransfer <periapsis km>`, `PsExecuteNode`, `PsWarpToNode`, `PsMap`, `PsSave <name>`, `PsLoad <name>`, `PsWarp <index>`, `PsAscent <km>`, `PsRelaunch`, `PsCraft <name>` (relaunch with another craft), `PsReentry <m/s> <flight-path degrees>`, `PsStage`, `PsThrottle <0-1>`, `PsCamera <distance m> <pitch> <yaw>`, `PsHud <0|1>`, `PsLand <latitude> <longitude> <height m>` (Moon), `PsLandOn <body> <lat> <lon> <height m>`, `PsLandSunlit <body> <sun elevation> <height m>`, `PsLook <body> <offset degrees>`, `PsParking <planet>` (parking orbit lined up with the next transfer window), `PsCutChute`.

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

Named scenes, saved to `Saved/Shots/<name>.png` (pad, liftoff, ascent, vacuum, map, reentry, lunarreturn, chute, earthorbit, earthhigh, padterrain, moonlanding, moonhorizon, moonorbit, mars, marssurface, marshorizon, marsorbit, saturn, jupiter, menu). The log also lists where each planet appears on screen:

```powershell
powershell -ExecutionPolicy Bypass -File Tools\shots.ps1 liftoff vacuum reentry
```

## AstroCore tests without Unreal
These need only Visual Studio 2022:

```powershell
powershell -ExecutionPolicy Bypass -File Tools\AstroTests\build_tests.ps1
```

The test cases live in `Source/PlanetSimTests/Private/AstroCore/`. The same files compile here, through `Tools/AstroTests/TestMain.cpp`, and in Unreal, through `AstroCoreAutomation.cpp`.
