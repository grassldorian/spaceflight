# Workflow: every pipeline, step by step

For the agents working on PlanetSim. The overview is [`HANDOFF.md`](HANDOFF.md); pitfalls are in [`LESSONS.md`](LESSONS.md). Commands are shown for Git Bash from the project folder (`C:\Claude\Planet Sim`); in PowerShell drop the `VAR=value` prefixes and set `$env:VAR` first.

---

## 0. Before any heavy work

Heavy work is anything that runs Unreal (build, tests, pictures, content), Blender, PlanetGen at full size, or a shader warm-up.

```bash
tasklist | grep -i unrealed          # the user's game, or another session's run?
cat Saved/heavy.lock 2>/dev/null     # another session at work?
echo "<your session>: <task> (2026-12-15 14:00)" > Saved/heavy.lock
# ... work ...
rm Saved/heavy.lock                  # only if it is yours
```

- If an `UnrealEditor.exe` runs that you didn't start, the user may be playing: wait or ask. Never stop it.
- Never edit C++ while a build or `ue.ps1 test` runs (it rebuilds first and then holds the DLLs).

---

## 1. Build

```bash
powershell -ExecutionPolicy Bypass -File Tools/ue.ps1 build
```

- Builds `PlanetSimEditor` (Development). Check for `Result: Succeeded`: a failed build followed by `test` silently tests old binaries.
- Times: seconds when nothing changed, a few minutes for one file, about 10 minutes after touching a widely included header (`Vessels/Vessel.h`, `Universe/UniverseDirector.h`).
- `projectfiles` makes the Visual Studio solution; `editor` opens the editor (rarely needed: assets are made by scripts).
- A new module dependency goes into `Source/PlanetSim/PlanetSim.Build.cs` (for example `UMG` was added on 2026-12-15 for `FWidgetRenderer`).

---

## 2. Tests

### Unreal automation tests
```bash
powershell -ExecutionPolicy Bypass -File Tools/ue.ps1 test                                    # everything (242 tests, 20-40 min)
powershell -ExecutionPolicy Bypass -File Tools/ue.ps1 test -TestFilter "PlanetSim.Plane+PlanetSim.Stick"   # groups, joined with +
```
- Builds first, then runs headless (`-NullRHI`: no rendering, so `FApp::CanEverRender()` is false and render targets aren't made).
- Result line: `N automation tests: N passed, 0 failed`; details in `Saved/Logs/AutomationTests.log` (`Result={Fail}` lines).
- Run the full suite in the background; the two Mars tests are long.
- Test groups by phase: `Source/PlanetSimTests/Private/Phase<N>*Tests.cpp` (e.g. `PlanetSim.Plane.*`, `PlanetSim.Site.*`, `PlanetSim.Clouds.*`, `PlanetSim.Menu.*`, `PlanetSim.Planets.*`, `PlanetSim.FlightUi.*`). Flight tests use `FlightTestUtils.h` (`StartFlight`, `FDirectorStep`, latent waits).
- Tests that time a liftoff must add `AVessel::EngineStartSeconds`. Physics per frame is capped at 0.1 s: time flight tests against UT, not wall time.

### Standalone tests (no Unreal)
```bash
powershell -ExecutionPolicy Bypass -File Tools/AstroTests/build_tests.ps1 [-Filter Orbit]
```
- Builds AstroCore, VesselCore, TerrainCore, WeatherCore and EngineCore with plain MSVC and runs their tests: 167 tests, about a minute. Use `ASTRO_TEST` / `ASTRO_CHECK` (Unreal has its own `TEST_CASE`/`CHECK`).
- Cases live in `Source/PlanetSimTests/Private/<Module>` and run in both runners.

---

## 3. Pictures and frame times

```bash
PLANETSIM_SHOT_RES=1920x1080 powershell -ExecutionPolicy Bypass -File Tools/shots.ps1 planehud planepanel
```
- About 185 named scenes in `Tools/shots.ps1` (`$shots`). Each starts the game (Orbiter 2 on the pad unless the scene says otherwise), runs its console commands two seconds in, takes `Saved/Shots/<name>.png` after the delay and quits. The log line gives the mean frame, game thread, render thread and GPU times of the last two seconds and the slowest frame.
- Settings: `PLANETSIM_SHOT_RES` (default 1600x900; use 1920x1080 for budgets), `PLANETSIM_SHOT_QUALITY` (0-3, default Medium = 1), `PLANETSIM_SHOT_DELAY` (seconds), `PLANETSIM_SHOT_EXTRA` (more console commands, after the scene's), `PLANETSIM_SHOT_LATE` (commands three seconds before the shot), `PLANETSIM_SHOT_MACH` (wait for a Mach number), `PLANETSIM_SHOT_PROFILE=1` (a `ProfileGPU` dump in `Saved/Logs/PlanetSim.log`).
- **For frame times use a delay of at least 12 s**: shorter ones measure while terrain and trees still load (the same cockpit view read 15-18 ms at 5 s and 13.9 ms at 12 s).
- **Look at every picture.** A grey checkered surface means its shader was still compiling ("Preparing Shaders" in the corner): take it again, or warm up first (below).
- A shot with test cvars overwrites the scene's picture: copy the "before" away first.
- The plane scenes (2026-12-15): `planehud` (cockpit, 180 m/s, 1500 m), `planepanel` (the same, looking down at the screens: `PsLookAround 0 -28`), `planevapor` (cockpit, 328 m/s, 800 m, over forest), `planevaporout` (from outside), `planeapproach`, `pic_landing`, `pic_flight`.
- Menu pictures: take `pic_<name>` shots, then `python Tools/pictures.py <name>` writes `Data/UI/Pictures/<name>.jpg`.
- Many places and times have console commands for shots: see README "Flight controls" (`PsPadTime`, `PsFly`, `PsApproach`, `PsView`, `PsCamera`, `PsLandSunlit`, `PsGoToWeather`, `ps.HoverVessel 1` for still mid-air views, ...). The log's "Screenshot view" line gives the camera pose.
- To send a picture to the user: crop or zoom with Pillow if a detail matters, and send the file.

### Shader warm-up
```bash
powershell -ExecutionPolicy Bypass -File Tools/warm_shaders.ps1
```
Runs the game until the clouds draw, then closes it; prints shader compile errors. Needed after editing `Shaders/Private/Cloud*` or remaking cloud materials. Big materials take long the first time (cloud materials once took 26-49 minutes; `M_Terrain`'s base pass 30-60 s). Shader errors appear only in the game log, never in the content run.

---

## 4. Assets (materials, imports): `make_assets.py`

```bash
PLANETSIM_ASSETS=parts powershell -ExecutionPolicy Bypass -File Tools/ue.ps1 content
```
- Builds, then runs `Tools/Content/make_assets.py` in a headless editor (`Saved/Logs/MakeAssets.log`; look for `saved ...`, `imported ...` and `Success - 0 error(s)`).
- **Always limit it with `PLANETSIM_ASSETS`** (comma-separated); without it everything is remade, which is slow and rewrites many assets. Steps: `parts` (part finishes, canopy, `M_Screen`, part model imports), `site`, `trees`, `fx`, `smoke`, `sky`, `glare`, `starsky`, `terrain`, `clouds`, `cloudlayer`, `cloudgrid`, `planets` (the bodies' textures only).
- Model imports are skipped when the model's hash hasn't changed (`Tools/Content/imports.json`, written next to each FBX by Blender as `<name>.txt`).
- Helpers inside: `emptied_material(name)` (keeps references), `node`, `link`, `to_property`, `scalar`, `multiply`, `texture_parameter`, `finish`. Materials are made here, never by hand in the editor. `M_Part` must be updated in place (its instances would lose their parent).
- `PLANETSIM_ASSETS=fx` rewrites all FX materials: `git checkout` the unchanged ones afterwards to keep the diff small. `make_parameter_collection` recreates `MPC_PlanetSim`: every material using it must be remade after it.
- `content` fails on assets that a running game has locked: check that nobody plays.

---

## 5. Models: Blender

```bash
"/c/Program Files/Blender Foundation/Blender 4.2/blender.exe" -b --factory-startup -P Tools/Blender/build_parts.py -- plane_fc1 plane_fc1_whole cockpit_fc1_cabin
```
- `build_parts.py` (parts, cabins, the FC-1), `build_site.py` (launch site), `build_trees.py` (trees; needs `python Tools/Content/make_leaf_atlas.py` first). Each writes FBX files to `Data/Raw/derived/<kind>/` (git-ignored); `--preview` writes pictures to `Intermediate/<kind>`, `--draft` is quick shading without export.
- Then import with `PLANETSIM_ASSETS=parts` (or `site`, `trees`) as above.
- Geometry lives in `kit.py` (lathes, pipes, bolts, UVs in metres, vertex AO and wear, LODs), `parts.py` (one function per part id), `plane.py` (plane parts and the FC-1), `cockpit.py` (FC-1 cockpit and canopy), `cabin.py` / `cabin_kit.py` (capsule interiors), `panel_face.py` (panel lettering), `launch_site.py`, `trees.py`.
- Material slots are named after finishes (`MI_Part_<slot>`). Slots starting with `Screen` or `Lamp`, and `CabinGlass`, keep their base materials (the game sets screens itself).

---

## 6. The home planet: PlanetGen

```bash
powershell -ExecutionPolicy Bypass -File Tools/PlanetGen/build.ps1 -Root . -Out <scratch folder>
<scratch folder>/planetgen.exe Data/Planet/home.txt <output folder> 1024        # preview size: 1-3 min
python -I Tools/PlanetGen/preview.py <output folder> preview.png map
python -I Tools/PlanetGen/make_planet.py <output folder> [heights] [water] [colour] [lights] [normals] [climate] [surface]
PLANETSIM_ASSETS=planets powershell -ExecutionPolicy Bypass -File Tools/ue.ps1 content
```
- `Data/Planet/home.txt` is the layout (one feature a line). Tune at 1024-2048 cells a face; the real map is 8192 (about 40 min of planetgen, 15 of `make_planet`, 10-15 of import, peak memory near the 16 GB the PC has).
- `make_planet.py` writes `Data/Terrain/Earth/heights.r16`, `coast.bin`, `surface.bin` (Git LFS, about 1 GB together) and textures in `Data/Raw/derived/Earth`.
- Probe a place before using it in a shot or test (`make_planet`'s `lat_lon_direction` + `cell_lookup`).
- A new map version adds about 1 GB to Git LFS: commit only a map the user calls final.

---

## 7. Clouds and effects offline: CloudLab

```bash
python -I Tools/CloudLab/cloudlab.py view[:name=value,...]           # the old volumetric cloud shader, outside Unreal
python -I Tools/CloudLab/grid/satellite.py --cover name=lat,lon,km    # the planet's clouds from above, and their cover
```
- Pictures go to `Intermediate/CloudLab`. Shape and judge here first: seconds per try instead of a 10-50 minute shader compile.
- `grid/` holds the lab for the new clouds (`above/lab.py` with a brute-force reference trace `+brute2`). Pass `astro::ClockSeconds(time)` to the weather, as the game does.
- `reentry.py` / `reentry.hlsl` and `plume.hlsl`: the same for the reentry and the plumes.

---

## 8. Start the game for the user

```bash
powershell -ExecutionPolicy Bypass -File Tools/ue.ps1 game -Wait
```
- Finds the engine on any PC and starts the game **without `-unattended`** (that is for unattended runs only). Run it in the background: with `-Wait` it returns when the user closes the game, so you hear when they're done.
- On the old PC, tell the user a graphics-driver warning box appears first and must be clicked away. On the new PC check whether it still appears (`NEW_PC.md`).
- Opens the main menu. To drop them straight into something, add a map URL and commands with `-GameArgs`, for example `-GameArgs '/Engine/Maps/Entry?mode=flight?craft=FC-1 -PsCommands="PsPadTime 35 1 0.5;PsCraft FC-1"'`. `-PsCommands` run once, in the first scene only.
- Remove your heavy lock before, and don't build, test or take pictures while they play.
- Afterwards the log (`Saved/Logs/PlanetSim.log`, previous runs as `PlanetSim-backup-*.log`) shows how long they played, the stick (`Flight stick: ...`), autosaves and errors.

---

## 9. Editing files safely

- The sources mix CRLF and LF line endings. Never `sed -i` a CRLF file; use an editor tool that keeps line endings (the Edit tool, or a small Python helper that reads and writes bytes).
- Long Python patches in Bash heredocs break on apostrophes: write them to a file first.
- Shared files (several sessions touch them): `make_assets.py`, `CelestialBodyActor`, `UniverseDirector`, `QualitySettings.cpp`, `shots.ps1`, `ARCHITECTURE.md`, `README.md`. Re-read before editing, keep changes small.

---

## 10. Commit and push (only when the user says so)

```bash
git status --porcelain | wc -l
git add -A
git diff --cached --stat | tail -1
```
1. **Personal data:** scan the changed text files for email addresses and user paths (`Users/<name>`), and the binary ones too (Unreal assets can hold the path they were imported from; look for the bytes in UTF-8 and UTF-16). The repository is public.
2. **Big files:** everything binary goes to Git LFS by `.gitattributes` (`*.uasset`, `*.png`, `*.r16`, `*.bin`, `*.fbx`, ...). Check that nothing over 50 MB goes in as a normal file; `git show :<path> | head -c 200` shows an LFS pointer for LFS files.
3. **Message:** a title like `Build Phase N: <what>`, a short list of what changed, and the line `Co-Authored-By: <the agent model's attribution line>` at the end, as the session instructs.
4. **Push:** `git fetch origin`, check `git rev-list --left-right --count origin/main...main` is `0 N`, then `git push origin main` (in the background: LFS uploads of a new map take a while).
5. Commit straight to `main`, as the project has always done, unless the user asks for a branch.
