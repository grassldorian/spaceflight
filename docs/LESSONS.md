# Lessons: what went wrong before, and how to avoid it

Collected from Phases 1-18 (2026-11-30 to 2026-12-15) for the agents working on PlanetSim. Each one cost real time once. Grouped by area; the most general first. See also [`HANDOFF.md`](HANDOFF.md) and [`WORKFLOW.md`](WORKFLOW.md).

---

## How to find a cause

- **Change one thing per test before naming a cause.** Several cloud faults were first blamed on texture filtering, paused jitter, terrain or slowed game time; single-variable tests overturned every one of those guesses.
- **Log first, then theorise.** The "clouds flicker where they meet the mountains" fault was the terrain showing coarse pieces for one frame whenever a finer piece wasn't built yet (`ACelestialBodyActor::UpdateTerrain`). Three guesses were wrong before a log of the pieces shown per frame proved it.
- **When the game shows something the offline lab doesn't, look at the parts only the game has** (maps from above, their mips and ceilings). Let the shader paint its raw values once instead of judging finished pictures: tone mapping makes half cover look like 70 %.
- **Reproduce with the numbers the game logs.** The square small cumulus came from low cover with depth near 0.1-0.16; test views at depth 0.3 missed it twice.
- **A dark patch with a hard edge** on a steep cloud wall at noon can be real self-shadow: paint first hit, depth and light terms before calling it a fault.
- **"No trees in this shot"**: first check that the ground in view is within the trees' drawing distance (1.5 km on Medium, from the camera). An hour went into culling theories once; the valley lay beyond it.
- **Check what a picture really shows before judging it**: the log's "Screenshot view" line gives the camera pose and where each planet lands on screen; a `PsLandLit` shot can silently keep a low Sun ("The Sun doesn't get to ... degrees").

---

## Measuring frame time

- **Only compare times from one sitting.** The same views ran 2-7 ms slower on one day than after a restart on another; the GTX 1060 throttles when hot (81 °C, clocks 1500-1900 MHz after an hour of shots). Time old and new in the same run, three times if it matters, and budget for the hot case. `nvidia-smi --query-gpu=temperature.gpu,clocks.gr,clocks_throttle_reasons.active -l 3` alongside shows it.
- **Use a picture delay of 12 s or more for frame times.** At 5 s the cockpit view read 15-18 ms (game thread 14-18) while terrain and trees were still loading; at 12 s it read 13.9 ms (game thread 9.9). That once looked like an 8 ms regression that wasn't there.
- **Other programs count.** If times jump for no reason, look for a runaway process of another session (`Get-CimInstance Win32_Process`; ask that session to stop it, never kill it yourself) and for busy programs of the user (browser, recording software).
- **`ProfileGPU`** (`PLANETSIM_SHOT_PROFILE=1`) varies by 2 ms between runs of the same scenes, mostly the ground: compare one pass's own time, not totals.
- **New materials first show a grey checkered placeholder** while their shaders compile ("Preparing Shaders"); each picture process quits before the cache is written for slow ones. After importing a material, take one warm-up shot with a long delay and check the pictures for the grid before trusting any timing.
- **Fly through, don't just look at stills.** Stills at fixed heights looked fine while small clouds popped up at 30 km during a launch. Films must be long enough for the cloud boxes to be renewed (level flight with `PsSite` every frame, or `PsWarp 3` standing still).

---

## Unreal and C++

- **Never reuse Unreal's global names.** A struct called `FMemory` (2026-12-15) clashed with Unreal's allocator class and gave dozens of baffling errors. Prefix your own (`FScreenMemory`).
- **`FWidgetRenderer`** (module `UMG`) draws Slate widgets into render targets on the game thread: about 0.4 ms for two 512 px screens a frame. Make its render target the way `UWidgetComponent` does (`InitCustomFormat` with the Slate renderer's recommended format), guard with `FApp::CanEverRender()` (tests run with `-NullRHI`), and free it with `BeginCleanup`.
- **Use responsive anti-aliasing for screens and anything whose figures change** (`bEnableResponsiveAA` on the material): temporal AA otherwise smears a changing digit over the old one.
- **`-PsCommands` are a test aid**: they run once, in the first scene. (Until 2026-12-15 they ran in every scene, so a test start with `PsCraft FC-1` turned every later rocket launch into the plane.)
- **A moving world is expensive.** When the reference frame drifts (fast vessel), the planet, terrain and every tree move every frame: about 5 ms of game thread low over a forest. Planes therefore keep the ground still until 800 m/s over it.
- **World Z is not local up.** Frame axes are the pad's at launch or the body's in orbit. Engine shortcuts that assume Z up were wrong in orbit: the Sun's atmosphere tint, the sky light's black lower hemisphere, the clouds' distant sky light.
- **Cvars in `DefaultEngine.ini` outrank `ECVF_SetByGameSetting`**, so a preset's change is silently ignored ("was ignored as it is lower priority" in the log): set those at `ECVF_SetByCode`.
- **Procedural mesh UVs are 16-bit floats**: never put large coordinates in UVs.
- **Exec functions**: one float parameter per number, not numbers packed into a string.
- **`FCoreStyle::SetFocusBrush` crashes in 5.8**: override `GetFocusBrush` per widget. `GConfig` only answers for files it knows: `GConfig->Add` in tests.
- **The cloud shadow map's temporal filter crashes UE 5.8** (game/render thread race): keep it off.
- **A `ParallelFor` at normal priority** (the weather rebuild) froze a frame for 660 ms after a warp; at background priority 8 ms.
- **Depth fighting** between a floor and something 0.5 m below it: a box tens of km wide has imprecise depth; use many small faces near the camera.
- **HISM trees**: level of detail and shadow cost follow the main view. One extra 3D texture read in `M_Terrain` over the forest floor cost about 1 ms: reuse samples already taken.

---

## Materials and shaders

- **Shader errors only show in the game log** ("Failed to compile Material"), never in the content run. Run `Tools/warm_shaders.ps1` or a picture and grep the log.
- **Avoid HLSL keywords as names in custom nodes** (`line` broke `M_Part`). A `.ush` included by two custom nodes of one material needs `#pragma once`.
- **The volumetric cloud material must set `used_with_volumetric_cloud`**, or the engine's cloud shadow pass asserts.
- **Shader compiles can take very long**: the old cloud material 26-49 minutes, `M_Terrain`'s base pass 30-60 s. Shape things in CloudLab (seconds per try) and put look constants into material parameters (`PsCloudParam`) instead of recompiling.
- **`r.RefractionQuality` is 0 at Effects 0/1**, so refraction materials show nothing on Low/Medium unless raised.
- **`MPC_PlanetSim` recreated means every material using it must be remade.** Prefer MID parameters (as the launch site's ground does).
- **`ExtendDefaultLuminanceRange` is on**, so auto-exposure limits are EV100, and the game's Sun is 10 lux: daylight is about EV 2.5.
- **TSR costs 5+ ms on the GTX 1060** (Pascal, no fast fp16); Low and Medium use TAA (about 0.5 ms).

---

## Content pipeline (`make_assets.py`, imports)

- **Re-importing a model over an existing one keeps its old material slots.** When the mirrors left the FC-1, its `Mirror` slot stayed (unused). Test what is drawn (sections), not which slots exist; delete and re-import if a clean slot list matters.
- **Editor subsystems of unloaded modules are missing in a commandlet**, and deprecated calls then return -1 without a word: `unreal.load_module('StaticMeshEditor')` before `set_lods`, and check results.
- **`PLANETSIM_ASSETS=fx` rewrites every FX material**: `git checkout` the unchanged ones.
- **`content` fails on assets a running game has locked.**
- **Blender pieces marked `swings`** go into `SM_<id>_gimbal`, only for engines with a gimbal in `core_parts.json`.
- **Python files in `Tools/Blender` must not shadow standard modules** (`site.py` is Python's own name: the launch site is `launch_site.py`).

---

## Clouds (Phase 17)

- **Never advect cloud noise by per-point wind × long time**: varying wind shears the noise into ribs and slabs. The director integrates one global drift.
- **The cloud fields are not distances**: a ray's step next to a cloud is capped at a cell; long strides only come from `PcClear`. Rays that trusted the fields gave dark patches with straight edges.
- **Squares and straight edges from orbit** came from rays stepping over low, thin decks (`PcFindTops`), not from the weather maps.
- **Rows of dots or contour lines in storms at 25-40 km** are paper-thin "curtains" between two heights in one map: compare the lab's fast trace with its brute-force one, and fix it where the map is made. Any extra read or branch per step costs the GTX 1060 about a quarter of the pass.
- **One compute shader that both searches along the ray and lights the hit ran twice as slow** on the GTX 1060 as two passes.
- **Cloud shadows flickered in movement** because they waited on `IsReady`, false for three frames after every renewed box (fixed: `AreShadowsDrawn`, `FShadowFade`).
- **The lab tools must pass `astro::ClockSeconds(time)` to the weather**, as the game does; without it they showed another day, and a seed was once picked for a sky the game never had.
- **The film recorder (`r.DumpingMovie`) crashes the game** when its window is resized or minimised. Ask before filming while the user is at the PC.

---

## The 1/5 scale

- After the scale change, real constants hid outside `Constants.h` (the sky had its own AU: planets 3.5 magnitudes too bright), and test thresholds encoded real distances. Grep for both after any scale change.
- Altitudes did not scale (110 km orbit, same gravity), so climb rates don't either.
- An autopilot that commands full thrust while still turning gains speed through prograde on every flip: throttle only within a few degrees of the wanted direction.
- `MaxUsefulLevel` uses `ceil(log2)`: "deepest level within 2 of the max" flips with the radius; test vertex spacing instead.

---

## Tests

- **A test that looks for something built on demand** (the corona, the aurora) must trigger it first.
- **The full suite takes 20-40 minutes**: run it in the background and work on something else.
- **A failed build followed by tests runs the old binaries**: always check `Result: Succeeded`.
- **A playing script** (keys, clicks and pictures in the real game, then the user's settings put back) found bugs the tests missed in Phase 15 (dead focus, missing autosaves). Worth rebuilding for menu work.

---

## Shell and tools

- **Mixed line endings**: normalise before matching, and never `sed -i` a CRLF file.
- **Bash heredocs break on apostrophes** in long Python patches: write the patch to a file.
- **Git Bash rewrites leading-slash arguments as paths** (`gh api /users/...` became `C:/Program Files/Git/users/...`): drop the leading slash.
- **On this PC curl and PowerShell fail TLS to some NASA hosts**; Python's urllib works.
- **The flight stick sends nothing until touched**, and Windows may remember other sticks: `Flight/FlightStick` chooses by kind, maker and axes, never a wheel, pad or keyboard.
