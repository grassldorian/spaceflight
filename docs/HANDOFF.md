# Handoff: PlanetSim for the next agents

Written 2026-12-15, at commit `ffa694e` ("Build Phases 15-18"). Read this first, then:

- [`WORKFLOW.md`](WORKFLOW.md): how to build, test, take pictures, make assets, run Blender, PlanetGen and CloudLab, step by step.
- [`LESSONS.md`](LESSONS.md): what went wrong before and how to avoid it. Skimming it saves hours.
- [`ARCHITECTURE.md`](ARCHITECTURE.md): how everything works, area by area (the reference; long).
- [`GDD.md`](GDD.md): the game's design and locked decisions.
- The plan documents of open work: [`PLANES.md`](PLANES.md), [`EFFECTS.md`](EFFECTS.md), [`CLOUDS.md`](CLOUDS.md), [`CABIN.md`](CABIN.md), [`PARTS.md`](PARTS.md).
- [`../CLAUDE.md`](../CLAUDE.md): the short version of the rules below, loaded by Claude Code on its own.
- [`NEW_PC.md`](NEW_PC.md): moving to the PC with the RTX 5070 (about 2026-12-17), and what changes for the agents there.
- [`pictures/`](pictures/): the design pictures (capsule interiors, parts sheet, fighter, effects).

---

## 1. What this is

PlanetSim is a sandbox rocket game in the genre of KSP, built in Unreal Engine 5.8 with C++ and Slate. You build rockets (and now planes) from parts and fly them with real orbital mechanics, aerodynamics and reentry heating, through a Solar System at **1/5 scale** whose home planet is our own generated world (`Tools/PlanetGen`), not Earth. Everything is original: no KSP names, art or mod assets. Sandbox only (no career, science, crew or EVA).

The owner works with agents in sessions, one specific thing at a time, in depth ("we will focus on very specific things to improve, and spend a lot of time on single things"). They play-test every milestone themselves, often with a flight stick, and give short, direct feedback. They are happiest when a change is checked with pictures and frame times before they see it.

The repository is public on GitHub (remote `origin`, branch `main`).

---

## 2. Where everything stands

| Area | State | Read | Final? |
|---|---|---|---|
| Orbital core (AstroCore), frames, warp, patched conics, maneuvers | Built (Phases 1, 4) | ARCHITECTURE "AstroCore", "Coordinate frames" | Stable |
| Vessels: parts, crafts, staging, breakage (VesselCore) | Built (Phase 2) | ARCHITECTURE "Vessel model" | Stable |
| Hangar (vehicle editor) | Built (Phase 3) | ARCHITECTURE "Hangar" | Stable |
| Aero, heating, parachutes, splashdown | Built (Phase 5) | ARCHITECTURE "Aero, heating and landing" | Stable |
| Effects and sound | Built (Phases 6, 9, 11) | ARCHITECTURE "VFX and audio", "Visual quality" | Reentry look is **final** (user: "its perfect!") |
| Planets, terrain, sea, sky, Sun, aurora, eclipses | Built (Phases 7, 8, 11) | ARCHITECTURE "Planets", "Space realism" | Stable |
| Parts overhaul (Blender models) | Built (Phase 12) | ARCHITECTURE "Parts" | Stable |
| Launch complex, space center, high bay | Built (Phase 13) | ARCHITECTURE "Launch complex" | Stable |
| Engine Lab and test stand (EngineCore) | Built (Phase 14) | ARCHITECTURE "Engine Lab and test stand" | Stable |
| Menus, settings, key bindings, saves, loading | Built (Phase 15) | ARCHITECTURE "Menu, settings and loading" | Stable |
| 1/5 universe and the home planet (map of 8192 cells a face, hills, gullies, dunes, biomes, forests) | Built; a few points left (section 5) | ARCHITECTURE "A universe at 1/5 and a home planet" | Look approved; keep polishing when asked |
| Clouds, rewritten (Phase 17) | In the game; the user loves the rendering | CLOUDS.md "In the game" | **Cloud shadows are final.** Look may be optimised (see section 4) |
| Flight HUD, panels, nav ball | Redone 2026-12-14, approved | ARCHITECTURE "HUD and panels" | **Final**: don't redesign unasked |
| Planes (Phase 18): flight model, runway, flight stick, cockpit view, head motion, glass HUD, panel screens | Flying since 2026-12-14; polished 2026-12-15 | PLANES.md, ARCHITECTURE "Planes" | Open for feedback; the user loves it ("Its SO GOOD!") |
| More parts | Designed only (sheet and list) | PARTS.md | Waiting for the user's pick |
| Capsule interiors | Models, and Unreal assets since 2026-12-15 (`SM_pod_*_cabin`), not shown in the game; the FC-1 cockpit is in the game | CABIN.md | Waiting |
| Volumetric smoke, flames (effects steps 2-6) | Planned, not started | EFFECTS.md | Waiting (see section 3) |

Tests at this commit: **242 Unreal automation tests and 167 standalone tests (175,741 checks), all passing.** Medium at 1080p on the GTX 1060 holds 16.6 ms in the scenes measured (section 7).

---

## 3. Waiting on the user: don't decide these alone

- **Commits and pushes.** Only when the user says so, each time; an earlier yes is used up once acted on. Commits go straight to `main` (that is how this project works) with the co-author line. Before a commit: scan the changes for personal data (section 4).
- **Downloads.** The user approved "all following downloads", but still list each file with its source and size and wait for a yes before fetching.
- **Parts:** which group of `PARTS.md` comes first.
- **Smoke prototype** (`EFFECTS.md` step 2): on hold since the user put "a round of bugfixes before anything else". Start it only when they bring effects up again.
- **Plane hangar and building planes from parts** (`PLANES.md` steps 2-3): don't start until the user brings it up.
- **Capsule interiors in the game** (`CABIN.md` step 1 onwards): waiting.
- **Hurricane** in the clouds: switched off in two places (`WeatherSettings::tropicalCyclones`, `PC_HURRICANE` in `Shaders/Private/CloudGrid.ush`), not deleted. It comes back once the user is happy with the cloud cover.
- **Old clouds** stay behind `ps.NewClouds 0` until the user agrees to remove them.
- **Cloud shadow map following the wider boxes from high up**: refused once by the permission check; only with the user's yes.
- **Turning on Lumen, virtual shadow maps or ray tracing** for High/Epic (the user's RTX 5070 PC arrives about 2026-12-17): a decision for the user, because it adds shader permutations and compile time.
- **The frame targets on the new PC** (which preset and resolution, and whether Low and Medium must still suit a GTX 1060 class card). Until then, see `NEW_PC.md` section 5.

---

## 4. How to work with this user (learned the hard way)

- **One thing at a time, in depth.** Finish, check with pictures and frame times, then report. Don't spread out.
- **Show, don't claim.** Pictures (`Tools/shots.ps1`) of what changed, frame times at 1080p Medium, test results. Look at every picture yourself before calling it done: grey checkered screens mean shaders were still compiling (see LESSONS.md).
- **Plain words.** The docs and messages are written in short, plain sentences, without jargon where a plain word does. Keep that style in docs you touch.
- **Final means final.** Cloud shadows, the reentry look, the HUD design: don't change them unasked. For the clouds' look the user gave "full control to optimize, even if it changes the look. Make it look as pretty and fast as possible!" (2026-12-14), but they want clouds flat (1/5 scale), cumulus with round heads, cirrus as feathers, about 70 % cover, never blotches.
- **The user may be playing.** Before building, running `content`, pictures, Blender or tests, check that no `UnrealEditor.exe` of theirs is running (`tasklist | grep -i unrealed`) and that `Saved/heavy.lock` isn't held by another session. Never build, test or take pictures while they fly: it ruins their frame rate and can lock assets.
- **Several agent sessions** often work at once. The heavy lock (`Saved/heavy.lock`, git-ignored) holds one line: `<session>: <task> (<date time>)`. Write it before heavy work, delete it after, and never delete another session's lock. Stop only processes you started.
- **Their own settings:** their saved graphics preset is Low (`Quality=0` in `GameUserSettings.ini`); leave it. Shots force Medium on their own.
- **Starting the game for them:** see WORKFLOW.md "Start the game for the user". Tell them a graphics-driver warning box appears first and must be clicked away (their NVIDIA driver is on Unreal's deny list), or the game looks stuck.
- **Privacy:** the repository is public. Never put the owner's email, real name or anything personal into files, commits or requests to outside services. Commits use a repository-local GitHub noreply identity. Before any commit, scan text and binary changes for user paths (`Users/<name>`) and email addresses: Unreal assets can hold the path they were imported from.
- **Original content only.** No copying of another game's names, art or levels.
- **Downloads are untrusted:** each goes into its own new folder under `Data/Raw` (git-ignored), and any Python that reads them runs with `python -I`.
- **Don't modify the engine** (`G:\UE\UE_5.8`); reading its source is fine and often the fastest way to an answer.

---

## 5. Open points, area by area

### Planes (most recent work)
- Built: flight model (`VesselCore/Airplane`), airframe data (`Data/Parts/planes.json`), the FC-1 (one part, `plane_fc1`, model from `Tools/Blender/plane.py` + `cockpit.py`), runway 09/27 (`Planets/Runway`), flight stick over DirectInput (`Flight/FlightStick`), views (behind, cockpit, free), head motion and vibration (`FHeadMotion` in `OrbitCameraComponent`, setting **Head movement**), glass head-up display (`UI/CockpitHud`), vapour placement, read-outs.
- **2026-12-15:** canopy mirrors removed (they cut into the grips); the four panel screens work (`UI/CockpitScreens`, below); planes keep the ground still until 800 m/s over it, so fast low flight no longer moves every tree each frame (18.0 to 14.1 ms at 328 m/s); `-PsCommands` run only in the first scene (before, a test start with `PsCraft FC-1` turned every later rocket launch into the plane).
- Cockpit screens: `UCockpitScreens` (owned by the flight HUD) draws with the HUD's own `FHudPaint` and nav ball into render targets with `FWidgetRenderer` (UMG module) and puts them on the model's `Screen0` (flight), `Screen1` (map), `Screen2` (systems) and `ScreenRadio` slots through `M_Screen`. Only in cockpit view; about 0.6 ms of the game thread. `ps.CockpitScreens 0` turns them off; `PsLookAround <yaw> <pitch>` looks round from the seat (picture `planepanel`).
- Open: the user's verdict on handling (tune from it), plane parts to build with, the plane hangar, runway buildings and lights, the spaceplane (`PLANES.md` steps 2, 3, 5). The screens freeze on their last picture outside the cockpit view (by design, to save time).
- Known: after a re-import, `SM_plane_fc1` keeps an unused `Mirror` material slot (Unreal keeps old slots); nothing is drawn with it. The test checks sections, not slots.

### Clouds (Phase 17)
- How they work: `CLOUDS.md` "In the game". Shaders in `Shaders/Private/CloudGrid.ush`, `CloudMaps.ush`, `Shaders/Public/CloudLayer.ush`, `CloudShade.ush` (shadows: **final**).
- Open: Medium is up to 3 ms over 16.6 in views from high up, where the ground (`M_Terrain`, 6-7 ms) costs more than the clouds (2-4 ms). A storm's trunk can be cut off with a stump hanging from its anvil (`PcTowers` reads the weather at every place, not at the storm's own). High and Epic trace one ray per pixel (13-23 ms on the GTX 1060, meant for the RTX 5070).
- Judge cloud cover offline first: `Tools/CloudLab/grid/satellite.py --cover` (target 0.68 thin / 0.57 bright). The weather seed (`WeatherSettings::seed`, 6) gives a fair sky over the pad at the start: after changing the weather model, check that sky again.

### Effects
- Reentry is done and final. Steps 2-6 of `EFFECTS.md` (smoke prototype, volumetric smoke, flames, reentry trails) wait. Medium has no spare frame time at launch, so new smoke must replace the old.

### Home planet (Phase 16)
- Still to do (ARCHITECTURE "Still to do"): the crafts (parts stay real-sized, so every rocket carries about three times the delta-v it needs), names for the planet and its places, wind in the trees.
- `README.md` "Status" still calls Phases 16 and 17 "under way"; bring it up to date when you next touch it.

### HUD and panels
- Final. The full suite was green at this commit, so the last change (the pad's arms braking the craft, `AVessel::Tick`, `bHeldDown`) is covered; if something at liftoff fails later, look there first.

### Parts and cabins
- `PARTS.md`: design only. `CABIN.md`: all four capsule interiors and the fighter cockpit exist as models (`Tools/Blender/cabin.py`, `cockpit.py`); only the FC-1's is in the game. Since 2026-12-15 the capsules' are also imported (`Content/PlanetSim/Parts/SM_pod_c1_cabin`, `_c19_`, `_c50_`, `_lc2_`), so they travel with the repository; nothing loads them yet. Their pictures are in `docs/pictures`. Not done: pod_c1 rebuild with bigger windows, outsides of C-19, C-50, LC-2, cabin materials, the inside view for capsules (key C), a lighter C-50 for Medium.

### Older open points (low priority, from earlier phases)
- Docking, rovers and other planets' moons (Phase 8) are not built.
- From orbit: faint straight seams on the sea, sea moire at shallow angles.
- `plumeclose` picture at 16.6-17.0 ms on Medium.

---

## 6. Code map: where to start

| You want to... | Start in |
|---|---|
| Change orbital maths, frames, time | `Source/AstroCore` (plain C++20, tests in `Source/PlanetSimTests/Private/AstroCore`, run standalone) |
| Change how a part or craft behaves | `Source/VesselCore` (`PartDefinition.h`, `VesselModel.h`, `Airplane.h`), data in `Data/Parts/*.json`, crafts in `Data/Crafts` |
| Change what happens each frame in flight | `Universe/UniverseDirector` (frame, physics steps, warp, saves), `Vessels/Vessel` (one vessel actor, console commands `Ps*`) |
| Planes | `Vessels/VesselAirplane`, `VesselCore/Airplane`, `Flight/FlightStick`, `Flight/OrbitCameraComponent` (views, head), `UI/CockpitHud`, `UI/CockpitScreens`, `Planets/Runway` |
| Terrain, water, dunes, forests | `Source/TerrainCore` (plain C++), `Planets/CelestialBodyActor` (chunks), `Planets/ForestComponent` |
| Weather and clouds | `Source/WeatherCore`, `Planets/PlanetWeather`, `Planets/PlanetClouds`, `Shaders/` |
| HUD and menus | `UI/FlightHUD`, `UI/HudDraw` (`FHudPaint`), `UI/Navball`, `UI/MenuWidgets` (fonts, colours), `UI/SGameMenu`, `UI/MenuPages` |
| Effects and sound | `FX/VesselFxComponent`, `FX/FxMath`, `FX/FxManager`, `FX/ProceduralSound` |
| Quality presets | `Flight/QualitySettings` (`PlanetSimQuality`) |
| Materials | generated by `Tools/Content/make_assets.py`; never edit them by hand in the editor |
| Models | `Tools/Blender/*.py`, built headless |
| Engine design | `Source/EngineCore` (`Rocket/EngineDesign.h`, `Thermo.h`), `EngineLab/*` |
| Tests | `Source/PlanetSimTests/Private/Phase<N>*Tests.cpp`, helpers in `FlightTestUtils.h` |

Modules: `AstroCore`, `VesselCore`, `TerrainCore`, `WeatherCore`, `EngineCore` are plain C++20 without Unreal types (they build into the standalone test runner too); `PlanetSim` is the game; `PlanetSimShaders` maps `Shaders/` to `/PlanetSim`; `PlanetSimEditor` and `PlanetSimTests` are editor-only.

### Conventions
- **Units:** AstroCore works in metres, seconds, doubles; Unreal in centimetres. Convert only with `Universe/AstroConversions.h` (`PlanetSim::ToUnreal`: (x, -y, z) × 100, and back).
- **Frames:** the Unreal world is a moving window (`astro::ReferenceFrame`): rotating with the body below about 0.7 × the air's height, free-falling above. The origin re-centres beyond 2 km; it drifts with a fast vessel (above 300 m/s for rockets, 800 m/s over the ground for planes). World Z is **not** local up: use `GetNavVectors` / `GetLocalUp`.
- **Craft space:** +z is the nose, +x the belly, +y left. The cockpit models in Blender: x forward, y left, z up.
- **Scale:** `astro::kUniverseScale = 0.2`, `kTimeScale = sqrt(0.2)`; air heights × 0.65 (`kAirScale`). Parts and engines are real-sized.
- **Comments and docs** explain *why* in plain words. Console commands are `Ps<Verb>` exec functions on `AVessel` (one float parameter per number); cvars are `ps.<Name>`.
- **Avoid Unreal's global names** for your own types (`FMemory` clashed with Unreal's allocator on 2026-12-15).

---

## 7. Frame-time reference (1080p, Medium, GTX 1060, 2026-12-15)

Measured with `Tools/shots.ps1` and `PLANETSIM_SHOT_RES=1920x1080`; use a delay of 12 s or more (`PLANETSIM_SHOT_DELAY=12`) so loading is over.

| Scene | Frame | Game thread | Render thread | GPU |
|---|---|---|---|---|
| `planehud`, cockpit, 180 m/s at 1500 m, screens on | 13.9 ms | 9.9 | 13.8 | 13.2 |
| same, `ps.CockpitScreens 0` | 14.1 ms | 8.9 | 14.1 | 13.4 |
| `planepanel`, looking at the panel | 13.2 ms | 9.7 | 13.1 | 12.5 |
| `planevapor`, cockpit, 328 m/s at 800 m over forest | 14.1 ms | 10.3 | 14.0 | 13.4 |
| the same before the plane frame fix | 18.0 ms | 17.8 | 17.2 | 13.3 |
| 285 m/s at 800 m, screens off | 14.8 ms | 9.2 | 14.7 | 14.1 |

Frame times are only comparable within one sitting: the GTX 1060 throttles when hot, and runs differ by up to 2 ms. Time old and new in the same run before blaming a change.

---

## 8. The machine

- **Until about 2026-12-17:** Windows 10, GTX 1060 6 GB (the Medium target), 16 GB of RAM (PlanetGen at 8192 cells a face was made lean to fit). Unreal 5.8 at `G:\UE\UE_5.8`, not registered with the Epic launcher. Visual Studio 2022 (MSVC 14.44).
- **Then:** a new PC with an RTX 5070 (12 GB; High/Epic were meant for it). Unreal from the Epic launcher. How to set it up and what changes: [`NEW_PC.md`](NEW_PC.md).
- On both: the tools find Unreal on their own (`Tools/find_engine.ps1`: `PLANETSIM_UE_ROOT`, the launcher's list, common folders); `Tools/ue.ps1` prints where. Blender 4.2 at `C:\Program Files\Blender Foundation\Blender 4.2`. Python 3.11 with numpy, Pillow, SciPy, OpenCV and fontTools; git with LFS; `gh` logged in.
- The flight stick in use: a Thrustmaster T.Flight Stick X (stick, twist, lever, hat, 12 buttons). It sends nothing until touched.
- Shells: the agent's Bash is Git Bash; the user's terminal is PowerShell.

---

## 9. What is not in the repository

- `Saved/` (pictures in `Saved/Shots`, logs, saves, settings, the heavy lock, backups) and `Data/Raw/` (2.7 GB: downloads and models exported from Blender) are git-ignored. A fresh clone has the imported assets in `Content/` but not the raw sources. For the move they go by USB drive (`NEW_PC.md`); without them, re-run Blender (`build_parts.py` etc.) to get the FBX files back before re-importing, and the downloads would have to be fetched again (with the user's yes).
- The design pictures the docs refer to are committed in `docs/pictures`; take new ones there when a design document needs them.
- `Data/Terrain/Earth/heights.r16` (805 MB), `coast.bin` and `surface.bin` are in Git LFS. The repository's LFS storage was about 2 GB after this commit (the free plan has 10 GiB).
