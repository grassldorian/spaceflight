# PlanetSim — Technical Architecture

See [GDD.md](GDD.md) for the game design and roadmap.

## Project layout
```
PlanetSim.uproject
Source/AstroCore/                 Plain C++20, no UE types: orbits, Kepler solver, patched conics,
                                  planet positions and rotation, atmosphere models, rocketry maths.
                                  Built two ways: as a UE module, and as the standalone test exe
                                  in Tools/AstroTests.
Source/TerrainCore/               Plain C++20, no UE types: cube-sphere mapping, height maps,
                                  noise and craters (ported from SebLague), quadtree LOD, chunk
                                  meshes. Also built into the standalone test exe.
Source/VesselCore/                Plain C++20, no UE types: resources, part definitions, crafts,
                                  mass properties, fuel flow, engines, staging, splitting, delta-v.
                                  Also built into the standalone test exe.
Source/WeatherCore/               Plain C++20, no UE types: Earth's weather and aurora.
Source/EngineCore/                Plain C++20, no UE types: rocket engine design (combustion, cycle,
                                  mass, risks), test runs, engine models.
Source/PlanetSimShaders/          PostConfigInit module mapping Shaders/ to "/PlanetSim"
Source/PlanetSim/                 Runtime game module: Universe/ Planets/ Vessels/ Parts/ Hangar/
                                  EngineLab/ Flight/ UI/ FX/ Save/
Source/PlanetSimEditor/           Editor tools: elevation → cube-face tiles, drag-cube baker,
                                  cloud-noise baker, part validator
Source/PlanetSimTests/            Automation tests; Private/AstroCore/ and Private/VesselCore/ hold
                                  the cases shared with the standalone runner
Tools/ue.ps1                      build / test / editor / projectfiles / content helper
Tools/Content/make_assets.py      Builds the materials under Content/PlanetSim (editor Python)
Tools/shots.ps1                   Captures named screenshot scenes (pad, liftoff, reentry, ...)
Tools/Content/make_*.py           Bake textures with numpy: cloud noise, surfaces, sun glare, sea waves
Tools/Terrain/make_tiles.py       Raw downloads -> cube-face heights, colour, relief and city-light
                                  textures, coast map, climate grid, star CSV
Data/Terrain/<Body>/              heights.r16 (6 faces x 1537^2 int16) + terrain.json
Data/Stars/bsc5.csv               Yale Bright Star Catalog
Data/Parts/*.json                 Part catalog (loaded at startup by UPartCatalogSubsystem)
Data/Parts/custom/*.json          Engines saved in the Engine Lab: their designs, not finished parts
Data/Crafts/*.craft.json          Craft designs (the hangar will save here in Phase 3)
Shaders/                          Ported SebLague HLSL (.ush/.usf), registered with
                                  AddShaderSourceDirectoryMapping
Content/                          Maps/{MainMenu,SpaceCenter,Hangar,Flight} Parts/ Bodies/ FX/ UI/
Data/                             Source data (elevation, imagery, star catalog); git-lfs.
                                  Data/Raw is ignored by git.
ThirdParty/SebLague/              MIT licence + NOTICE of every ported file
Tools/AstroTests/                 Standalone AstroCore test runner + build script
```

## AstroCore (built)
Namespace `astro`. SI units throughout (metres, seconds, kilograms, radians). Angles in data tables are degrees and get converted at the boundary.

| Header | Contents |
|---|---|
| `Astro/Constants.h` | G, AU, g0, J2000, obliquity, unit conversions |
| `Astro/Vec3d.h` | `Vec3d`, `Mat3d`, `Quatd` (double precision) |
| `Astro/Time.h` | Calendar ↔ Julian date ↔ seconds since J2000 |
| `Astro/Kepler.h` | Elliptic and hyperbolic Kepler solvers, anomaly conversions |
| `Astro/Orbit.h` | `Orbit` (Keplerian elements + epoch + μ) ↔ position/velocity, propagation, apsides, period, time to true anomaly |
| `Astro/UniversalPropagator.h` | Universal-variable (Stumpff) propagation, used to cross-check `Orbit` |
| `Astro/Soi.h` | SOI radius; SOI entry search between two orbits, or against a body's own ephemeris; SOI exit time |
| `Astro/Trajectory.h` | Maneuver nodes (prograde/normal/radial Δv at a UT) and their axes; patched-conic prediction (`PredictTrajectory`): a chain of conics split at nodes, SOI exits, SOI entries and impact; encounters, closest approach, apsis times |
| `Astro/Planner.h` | Circularize anywhere; transfer to a moon (window search, aim, periapsis targeting); mid-course correction; burn-time estimate |
| `Astro/Maneuvers.h` | Vis-viva, circular speed, Hohmann transfer |
| `Astro/Rocketry.h` | Tsiolkovsky delta-v, burn time, TWR |
| `Astro/SolarSystem.h` | Body table (GM, radius, rotation, atmosphere id), JPL planet elements, Moon elements, IAU rotation, body positions at UT |
| `Astro/Atmosphere.h` | US Standard Atmosphere 1976 (0–86 km by formula, 86–1000 km tabulated) and a Mars model |
| `Astro/ReferenceFrame.h` | Rotating and free-fall frames for the Unreal world: mapping to BCI, required accelerations, re-centring, mode and body switches |
| `Astro/PreciseTime.h` | Compensated (drift-free) accumulation of universal time |

Rules:
- No UE headers, no globals with mutable state, no allocation in hot paths.
- Everything is deterministic, so the same inputs always give the same outputs. The UE module is built with `FPSemanticsMode.Precise`, because game targets otherwise default to `/fp:fast`.
- Every non-inline declaration carries `ASTROCORE_API` (see `Astro/AstroApi.h`), so other UE modules can link against it.

## AstroCore ↔ Unreal conversions
`Source/PlanetSim/Public/Universe/AstroConversions.h` handles the conversions.
- **Units and axes:** AstroCore is right-handed and in metres; Unreal is left-handed (X forward, Y right, Z up) and in centimetres. Conversion flips Y and scales by 100.
- **Quaternions:** they convert as `(w, x, y, z) → (w, −x, y, −z)`.
- **Picture is preserved:** a counter-clockwise orbit still looks counter-clockwise from above in the editor.
- **Do orbital maths in AstroCore space.** Cross products such as orbit normals point the opposite way in Unreal space.
- **Subtract the floating origin first, in doubles,** then convert the small relative vector.

## Coordinate frames and precision
- UE's double-precision world bounds are about 88 million km, which is less than 1 AU, and Chaos physics works best near the origin. So the whole Solar System never goes into UE world space.
- **Universe frame:** heliocentric, ecliptic J2000, in doubles. Universal Time (UT) is double seconds since J2000 (game time is treated as TT; leap seconds are ignored).
- **Body frames:** body-centred inertial, with axes parallel to the universe frame, for orbits. Body-fixed rotating, from the IAU rotation model, for terrain, landed vessels and launch sites.
- **Physics/render frame (UE world): `astro::ReferenceFrame`**, owned by `AUniverseDirector`. It comes in two kinds:
  - **Rotating** (below about 100 km for Earth, 0.7 × atmosphere height in general):
    - Axes turn with the body, so the pad and ground stand still.
    - Objects get gravity plus centrifugal and Coriolis acceleration.
    - The origin re-centres on the vessel beyond 2 km. Above 300 m/s it also starts drifting with the vessel at constant body-fixed velocity (KSP calls this Krakensbane).
  - **Free-fall** (above that altitude):
    - Axes are inertial, and the origin follows an exact Kepler orbit.
    - Objects get only the tidal difference g(p) − g(origin). A coasting vessel at the origin feels zero acceleration and stays on its analytic orbit however coarse the physics step.
    - The frame re-centres (and re-derives its orbit from the vessel) beyond 1 km or 5 m/s, for example after a burn.
  - **Switching:** rotating ↔ free-fall switches keep the instantaneous axes, so objects keep their orientation; only velocities change by ω × r. There is 5 km of hysteresis.
  - **Drag and heating** (Phase 5) use velocity relative to the rotating air.
- **Physics is synchronous** (`bTickPhysicsAsync=False`, one step per frame, at most 0.1 s). Re-centring teleports physics bodies on the game thread in the same frame that planets and the camera move. With async physics they would disagree for a frame.
- **Drift-free universal time:** UT advances by compensated summation (`astro::PreciseTime`). With a plain `UT += dt` at UT ≈ 1e9 s, rounding drifts the clock rate by parts per million. That would move the free-fall origin along its orbit at the wrong rate relative to physics: centimetres per second of drift.
- **Near bodies vs scaled space:** the current SOI body and its moons within about 5×10⁶ km render at true scale. Farther bodies render as scaled-down stand-ins at a capped distance, keeping their apparent size.

## Simulation loop
- `UUniverseSubsystem` (GameInstance subsystem): UT, warp, planet positions, vessel registry, SOI transitions, origin manager.
- **Bodies:** always on rails (JPL elements + rates; Moon from mean elements with precessing node and apsides).
- **Vessels:** off rails (Chaos rigid body, synchronous physics) within about 2.5 km of the active vessel. Otherwise on rails (`astro::Orbit`, or fixed lat/lon if landed).
- **Per frame (`AUniverseDirector`):**
  - Pre-physics: frame accelerations go on every physics body.
  - Post-physics: UT advances, then the frame re-centres, switches mode or changes SOI body.
  - Last: planets, pad, sun light and sky atmosphere are placed.
  - The orbit camera ticks after that.
- **On-rails warp:** the frame origin *is* the vessel's Kepler orbit. `AdvanceOnRails` splits each step at the exact times of SOI exit, Moon/planet SOI entry, and dropping below the warp altitude (top of the atmosphere, or 10 km on airless bodies).
- **Gravity:** only the current SOI body pulls, applied by us with Chaos gravity off. This matches the on-rails model, so switching modes doesn't make orbits drift.
- **Warp:** 1–4× physics warp (more substeps), then 5×–10,000,000× on rails, blocked in atmosphere, under thrust and below altitude limits.
- **Patched conics:** SOI entry/exit via `astro::Soi`. Moon SOI entries are searched against the Moon's own ephemeris (its orbit turns: apsides advance 0.16°/day, the node regresses), both on rails and in prediction, so a warp lands on the encounter the map showed. A fixed conic of the Moon drifts about 3,000 km in 4 days.

## Flight UI, maneuvers and saves (built in Phase 4)
- **Trajectory:** `AUniverseDirector::GetActiveTrajectory()` predicts the active vessel's patched conics with its maneuver nodes (`astro::PredictTrajectory`). It refreshes every 0.25 s of real time, when the nodes change, when the vessel or SOI changes, and before any planner runs. While the node autopilot burns, node 0 is replaced by what is left of the burn, applied now.
- **Maneuver nodes** belong to the vessel (`AVessel::GetManeuverNodes`, kept in time order) and are saved with it. A node's burn vector is its Δv in the axes of the predicted state just before it, so nodes inside a future SOI (lunar capture) work.
- **Planners** (`astro::Plan*`, wrapped by `AUniverseDirector::Plan*`): circularize at apoapsis/periapsis; **transfer to the Moon** (scan 30 days for the first revolution where the transfer's apoapsis line can point at the Moon's arrival position within 0.4°, aim at the Moon's centre by Nelder–Mead on the conic's closest approach, then move the burn until the patched-conic periapsis reaches the requested altitude); **course correction** (Newton steps on the encounter periapsis, aiming first if there is no encounter); **capture** (circularize at the periapsis in the next SOI).
- **Node autopilot** (`FManeuverAutopilot`): points along the burn, starts half the estimated burn time before the node, integrates delivered Δv (thrust / mass, gravity excluded) and eases the throttle off over the last ~1.5 s. It stages when dry and removes the node when done. **Warp to node** is an on-rails warp that `AdvanceOnRails` ends exactly 60 s before the burn starts.
- **SAS modes:** stability, prograde/retrograde (in the navball's speed mode: surface, orbit or target), normal/anti-normal, radial out/in, maneuver, target/anti-target. Directions come from `AUniverseDirector::GetNavVectors`.
- **HUD** (`APlanetSimFlightHUD`): immediate-mode Canvas widgets, no assets. It has the navball (`PlanetSimNavball`: a shaded sky/ground sphere drawn as Canvas triangles, with pitch ladder, headings and markers), the speed mode, throttle, SAS buttons, orbit/target info, staging, the node editor and planners. On the pad the craft's +X faces east, so W pitches the nose over to the east and the navball horizon is level during the gravity turn.
- **Map view** (`AMapView`): a camera in the same world, far out (Earth and Moon render as themselves). It orbits the vessel or a body with that body's pole up. The HUD draws the trajectory over it, projecting points with the player's view-projection matrix and hiding points behind Earth or the Moon. It shows apsides, encounters (with the body where it will be at that time), impacts, nodes with six drag handles (drag out to change Δv, faster the farther you pull), other vessels, and a tracking list (fly, target, focus). Clicking an orbit adds a node there.
- **Saves:** `SaveGame`/`LoadGame` (F5/F9, `Saved/Saves/<name>.json`). They hold UT, every vessel (craft with part ids, resources, fired stages, flame-outs and part placement; body; BCI state at the centre of mass; inertial attitude; throttle; SAS; nodes), the active vessel, the target and the speed mode. Loading spawns every vessel on rails, then switches to the active one, which builds the frame around it.

## Vessel model (built in Phase 2)
- **Part definitions are JSON** (`Data/Parts/*.json`, parsed into `vessel::PartDefinition`), not `UPrimaryDataAsset`s. They stay diffable and moddable, and no binary assets are needed while parts are procedural. Each part has:
  - id, name, category, dry mass and colour.
  - A **profile**: (z, radius) points of a surface of revolution. This one description gives the visual mesh, the convex collision hull, the volume, the centre of mass and the inertia.
  - **Attach nodes** (`top`, `bottom`, …): position, direction and size.
  - Optional modules: `engine` (vacuum thrust, Isp vacuum/sea level, propellant mass fractions, minimum throttle, throttleable, gimbal, thrust point), `tank` (kg per resource), `decoupler` (detach node, ejection impulse) and `command` (reaction-wheel torque).
- **Craft files** (`Data/Crafts/*.craft.json`): `name`, plus `parts[] {part, parent, parentNode, node, stage}`. Part 0 is the root, and parents come before children. Positions are derived from the attach nodes (`vessel::ResolveAttachments`), and tanks start full.
- **`vessel::VesselModel`** (VesselCore):
  - Mass properties: per-part cylinder inertia plus the parallel-axis term, then principal axes by Jacobi.
  - Staging: stage 0 fires first; engines ignite and decouplers fire.
  - `Decouple()` returns the detached subtrees as new crafts with their positions kept. Each part carries a stable `id` across splits.
  - Fuel flow: breadth-first search through connected parts; decouplers block crossfeed; `NoFlow` resources (solids) stay in their part. Each source drains in proportion to what it holds.
  - Engines: constant mass flow, with thrust following Isp(p). Gimbals deflect toward the commanded torque. An engine flames out when dry.
  - `AnalyzeStages()` simulates the remaining stages for Δv, burn time and start/end mass.
- **`AVessel`** (pawn): **one rigid body**.
  - The hull is a `UProceduralMeshComponent`: one coloured section and one convex collision hull per part.
  - Exact mass, centre of mass and principal inertia are pushed to Chaos every frame (`FPhysicsInterface::SetMass/SetMassSpaceInertiaTensor/SetComLocalPose`). Inertia conditioning is off.
  - Engine force and torque, and wheel torque, are applied each frame. The director's gravity acts at the centre of mass.
  - SAS holds attitude, or points the nose at a target (autopilot), using a PD controller scaled by wheel and gimbal authority.
  - Staging that fires a decoupler rebuilds this hull and spawns the detached piece as a new `AVessel`. Both keep the parent's motion (v + ω × r) and get the decoupler impulse split by mass.
- **Rails packing:** non-active vessels more than 2.5 km away (or all of them during rails warp) are packed into an `astro::Orbit` plus inertial attitude. They're hidden and removed from physics, and unpack within 2.2 km. Packed vessels that dip below the surface are destroyed. All vessel states refer to the **centre of mass**.
- **Since Phase 5:** parts burn up and break on impact. Still to come: joint stress, fuel lines.

## Hangar (built in Phase 3)
- **One map, two scenes:** `APlanetSimGameMode` reads `?mode=hangar|flight` and `?craft=<file>` from the URL. Launch travels to flight with the craft; **H** in flight travels back with it. Universal time lives on the game instance, so it continues across trips. Flights are saved with F5 (Phase 4); travelling to the hangar does not save them.
- **Editing logic is pure C++ (`Vessel/CraftEditing.h`):**
  - `AttachStack`: rotates the child so its node faces the parent's.
  - `AttachSurface`: puts the child's `srf` node on the hit point, pointing into the parent, and keeps it upright. *N* copies spin about the parent's axis and share a symmetry group.
  - `Detach`: picks up the subtree plus its symmetric counterparts.
  - Also `Reroot` (stack paths only), `AutoStage` (by decoupler depth: outermost engines fire first, and each decoupler fires with the engines it exposes), `FindFreeNodes` and `DesignWarnings` (no command part, no engines, unfuelled or unstaged engines, liftoff TWR < 1).
- **Procedural parts:** a catalog entry with a `procedural` block (tank, adapter or nose cone) is shaped per craft part by `diameter`, `length` and `topDiameter`. `vessel::EffectiveDefinition()` derives the profile, nodes, dry mass (per m³ or m²) and tank capacity (volume × fill × the mixture's bulk density). `VesselModel` stores the shaped copies.
- **`AHangarDirector`:** owns the craft, undo/redo (whole-craft snapshots) and the outdoor assembly yard.
  - Placement is previewed by **trial-attaching** the held part on a copy of the craft every frame. The ghost shows the exact result (green = attachable, red = floating), and a click commits that copy.
  - Snapping: the free node nearest the cursor within 40 px on screen, using the held part's node that faces it most directly. Otherwise, surface attach where the mouse ray hits a part (if the held part has an `srf` node).
  - Shows the centre of mass (yellow), the first-stage thrust (magenta) and free nodes (green) as debug draws.
- **`AHangarPawn`:** orbit camera, mouse and keyboard.
- **`SHangarPanel`:** code-built Slate, no assets.
  - Palette with search, categories and stat tooltips.
  - Craft name with New, Save, Load and Launch.
  - Per-stage vacuum and sea-level Δv/TWR, the selected part (procedural size spin boxes), the staging list (earlier/later) and warnings.
- **Not built yet:** thumbnails, fairings (they need enclosure and aero, Phase 5) and fuel lines.

## Aero, heating and landing (built in Phase 5)
Pure logic lives in `Vessel/Aerothermal.h` (VesselCore) and is tested standalone, including whole simulated reentries.
- **Atmosphere:** US76 for Earth and a Mars model (`astro::SampleAtmosphere`). Air velocity is the vessel's velocity relative to the rotating body (no wind yet).
- **Drag cubes** per part, derived from the profile instead of baked from meshes:
  - Side faces: the silhouette area, Cd 1.1.
  - End faces: the up- or down-facing surfaces, each annulus with Newtonian Cd = sin² of its angle to the flow. A cone is slippery nose first and blunt base first.
  - Skin friction for motion along the axis.
  - End faces covered by a stacked neighbour (up to the smaller radius) are removed.
  - Each exposed face pushes along its inward normal with q · Cd · A · exposure · Mach factor (Newtonian; the Mach factor rises to 1.6× at Mach 1.1 and settles to 1.2× hypersonic). Skin friction acts against the motion. Forces act at each part's centre.
  - Because pressure acts along face normals, a tilted body also gets a side force. A capsule is pushed back to fly shield-first (its flat shield pushes along the axis, its sides behind the centre of mass restore it) and makes a little lift. A long rocket's side area ahead of its centre of mass is destabilising, as in reality. With forces along the velocity instead, the capsule flipped and burned up behind its own shield.
- **Heating** per part, with a thin **skin** and an **interior**:
  - Convective input: the Sutton–Graves stagnation flux k·√(ρ/rₙ)·v³ (k per gas; rₙ is the part radius) on the part's frontal area. Area hidden behind parts further upstream in the flow takes only 4% (circle-overlap shielding).
  - Only the skin facing the flow heats and radiates at that temperature (εσT⁴), like KSP's exposed/unexposed skin. It leaks heat inwards; neighbours conduct.
  - Heat shields ablate above 1,200 K: heat carried off ∝ (T − 1200 K), with the Ablator resource consumed at 25 MJ/kg.
  - A part whose skin or interior passes `maxTemperature` is destroyed. `VesselModel::RemovePart` splits whatever hung off it into new vessels.
- **Results** (standalone tests, planar entry from 120 km):
  - LEO, 7.8 km/s at −1.2°: 8.4 g, 25 kPa peak, shield 1,411 K, 23 kg of ablator, splashdown at 9.5 m/s under the parachute. Without the shield the capsule burns up at 72 km.
  - Lunar return, 11 km/s at −6°: 10.9 g, shield 1,903 K, 46 kg of ablator. Without the shield it burns up at 77 km.
- **Parachutes:** armed by staging. A chute opens over 5 s once below 3 km and slower than 300 m/s, and tears off above 25 kPa. Its drag acts at the part's top, so the capsule hangs below it. Aero force per step is capped so it can never remove more than half the air speed (deployment shock, coarse steps at physics warp). The canopy is a procedural dome trailing along the flow.
- **Surface contact** is analytic against the body's sphere, from each part's hull points:
  - Earth's surface is ocean: buoyancy from each part's submerged share of its profile volume, plus water drag. The launch pad keeps its real collision.
  - Airless bodies are hard ground: spring-damper contact per point, stiffness bounded for the step size, with friction. Landing legs (the `leg` module) are softer and survive harder landings.
  - A part that touches down faster than its `crashTolerance` breaks.
- **Flight conditions** (`AVessel::GetConditions`): dynamic pressure and max-Q, Mach, g-force (thrust + aero + contact), hottest part, ablator used, splashed or landed. The HUD shows them.
- **SAS stiffness:** the rate loop closes in 2.5 physics steps (at least 0.1 s), and pointing asks for 1.2 rad/s per radian of error, capped at 0.25 rad/s. Before, a capsule's small inertia gave SAS only ~8 kN·m per radian of error, against ~30 kN·m per radian of aerodynamic torque.
- **Vessels never sleep.** A body with zero velocity (off rails, coasting at the frame origin) would fall asleep, and a sleeping Chaos body ignores torque (forces wake it, torques don't). SAS then barely turned the vessel after a time warp. `ApplyMassProperties` sets `ESleepType::NeverSleep`.
- **Not built yet:** wings and fins (lift), joint stress, terrain (contact is against the smooth sphere), wind.

## VFX and audio (built in Phase 6)
The colour and shape maths is in `FX/FxMath.h` (`PlanetSimFx`), free of actors and tested on its own. Everything is drawn without Niagara or MetaSounds, so it all lives in C++ and needs no hand-made assets.
- **Materials** are scripted: `Tools/ue.ps1 content` runs `Tools/Content/make_assets.py` in a headless editor and writes them to `Content/PlanetSim/Materials` (stored with git-lfs). Rerun it after changing the script.
  - `M_Part`: the lit part material, with `Color` and `Emissive` parameters.
  - `M_FxMesh`: additive, unlit, two-sided. Vertex colour × alpha × `Intensity`, blended between a soft core and a Fresnel rim by `RimMix`. Used by plumes, plasma and the vapour cone.
  - `M_ParticleAdditive` / `M_ParticleTranslucent`: soft round sprites that take colour and alpha from per-instance custom data.
- **Particles** (`AFxManager`, one per world, owned by the director): a CPU pool of up to 5,000 billboards drawn through two instanced static meshes (additive and translucent), turned to face the camera every frame. Each particle has a lifetime, start/end size and colour, drag towards the local air and buoyant rise. They move with the floating origin (`ApplyFrameChange`) and are cleared when the frame is rebuilt or the game goes on rails.
- **Per vessel** (`UVesselFxComponent`, updated from the vessel's physics tick):
  - **Plumes:** one procedural mesh per burning engine, from the nozzle along the exhaust. Ambient pressure sets the shape: a column 1.15× the exit radius wide with up to five shock diamonds at sea level, opening to 7× the exit radius and 24 exit radii long in vacuum, and dimmer as it spreads. Colour comes from the propellants (kerolox orange, hydrolox and methalox blue, solids pale yellow). One point light stands in for all the engines.
  - **Smoke and steam** from the end of each flame, thick in dense air (solids and kerosene smoke, hydrogen and methane steam). Below 150 m, ground clouds billow out across the pad or the sea.
  - **Plasma:** a glowing envelope sized from the vessel's extent along and across the airflow: a bright shock layer standing off the front, wrapping the body and trailing a wake up to 4× longer as heating rises. Its strength comes from the peak Sutton–Graves flux (none below 50 kW/m², full at 650 kW/m²). Its colour shifts from orange at orbital speed to pink by 9.5 km/s and violet by 11 km/s. Sparks stream off the hot side.
  - **Heat glow:** each part's `Emissive` follows its skin temperature as a black-body colour, from 750 K (dull red) towards white.
  - **Vapour cone** around Mach 1 in dense air.
  - **Camera shake** from dynamic pressure, plasma, engines near the ground, and kicks from staging, explosions and splashdown.
  - **Events:** an explosion when a part is destroyed (larger with more propellant aboard, smaller for a burn-up), a puff at each separation, a splash on touchdown in water.
- **Audio:** `UPlanetSimSynth` is a procedural sound wave (white/brown noise through a low-pass filter, plus a low sine), so there are no sound files. Only the active vessel is heard, from the cockpit (not spatialised).
  - Engine rumble grows with thrust. With falling air pressure it gets quieter and duller (35% level in vacuum, only what carries through the structure).
  - Wind and plasma roar with dynamic pressure and heating, and brighten with Mach.
  - Staging thumps, explosions and splashes are one-shot decays.
- **Exposure** is clamped (EV100 0.35–20, `PlanetSim::ClampExposure`) so a vessel in shadow doesn't brighten until every glow turns white.
- **Not built yet:** a ribbon wake trail, RCS puffs, landing dust, sound files (the synth is a placeholder).

## Planets (built in Phase 7)
Pure logic is in TerrainCore (`terrain::`), tested standalone; Unreal side in `Planets/`.
- **Data pipeline:** `Tools/Terrain/make_tiles.py` (numpy + Pillow) reads the raw downloads in `Data/Raw` and resamples them onto the six cube faces:
  - Heights: 1537 × 1537 int16 per face on grid nodes, so neighbouring faces share their edges (`Data/Terrain/<Body>/heights.r16`, git-lfs). Moon from LOLA (half-metre steps, about 1.8 km apart), Earth from ETOPO1 (metres, about 6.5 km apart). `terrain.json` records probe heights read straight from the source (the Apollo 11 site is −1,921 m), which the tests compare against.
  - Colour: 2048² textures per face (Earth 4096²) on texel centres (`Data/Raw/derived`, imported by `Tools/ue.ps1 content` into `Content/PlanetSim/Bodies/<Body>`). Earth's alpha is the water mask.
  - Clouds: procedural 2048² faces (domain-warped noise shaped by the climate belts: wet tropics, dry subtropics, stormy mid-latitudes).
- **Cube sphere:** equal-angle mapping `normalize(n + a·tan(πu/4) + b·tan(πv/4))`; the equatorial faces have east along u and north along v (`Terrain/CubeSphere.h`).
- **Surface height** (`TerrainModel::Height`): the height map (Catmull-Rom within a face) plus detail finer than the data, then flattened around launch sites:
  - Moon: fractal simplex relief (4 km down to metres, a few degrees of slope at every scale) and craters from 1.2 km radius down to 3 m. Craters come from a hashed 3D cell lattice per octave: each cell may own one crater, centred on the sphere, with SebLague's crater shape (cavity, flat floor, raised rim, smooth min/max). Sizes halve each octave with the cell size, which gives the lunar N ∝ D⁻² size distribution.
  - Earth: fractal relief scaled up inland and with height, ridge noise above 800 m, flat coastal plains, nothing under the sea. The pad sits on a disc flattened to sea level (1.5 km, blended out to 4 km).
  - A feature size drops octaves and craters finer than it (fading out between 4× and 2× the size), so coarse chunks are prefiltered.
  - Earth's water is wherever the height is below zero; the visible and solid surface there is sea level.
- **Quadtree** (`Terrain/Quadtree.h`): each face splits while the camera is closer than 1.6 chunk edges, down to about 1.2 m between vertices (level 19 on Earth, 17 on the Moon); chunks beyond the horizon stay coarse. Bodies with air split at least twice within 100 radii (`LodSettings::minLevel`): the middle of a coarsest quad, 320 km wide on Earth, lies 3.8 km under the sphere it stands for, which put it under the sky's floor and so in shadow (rows of dots all over the sea). A chunk's height range comes from its built mesh (children inherit it); a chunk whose range is only inherited can split at most two levels further, so refinement advances level by level instead of exploding with the whole planet's height range. About 700 chunks are drawn standing on the pad, about 180 from 400 km.
- **Chunks** are 32 × 32 quads plus a skirt, built on worker threads (`UE::Tasks`, 16 at a time, 16 uploads per frame) into pooled `UProceduralMeshComponent`s. Positions are relative to each chunk's centre, the chunk is placed relative to the body actor, and the actor at the body's centre in body-fixed axes, so floats stay precise at 1:1. Until a chunk is built its nearest built ancestor is drawn in its place; up to 2,500 built chunks are kept and the least recently used are evicted. The deepest six levels cast shadows.
- **Vertex colours** carry shading hints: R water (one half at the shore, 0 to 1 across the chunk's `shoreWidth`, so the waterline is sharper than the vertices), G how much finer the chunk is than the height data, B brightness variation, A whether R draws the waterline (fine chunks) or the colour map's alpha does (coarse ones, and lakes above 50 m). See the coast map under Phase 11.
- **Shading** (`M_Terrain`): colour texture × tint × vertex brightness, desaturated for the Moon (the LROC map is warmer than the eye sees it); the sea has its own shading (Phase 11).
- **Clouds:** Earth has a lit translucent shell 6 km up (96 × 96 quads per face, grayscale face textures with a finer copy of the map breaking up the edges), drawn from 40 km up and fading out by 12 km so it doesn't sit flat over the launch site.
- **Atmosphere:** the UE SkyAtmosphere at Earth (Phase 1). It can't be scaled, so Earth in scaled space has none.
- **Contact** uses the same surface: each hull point is tested against `SurfaceHeight` at its body-fixed direction, pushes along the terrain normal, and counts as water (buoyancy) where the height is below zero. The HUD shows the height above the ground below 20 km; crashes and lost vessels are judged against the ground, and on-rails warp around airless bodies stays above the highest terrain.
- **Sky** (`ASkyActor`): the Yale Bright Star Catalog as small additive quads on a sphere 4 million km out (beyond every body drawn in 3D, so planets hide the stars behind them), centred on the camera and rotated from ecliptic J2000 each frame. Colour from B−V, brightness 10^(−0.24 m) (compressed like the eye). The planets are points at their ephemeris directions with Mallama & Hilton (2018) magnitudes; on 2026-12-01 Mars is magnitude 0.5, beside Jupiter. Daylight and a sunlit planet in view hide them through auto exposure.
- **Scaled space:** a body farther than the render distance (1 million km) is shrunk towards the camera to half that distance, keeping its apparent size; its terrain still refines for the true camera distance (a handful of coarse chunks).
- **Not built yet:** normal maps for far views, the ported post-process atmosphere for bodies other than Earth, the post-process ocean (waves, depth colour), volumetric clouds, cloud shadows, other planets' surfaces (Phase 8), terrain textures up close beyond vertex shading.
- **GTX 1060:** about 10–12 ms per frame in every planet scene captured (pad, low orbit, high orbit, on the Moon).

## SebLague reuse map
See `ThirdParty/SebLague/NOTICE.md` for the file-by-file list and status.

## Solar System and missions (built in Phase 8)
- **Interplanetary planning** (`Astro/Planner.h`):
  - `SolveLambert`: universal-variable Lambert solver (prograde about the ecliptic pole, no extra revolutions).
  - `FindTransferWindow`: a grid over departure dates and flight times (Hohmann ±50%) polished by Nelder–Mead, minimising ejection delta-v from the parking orbit plus half the arrival speed, plus 1.5 m/s per day of waiting so the nearest good window wins. From 2026-12-01 the Mars window is open at once: 260-day flight, 2.94 km/s arriving.
  - `PlanInterplanetaryTransfer`: the ejection hyperbola for the window's departure excess velocity. A burn point needs to lie within the hyperbola's turn angle of the asymptote; points closer need an outward flight-path angle, solved from the hyperbola's geometry. The planner scans one parking orbit for the cheapest point (the asymptote is usually out of the parking plane), then Newton steps on the burn until the predicted trajectory enters the target's SOI near the wanted periapsis. From a parking orbit lined up with the window it is 3.97 km/s; from a badly tilted one it still works but costs far more.
  - `PlanCorrection` aims at a sibling planet from a planet's SOI or at a planet from the Sun's SOI (prediction horizons scale with the target's year), and `PlanPeriapsisChange` sets the periapsis directly once inside the target's SOI (final entry aim).
  - The director picks the interplanetary planner for a planet target, predicts trajectories 500 days ahead, and `PlaceActiveVesselInParkingOrbitFor` (cheat `PsParking`) parks the vessel in the plane of the next window, as a launch timed for it would.
  - Flown in the test: ejection (a five-minute finite burn that misses slightly), a 90 m/s correction a month out, 0.1 m/s two weeks out, 0.3 m/s inside Mars's SOI: periapsis 24 km against an aim of 25 km.
- **Mars:** MOLA heights (about 3.5 km apart) with Mars detail (rolling relief, fewer and softer craters), the Viking colour mosaic, and the sky atmosphere moved to Mars whenever it is the nearest atmosphere: thin Rayleigh scattering, strong dust (Mie) scattering that absorbs blue, so the sky is butterscotch with a bright glow around the Sun.
- **Mars entry, descent and landing:** the MarsLander (transfer stage, 9 m H-90 aeroshell, pod, M-40 supersonic parachute, hypergolic tank, LD-120 descent engine, three legs). The aeroshell keeps the ballistic coefficient near 195 kg/m²: in the test the entry peaks at 4.3 g and 204 kW/m² at 37 km; the shield comes off and the parachute opens at 8.6 km and 520 m/s, slows the lander to 82 m/s; the engine lights at 1.2 km, the parachute is cut, and the lander touches down on MOLA terrain. A standalone aero test flies the same entry stack through the Mars atmosphere model.
- **Parachutes** open by height above the ground (Mars's surface spans −8 to +21 km). Rails warp never passes a low periapsis and stops at once if it finds itself below the atmosphere.
- **Every planet** has a body actor: Mercury with procedural craters, Venus, Jupiter, Saturn and Neptune with colour maps, Uranus flat; gas giants are smooth spheres with shallow quadtrees. Saturn has its main rings (C, B, Cassini division, A) as a lit translucent annulus.
- **Scaled space** is measured from the camera, so the map view (now out to 600 million km, with Mars in its focus cycle) sees far bodies where they are.
- **Main menu / Space Center** (`AMainMenuHUD`, `mode=menu`, the standalone game's default): the live launch site behind a panel of choices; Esc (F10 in the editor) returns from flight.
- **Not built yet:** docking, rovers and wheels, moons other than ours (Phobos, Deimos, the Galilean moons, Titan), gas giant atmospheres and their crushing depths, atmospheres for more than one body at a time (only the nearest of Earth and Mars has one), launch-window guidance for timing a launch from the pad.
- **GTX 1060:** 9–12 ms per frame in every scene captured, including Mars orbit, the Martian surface and Saturn.

## Visual quality (built in Phase 9)
- **Camera** (`PlanetSim::ApplyCameraLook`, every camera): auto exposure kept within a daylight-to-dusk range with local exposure (a plume and a dark sky stay readable together); bloom (the engine's lens-flare ghosts are off: they were flat discs); a light filmic grade (contrast, saturation, vignette, a hint of chromatic fringing); tuned ambient occlusion; gentle motion blur (none in the map).
- **Sun:** the real 0.53° disc softens shadows; contact shadows; up to four shadow cascades out to 400 m for close-ups (three on Low and Medium); light-shaft bloom, only below 50 km; and the Sun's disc and starburst (Phase 11).
- **Graphics presets** (`Flight/QualitySettings`, `ps.Quality`, `PsQuality`, a menu button): Low, Medium (default), High, Epic. Each sets the engine scalability groups one step above its name (Medium → engine High), shadow resolution and cascades, the anti-aliasing (TAA on Low and Medium, because TSR costs over 5 ms a frame on a GTX 1060; TSR on High and Epic), and PlanetSim's own budgets: ray-march steps (6/8/16/24), heat haze and shock collars (High+, not built yet) and boulder density (rock scatter not built yet).
- **Ray-marched effects** (`M_Plume`, `M_Plasma`, custom HLSL generated by `make_assets.py`): the effect mesh is only a capped cone or cylinder that covers the pixels. Each pixel takes its view ray into the mesh's local space, intersects the analytic volume, and only the far face marches, from the entry (or the camera) to the exit or the opaque scene depth, whichever is nearer (depth testing is off, so a plume entering the ground is cut exactly). Samples are jittered per pixel and frame for TSR to smooth. The meshes hang off the hull so they move with the rendered vessel.
- **Plumes and shock diamonds** (`FxMath`): the exit pressure comes from each engine's two Isps (the gap gives the exit area; exit pressure scales with thrust per exit area: about 43 kPa for the KL-9, 10 kPa for the vacuum engine). From a 7 MPa chamber and gamma 1.22 the jet's fully expanded Mach number and radius follow from isentropic flow, and the cells are Pack and Tam's 1.1 Dj √(Mj² − 1) long: 2.4 exit diameters at liftoff, 5 at 10 km, 11 at 20 km, fading out as the jet balloons (pe/pa from 1.5 to 15); strongly overexpanded jets show Mach disks. The shader draws the jet column and a glowing mixing layer around it, turbulence scrolling downstream, a hot core behind the nozzle, then per cell a thin bright Mach disk and a diamond of recompressed gas. Each propellant has its look: kerosene bright orange and sooty, hydrogen nearly invisible with bright Mach disks, methane blue-violet with pink diamonds, solids dazzling with no visible cells. The engine light flickers.
- **Reentry fire:** a white-hot shock layer standing off the front (stagnation colour about 5200 K), a sheath along the body with noisy flame tongues licking back off the shoulder, and a streaky ionised wake that fades downstream, coloured by `PlasmaColor` (orange to violet with speed); an orange light on the hull; sparks as before.
- **Condensation collar** (`M_Vapor`): strongest through Mach 0.85–1.15 in dense air. A shell then; Phase 11 made it a cloud.
- **Smoke:** camera-facing sprites shaded like lumpy spheres from the atmosphere's sun (wrapped diffuse plus sky light, so pad clouds are bright on the sunny side and grey underneath), billowy noise edges with a random rotation per puff, and soft depth fade where they meet the ground.
- **Spacecraft** (`M_Part`, `Materials/Parts/MI_Part_<Finish>`): parts have texture coordinates in metres (u around an even number of metres, v along the profile) and tangents; a finish picks a CC0 texture set whose brightness varies around the part's colour, with roughness, metalness, normals and AO from the set. Paint has panel seams (welds every 2.5 m, fainter seams every 2 m around) and slightly different panel shades. Soot and char (`Char`, by part id) build up: engines darken as they burn, skin above about 650 K chars, and it never comes back.
- **Ground detail** (`M_Terrain`, `Materials/Terrain/MI_Terrain_<Body>`): each pixel's detail position is its position in the chunk (full float precision) plus the chunk's offset from its origin snapped to 4096 m (custom primitive data), so textures tiling at powers of two continue seamlessly across chunks; a procedural mesh keeps only 16-bit UVs, too coarse for this. Triplanar ground and rock textures in body-fixed axes, blended by slope (rock above about 25–40°), modulate the colour map's brightness at 8 m (Earth) or 4 m, 32 m and 256 m scales, fading with distance; whiteout-blended detail normals; snow above 3,800 m on Earth. The Moon gets regolith, Mars sand ripples and red rock, Earth grass and rock.
- **Relief from afar:** `make_tiles.py normals` bakes per-face maps of the surface normal's deviation from the radial (2048 px for the Moon and Mars, 1024 for Earth). Where the mesh is coarser than the height data the shader takes the map's normal, so craters and ridges show from orbit.
- **Frame time** (GTX 1060, 1080p, Medium): 12.6–15.2 ms in every scene captured (plume close-up, max-Q, reentry, Moon and Mars surfaces, Earth from orbit and from 2.5 km).
- **Not built yet:** boulder scatter, pad steam and landing dust as separate effects.

## Weather and clouds (built in Phase 10)
- **WeatherCore** (`Source/WeatherCore`, plain C++ like TerrainCore, also in the standalone tests): Earth's weather as a pure function of UT, so time warp, saves and jumps need no state.
  - **Ground:** `Data/Weather/earth_climate.bin` (1° grid from the height data: land, elevation, distance to the coast, smoothed land, cool upwelling coasts off California, Peru, Namibia, north-west Africa and western Australia).
  - **Climate belts:** the rain belt (ITCZ) follows the thermal equator a month behind the Sun, swinging further over continents (the monsoons); subtropical highs near 27°; storm tracks near 48°, stronger in winter; polar stratus; afternoon convection over moist land; morning fog on cool coasts; dry land suppresses clouds.
  - **Storms** from a hashed schedule per basin and day: 8 extratropical basins (winter-heavy) whose cyclones drift east and poleward for 3–7 days, drawn as comma clouds (warm-front shield from cirrus to nimbostratus, a cold-front line of cumulonimbus with anvils, comma head, dry slot, open cells behind, warm-sector stratus) winding up as they occlude; 6 tropical-cyclone basins in their seasons (eye, eyewall, spiral bands, cirrus canopy) that track west, recurve, and decay over land and cold water.
  - **Noise** drifting east with the steering wind, re-seeded every 8 hours and cross-faded, so the sky moves and evolves without popping; each layer covers its regime's target fraction of the sky (thresholds at the noise's quantiles). Thin cirrus drifts over every latitude, the clear subtropics too.
  - **Output:** low cover, convective depth (stratus .. cumulonimbus), mid cover, high cover, wind, precipitation and cloud base, as two RGBA maps (1024 × 512). The model covers about 0.6 of the planet (observed: about 0.67).
- **In the game** (`UPlanetWeather`): maps rebuilt on a worker thread every minute of game time (at once after a jump of hours), uploaded to two textures.
- **Volumetric clouds** (`M_VolumetricClouds`, `Shaders/Public/Clouds.ush`, UE's volumetric cloud renderer on the sky atmosphere's planet, Earth only):
  - **Two stages** (rebuilt in Phase 11), because the renderer asks twice per sample: first a conservative density, then, where that isn't zero, everything else.
    - `PlanetSimCloudShape`: weather maps and large shapes as a signed distance in km into the cloud, plus what the second stage needs to know (height in the cloud, kind, how ragged, the thin layers), packed into three floats. The renderer passes them on through the VolumetricAdvancedMaterialInput node.
    - `PlanetSimCloudDetail`: billows, wisps, thin layers and light from that answer. The old shader did all of its work twice.
    - Where the first stage says zero the ray strides ahead (`r.VolumetricCloud.StepSizeOnZeroConservativeDensity`, 2 steps on Medium and High). `r.VolumetricCloud.EmptySpaceSkipping` does nothing here: it needs a material output this material doesn't have.
  - **Cumulus:** a field of cells of every size from 10 km to 1 km, gathered by a 90 km and a 360 km pattern that can't close the gaps between cells entirely. The distance above the threshold gives each cloud its dome; finer cells put turrets on it; billows at four scales (2.7 km to 100 m) bulge out of the surface. Outlines change with height, so clouds aren't extruded blocks. Clouds near the threshold are ragged: thin, frayed, full of holes, with shreds around them.
  - **Broken decks turn into small cumulus** (`PSCCumulus`): where less than about half the sky is covered, low clouds are domes whatever the weather maps call them. Pieces of a stratus slab had flat tops and steep walls, which looked like boxes near the horizon.
  - **Stratus** is the same field, flat, a few hundred metres thick with rifts, thinner towards them. **Altocumulus** (3–5 km) has rows of small cells where broken and a smooth sheet where overcast. **Cirrus** falls out of the top 3 km in long curved fibres drawn out along the parallels, moving east at 25 m/s, with wider veils.
  - Noise is drawn out along parallels, not along the wind where the camera is: anchored thousands of km away, a wind-aligned pattern slid by whole clouds whenever that wind turned a little. Noise read at several scales is turned (a rotation made of whole numbers over 3) so the scales never line up in rows.
  - **No repeats:** a noise tile read straight comes back every few tens of km. Every read goes through a whole-number rotation (`PSCTurn`, closing only after 15 tiles), so the slice the clouds make of the noise is tilted against the tile; and that slice wanders up and down through the noise over 200–400 km (`PSCWander`), so places a whole number of tiles apart show different parts of it. The pattern closes after 5400 km.
  - Each noise read picks its mip from what a pixel covers at that distance (`PixelAngle`, set by the director).
  - `MP_AMBIENT_OCCLUSION` scales the sky light: less in creases and at the base.
  - **Cumulonimbus** (`PSCStorm`): one continuous shape from base to anvil. The updraft is a Worley cell read at the point's place on the ground, so a column stays put with height; the same cell blurred says how strong the storm is. Strong storms reach the tropopause (16.5 km in the tropics, 9 km at the poles), where the blurred cell takes over with a lower bar and spreads into a flat anvil pushed downwind; weaker ones stop lower. 3D noise pushes the sides into turrets (fetched only near the surface). A broad noise field gathers storms into complexes whose anvils merge; where the maps are overcast at every level (a cyclone's core) they merge into one shield. Shaped offline in numpy against the baked noise before porting.
  - The anvil is thick over its storm and thins out to a torn rim that frays into cirrus.
  - **Hurricanes** (`PSCCyclone`, `PSCShield`): the weather maps have texels of 39 km, as wide as an eye, so the storm's core is drawn from numbers instead. `UPlanetWeather::NearestCyclone` gives the strongest tropical cyclone near the camera (centre, reach, eye radius: `WeatherModel::CoreOf`); the director passes it on as `CloudCyclone` in `MPC_PlanetSim`. Around it the noise is read from a direction turned about the centre, more the nearer it is, which winds clouds into spiral bands. The shield is an overcast of cumulonimbus with a clear eye, an eyewall that leans outwards, rain bands and a canopy of cirrus that frays at its rim. Billows are for the eyewall: further out its top is ice drawn out by the outflow (`silk`), smooth, with streaks that wind outwards. The flat shell uses the same code, so nothing changes shape on the way out.
  - All noise channels are normalised to mean 0.5, spread 0.2, so thresholds carve cleanly instead of breaking into specks. Lightning flickers in active towers.
  - Drift: the whole field moves as one by an offset the director integrates from the wind where the camera is (wrapped every 5400 km, where every noise closes). Drifting each point by its own wind × time would shear the noise into ribs wherever the wind changes.
  - Twilight: past the terminator only the sky lights clouds and ground. The sky light is captured where the camera is (from orbit: in sunlight), so the terrain's ambient occlusion and the clouds' albedo carry a twilight factor from the Sun's elevation at the point (dipped for a cloud's height), relative to the camera's own: full while the Sun is up there, then falling by e every 1.5°. On the ground "up" is the planet's radial, not the surface normal: with the wave normal the sea broke into black patches at low sun. Sunset colours come from the engine: each cloud sample takes the Sun's light through the atmosphere.
  - Lit by the engine (multiple scattering, sky light, atmosphere transmittance, so sunsets colour the clouds). `PsCloudParam MultiScattering`, `MultiScatteringOcclusion` and `MultiScatteringEccentricity` tune how much light gets deep into them (0.75, occlusion 0.22). Contrast between billows comes from the density's own gradient; a higher occlusion made the shaded sides sooty.
  - Cloud shadows on the ground and the vessel come from a map under the camera reaching 40–250 km (further from higher up). The engine doesn't check its bounds and repeats its border texels, which drew dark bands across the ground from orbit, so the shader fades clouds out of the shadow pass before the edge. The map is 320/576/1024/1536 px by preset: the engine makes it 512 px times the light's resolution scale (4 here), limited by `r.VolumetricCloud.ShadowMap.MaxResolution`. Its temporal filter stays off: in UE 5.8 the game thread resets that filter's history while the render thread uses it, and the game asserted in four runs out of six.
  - The volumetric clouds are drawn out to 60,000 km; the flat cloud shell (`M_Clouds`, drawn from the same weather map) takes over from there to 90,000 km (`ps.CloudShellKm`, `ACelestialBodyActor::CloudShellShare`). The shell used to start at 1500 km: it looked beige and blotchy, and was lit on the night side.
  - The maps are read up to ~30 km off (warped by noise) so cloud areas get ragged edges.
  - Quality presets set the samples per ray (the engine takes 96 × the component's scale: Low/Medium/High/Epic 128/192/384/768 along view rays, 4/5/10/16 towards the Sun over 3/5/8/12 km), how far rays reach (50/100/150/220 km), the stride over clear air and the cloud shadow map (the shadow pass skips cirrus and detail); half the samples above the layer and about a quarter from 250 km up. The low-resolution clouds are composited with a jittered upsample so TAA can blend their noise (the default bilateral upsample left a dot per traced pixel). What grain was left came from steps of 780 m, as long as the clouds: each ray hit or missed them by chance. The presets also set the sky atmosphere's ray samples (10/12/48/96), which it needs per pixel when seen from space.
  - **How the traced clouds are put on screen depends on the altitude** (`PlanetSimQuality::UpdateCloudView`, every frame). The engine stores a cloud's depth as a 16-bit float in km, so in steps of 0.25 km from 400 km away and 8 km from 12,000 km; its usual mode rejects samples by that depth.
    - Below 30 km: render target mode 0, jittered upsample (High: mode 1, traced at half resolution every frame, 2–4 ms dearer on a GTX 1060). Mode 2 brings the grain back here.
    - 30–3000 km: mode 2 (traced at a quarter, rebuilt at full resolution over 16 frames), which only tests whether there is cloud or not. Far sharper from orbit at no extra cost.
    - Above 3000 km: mode 0 with the bilateral upsample (4), which keeps the limb clean; mode 2 draws rings from there.
    - Epic uses mode 1 below 3000 km.
  - **Under a deck of low clouds** (`AUniverseDirector::UnderDeck`) its underside fills the sky, and steps of 0.5 km smeared it: rays get 256/480/720/1024 samples over 40/45/60/90 km instead, steps of 0.1 km. That costs 2.5 ms on Medium; rays end in the deck soon.
  - Above 30 km the air in front of the clouds is traced for each pixel (`r.VolumetricCloud.HighQualityAerialPerspective`). The engine's usual volume reaches only 96 km from the camera, so from orbit there was no air in front of the clouds at all, and low ones showed the bare yellowish sunlight of their height.
  - Low and Medium use dynamic resolution (`r.DynamicRes`): a frame that would miss 60 fps is drawn at 65–87% instead of 87% of the screen's resolution.
  - Editor builds compile the cloud material's shaders the first time (minutes; cached after); the director creates the cloud component only once they exist, because the engine's cloud shadow pass can't run on a fallback material. `Tools/warm_shaders.ps1` runs the game until they are ready. A packaged game ships them compiled.
- **CloudLab** (`Tools/CloudLab/cloudlab.py`): an offline viewer for `Clouds.ush`, because the game takes 25 minutes to compile a change. A small D3D11 program compiles the shader in a second, marches it the way the engine does, feeds it WeatherCore's maps for 1 December 2026 and prints GPU times. Views: ground, cumulus, above, air, orbit, limb, sunset, globe, storm, cirrus, hurricane, eye, aurora, auroraorbit (with `cyclone=1`, lat and lon count from the strongest cyclone's centre; `hours=6800` is mid-September; `--lab` picks the shader: `lab.hlsl` for clouds, `aurora.hlsl`); weather, camera, Sun and sampling can be overridden (`python Tools/CloudLab/cloudlab.py --set width=960,height=540 orbit storm/night:sunel=-3`). Pictures go to `Intermediate/CloudLab`. `map=<file>` writes the raw weather map.
- **Aurora and airglow** (`AAuroraActor`, `Shaders/Public/Aurora.ush`, WeatherCore's `Weather/Aurora.h`):
  - When and where: `AuroraActivity(UT)` (quiet 0.2–0.5 with storms over a day or so, a pure function of time) and an oval around each geomagnetic pole, 17° away on average, 3° further on the midnight side and up to 10° further in a storm.
  - Curtains hang along the magnetic dipole's field lines in folded arcs, 1–5 km thick: green from 100 km with a sharp lower edge, red above 200 km, violet rays and a pink hem when strong.
  - A curtain is far thinner than any step a ray can afford, so a step doesn't sample the glow: it takes the distance to the curtain at both its ends and integrates the glow between them.
  - It is traced into a small texture (30–75% of the screen by preset, 12–40 steps) with the last picture reprojected into it, then drawn over the stars: behind clouds and land from below (`M_Aurora`), in front of the Earth from above 60 km (`M_AuroraSpace`).
  - Rays thinner than a texel of that texture came out as rows of dots. So each frame traces another place within the texel, and the noise that makes the rays is read no finer than half a pixel (`PixelAngle`).
  - It isn't traced where it couldn't be seen (`CouldBeSeen`: daylight, too far from the oval, beyond 150,000 km), and costs nothing there.
  - The airglow is a thin green line on the limb from 60–4000 km up.
  - `PsAurora <0-1>` sets the activity (−1: the model's), `ps.AuroraBrightness` the strength. `PsGoToWeather aurora <height m> 0` takes you to the clearest dark place by the oval with the camera facing the curtains (`FindAuroraVantage`).
- **Haze:** the engine's air is far clearer than real air (optical depth 0.005; a clear day has 0.05). `WeatherHaze` makes it 8 to 20 times hazier by low cloud and rain where the camera is, 8 seen from high up (`ps.Haze` scales it). Distant ground and clouds now fade into the horizon instead of ending in a pale strip.
- **Not built yet:** rain shafts, the weather affecting flight (wind, gusts), Mars's water-ice clouds and dust storms.

## Space realism (Phase 11, in progress)
- **The Sun** (`ASkyActor`, `AUniverseDirector::UpdateSunView`):
  - Where there is air the sky atmosphere draws the disc (darker at the limb, reddened, behind clouds); in space the sky actor draws its own.
  - The glare is one additive quad with a baked pattern (`Tools/Content/make_glare.py`): the squared Fourier transform of a slightly uneven seven-bladed aperture with dust, summed over wavelengths, so red spreads further than blue. Fourteen rays.
  - Its strength is how much of the disc the camera sees: planets and moons cover it smoothly over the disc's 0.27° radius, a ray against the hull hides it behind the vessel, air dims and reddens it, cloud from the weather model veils it. `ps.SunGlare` scales it.
  - Stars and planets disappear in a daylight sky (Sun up and the camera below roughly 45 km).
  - Light shafts run only below 50 km with the Sun above the horizon: in space they smeared the Sun into a white box, and at night they drew beams from the city lights.
- **The sea** (`M_Terrain`'s sea block, `Tools/Content/make_waves.py`):
  - A tileable 512 px patch of choppy wind waves storing slopes, the slope squared and how folded each crest is, sampled at three sizes and turned to the wind of the weather map (`SeaWind`).
  - Wave steepness follows Cox and Munk: slope variance 0.003 + 0.00512 × wind (m/s). Mip levels flatten the slopes but keep their square; the variance a pixel can't show becomes GGX roughness (alpha² = that variance). The glitter path is therefore the same width from 30 m and from orbit, and no surface is smooth, which is what had made the sun's reflection look like plastic.
  - Specular 0.255 (water, 2% reflection face on); whitecap cover from the wind (Monahan). Waves that would mirror something below the horizon are folded back up.
- **The coast** (`terrain::CoastMap`, `Data/Terrain/Earth/coast.bin`):
  - ETOPO1 at 6.5 km and the colour map at 2.4 km disagreed about where the shore was. `make_tiles.py coast` takes the land/water border from the colour map (with the heights deciding about dark land and shallow sea) and stores the signed distance to it, int8 steps of 100 m, in tiles near coasts only.
  - `TerrainModel` adds fractal noise (5 km down to metres) to that distance and bends the heights to it: land rises from the shore, the sea floor falls away, polders and Death Valley stay dry. Contact, buoyancy and the drawn waterline all use it. The noise fades out on coarse chunks that couldn't show it, and `HeightAndShore` returns both answers from one lookup; SimplexNoise uses lookup tables (same values, faster).
- **The shore** (`M_Terrain`): pale shallows, three rows of breakers rolling in (26 m apart, 9 s period), lacy wash, and a beach 10–50 m wide, wet by the water, none on slopes. All of it blurs out with distance.
- **Earth's colour** is 4096 px per face with the sea's map noise smoothed away. These maps are kept fully resident (`SetForceMipLevelsToBeResident`): texture streaming left them blurred on the terrain in some runs.
- **City lights** (`T_Earth_Lights`, from Black Marble): emissive past the terminator, following the same twilight as the clouds, warm in colour.
- **Sunlight** is coloured per pixel (`bPerPixelAtmosphereTransmittance`). The engine's shortcut colours all of it as on the ground right under the camera, taking world Z as up; world Z here is the planet's or the ecliptic's axis, so in orbit the ship, the sea and the land got a dim orange sunset light. It had also been the reason for the washed-out sea and land from high up.
  - Per pixel, everything under the sky's sphere is in shadow, so that sphere lies below the lowest land (`AtmosphereFloorKm`: 0.45 km under sea level on Earth, 8.5 km on Mars) with the densities scaled to match.
- **Camera exposure** (`ApplyCameraLook`): the meter's bias is +0.4 stops, not the engine's +1, which whited out painted tanks. It never goes darker than a daylight exposure (EV 2.5 with the game's 10-lux Sun): a view full of sunlit cloud, as over a hurricane, had come out mid-grey. In sunlight above the air the exposure doesn't open up for the black sky around the ship (`DarkestExposure`).
- **White balance** (`WhiteBalance`): 6500 K in space, where the Sun's light is the reference; 5600 K low in the air by day, as a camera set to daylight. It doesn't follow the Sun into the evening, so sunsets keep their colour.
- **Sky light:** its black lower hemisphere is off. The engine means "below world Z", but world axes here are the planet's or the ecliptic's, so it blacked out half of the real sky. In orbit the shaded side of a vessel now gets the Earth's light.
- **Burns** end on the exact frame fraction their delta-v is reached (`LimitNextBurn`), so a second course correction can turn out to be nothing at all: `PlanCourseCorrection` then says "On course: no correction needed." and plans no node.
- **Camera:** kept at least 2 m above the ground.
- **Frame time** (GTX 1060, 1080p, Medium): pad 13.0 ms, liftoff 12.9, shore 13.3, storm field 15.1, cumulus 10.4, cirrus 14.4, clouds at sunset 13.7, from 200 km at sunset 16.3, low orbit 13.8, hurricane 15.7, from 20,000 km 10.4, Earth far off 8.7, aurora 14.3, night side 11.8, total eclipse 9.6 to 16.0, moonlit ground 14.0, parachute 15.0, shock waves 15.9, engine close up 15.1, hangar 6.3.
- **The Milky Way** (`M_MilkyWay`, a sphere behind the stars): NASA's Deep Star Maps 2020 (8192 × 4096, Gaia and other catalogues, celestial coordinates). `Tools/Content/make_milkyway.py` square-root encodes it; the sky actor turns each direction from the ecliptic to right ascension and declination. It follows `StarVisibility`, so a lit planet or a daylight sky hides it; `ps.MilkyWay` scales it. In a total eclipse it gives way to the ring of sunset all round the horizon (`ASkyActor::HorizonGlow`, drawn on the same sphere). The map is blurred a little before it is stored, round on the sky (so wider across the map towards the poles), except where that would lose something small and bright (the Magellanic Clouds).
- **Eclipses and shadows in space** (`AUniverseDirector::UpdateSunShadows`, `Shaders/Public/SunShadow.ush`, AstroCore's `Astro/Eclipse.h`):
  - Up to two planets or moons that could hide the Sun from the camera or from another body in view go into the parameter collection. `M_SunShadow`, a light function on the Sun, works out for each pixel how much of the Sun's disc they leave: the Moon's umbra and penumbra on the Earth, the night side of a moon without air for a ship behind it. With none, the Sun has no light function and it costs nothing.
  - The sky atmosphere draws its own planet's shadow already, as far as the Moon.
  - In the Earth's air an eclipse dims the light itself (`EclipseHere`), so the whole sky goes dark. `ps.EclipseSky` (0.035) of the daylight stays: light from outside the shadow, which the engine's sky doesn't have. The stars, the corona (`M_Corona`) and the planets follow the true share of the disc left (`GetEclipseShare`) and come out when it is gone.
  - Seen from above 25 km, the air in the Moon's shadow must go dark too, but the engine's sky knows nothing of it: `M_EclipseAir`, a post-process that is only there then, darkens each pixel by the shadow where its ray is in the air.
  - `FindEclipse` searches the ephemeris. The first one after the game's start is on 6 February 2027, as in reality.
  - `PsEclipse <solar|total|lunar> <height m> <minutes later>` goes there.
- **Light at night** (`PSNightLight` in the terrain's emissive): moonlight on the Earth and its clouds by the Moon's phase, earthshine on the Moon by the Earth's, and the red light of a lunar eclipse. `ps.NightLight` scales moonlight and earthshine; both are far brighter than they really are next to sunlight, as the eye and a long exposure see them, and only for a camera that is in the dark itself. Vessels get theirs from `ShineLight`, a second directional light without shadows on a lighting channel of their own.
- **Transonic flight** (`PlanetSimFx::CollarStations`): condensation forms where the air speeds up round a shoulder, so there is a collar behind each one along the stack, up to four: a long one at the strongest, short rings at the others. `M_Vapor` ray-marches each one (14 steps) as a cloud of noise drawn out along the flow: a sharp front at the shoulder, soft sides, a torn back. The outline it looks for shoulders in bridges gaps (an engine inside an interstage).
- **Refraction** (High and Epic, `PlanetSimQuality::HeatHaze`; `ps.HeatHaze 1` with `r.RefractionQuality 2` turns it on below): offsets in radians, through the engine's distortion pass. It costs about 0.3 ms.
  - `M_HeatHaze`: turbulence in a cone behind each burning engine (with the air's density) and behind a reentering vessel.
  - `M_ShockWave`: the shock waves off nose and tail, cones of half-angle asin(1/M), from Mach 1.03 in dense air. Light bends most where it grazes them, so they show as thin lines.
- **Not built yet:** High and Epic are not tuned yet (waiting for the RTX 5070).

## Parts (built in Phase 12)
- **Fixed parts are modelled in Blender** (`Tools/Blender`, headless): `blender -b --factory-startup -P Tools/Blender/build_parts.py -- [ids] [--preview]`.
  - `kit.py`: lathes, pipes along curves, flanges and bolt rings, Rao bells, lofts, panels on a curved skin, crumpled foil. Pieces become one mesh: smooth where the surface is, sharp at edges.
  - `parts.py`: one function per part, from the part's numbers in `core_parts.json`. 15 parts plus the leg's foot: the engines (KL-9 with nine nozzles, KV-980, HV-110, LD-45, LD-120, S-12), the C-1 capsule, the P-1 probe core, heat shields, decouplers, parachutes, the L-3 leg.
  - No part has textures of its own. A material slot picks a finish (paint, metal, nozzle, copper, gold foil, blanket, glass, rubber, ...) that tiles in metres; vertex colours carry occlusion (R), edge wear (G) and where soot and heat collect (B). `M_Part` reads all three.
  - Output: `Data/Raw/derived/Parts/SM_<id>.fbx` with a fingerprint, imported by `make_assets.py` with four detail levels (100, 45, 16 and 4% of the triangles; skipped when the fingerprint hasn't changed). A commandlet has to load the `StaticMeshEditor` module itself, or `set_lods` silently does nothing. `PLANETSIM_ASSETS=parts,fx` limits a content run to those groups (parts, site, fx, sky, terrain, clouds), which keeps the cloud shader from being remade. `clouds` is `MPC_PlanetSim`, extended in place because other materials refer to it, and the two cloud materials.
- **In the game** (`Vessels/PartModels`): a static mesh over the part's lathe section, which is then invisible. Mass, drag, collision and contact stay with the profile. The hangar does the same, also for the ghost of a held part.
- **Procedural parts** (`PartMeshBuilder`): tanks get a skirt and dome at free ends, weld bands, a stringered intertank, a cable tunnel and a feed line, by rule and size. Stringers are low with sloped sides: the shadows of steep ones were thinner than the shadow map's texels and came out as broken lines.
- **Interstages** (`vessel::UpdateShrouds`): where a liquid engine stands on something, that part carries a stringered shroud around it, as wide as the parts at its ends. It stays with the lower stage at separation. Heat shields and decouplers above an engine get none. It is saved with the craft.
- **Engines seen from outside:** `nozzleRadius`, `nozzleRing` and `nozzleRingRadius` place a cluster's flames (the plume material raymarches the ring and lets the flames merge); `nozzleTemperature` is what an uncooled bell glows at after some seconds of burning. In vacuum the plume is a wide, thin cone that fades as it spreads.
- **Nozzles swing** (`PlanetSim::TurnNozzles`): a part whose engine gimbals has a second model, `SM_<id>_gimbal`, with all that turns, about `gimbalZ` on its axis. In `parts.py` a piece says so itself (`Piece.swings`); an actuator's rod swings and its cylinder doesn't. The KL-9's is one engine, placed nine times. Both models are shaded with everything else of the part around them, and what is seen from inside a bell never gets darker than half (`inner`).
- **Landing legs** (`LegModule.travel`, `moveTime`): `CraftPart.legDown` is where a leg goes, `legDeploy` where it is.
  - `StowLegs` draws them in on a craft that doesn't stand on them (a lander on top of its rocket).
  - G moves them; below 500 m on the way down they come out by themselves.
  - The foot is a mesh of its own that slides in the mast and gives as the ground pushes it. The contact points move with it.
- **Parachutes** (`Vessels/CanopyMesh`): a procedural canopy with 32 gores that bulge between their seams, a vent, a scalloped skirt and lines of fixed length. Its triangles are the same way round whatever its shape, as they stay while it fills. It is rebuilt only while it fills, and sways and breathes by its transform. The cloth lets some daylight through.
- **Hangar light:** the sun from the camera's side and a warmer sky light, so a part's own colours show.

## Launch complex (built in Phase 13)
- **What the vessel stands on** stays `ALaunchPadActor`: an invisible plate whose top is the launch table's (14 m above sea level), and two boxes for the mound's halves (12 m), either side of the trench. Everything else is scenery.
- **The models** (`Tools/Blender/launch_site.py`, one function each, exported by `build_site.py`) use the same `kit.py` as the parts: 35 of them, from the pad's mound, deflector and launch table to the service tower's storey, the VAB and four plants.
  - `build(..., inset=)` traces the occlusion a little in from each face's corners. A long girder's corners all sit in its joints, which had made whole trusses black.
  - Finishes are `MI_Site_*` (`SITE_FINISHES`, `M_Site`: the part material plus blotches, streaks and rust), `M_ChainLink` and `M_Leaf`. Plants have detail levels of their own (`PLANT_LODS`), since leaves vanish when simplified much.
- **The layout** is `Data/Sites/cape.json`: models at metres east, north and up from the middle of the pad, and rows (fences, lamps, pipe racks). `ASiteActor` reads it, spreads out the rows, lets each place drop with the Earth's curve and makes one instanced mesh per model with its own cull distance. `AUniverseDirector` moves it with the Earth and hides it when the camera is far away.
- **The ground** (`Tools/Content/make_site_ground.py`): one map says where asphalt, concrete, gravel and lawn are, drawn from the layout; `M_Terrain` mixes them in with their own tiling textures. A second map holds the street lamps' pools of light. The same script scatters about 17,000 plants (`cape_plants.json`), in stands, off the roads and out of the water. `terrain::FlatSite`s keep the ground level.
- **The tower fits the vessel** (`ASiteActor::FitTo`): as many 8 m storeys as it needs, a crew arm if it carries people, an umbilical near the top of each big tank (at least 4 m apart), hold-down arms at the radius of its foot.
- **The arms hold it** (`AVessel::UpdateHoldDown`): engines take 2.6 s to reach full thrust (`vessel::EngineStart` scales thrust and flow, and the flames). Until then the vessel can't move, whatever they push. Once the thrust is more than its weight by 1% the arms let go, solid boosters light, and the arms and the tower's swing back within 5 s. With less thrust it stays held and says so. An engine that lights in the air or on another pad starts at once, as before.
- **Effects at the pad** (`UVesselFxComponent::UpdatePad`):
  - Flames go down the hole in the table, and what they make comes out of both ends of the trench.
  - The deluge: water from the table's eight nozzles from ignition until 14 s after the vessel has gone.
  - Tanks with oxygen, hydrogen or methane vent white wisps until the engines start. Then ice falls off them.
  - Smoke and steam drift with the weather model's wind at the ground, and the flames light them (`AFxManager::SetGlow`), which shows at night.
  - Sprites are drawn from the furthest to the nearest. Each keeps its own shape (a seed in its custom data), and instances come and go in steps of 256, as adding and removing them is slow.
- **At night** (`UpdateLights`): lamps, windows and floodlights come on as the Sun goes from 6° to −1°; four masts light the pad, two spots the VAB's front, four lamps the tower; red beacons blink. The city-lights map fades out within 25 km of the camera, where its pixels showed as orange ground.
- **The hangar** is the VAB's high bay (`AHangarDirector::BuildBay`): walls between the camera and the craft aren't drawn, but still cast shadows. Through the door is `BayGround` (small faces near the middle: one huge box's depth was so imprecise that it showed through the floor) and the pad 2.6 km away.
- **Frame time** (GTX 1060, 1080p, Medium): pad 15.9 ms, pad close up 16.3, vents 13.8, ignition 13.7, steam out of the trench 15.1, the same at night 16.1, liftoff 15.9, the complex by day 13.0, from high up 15.8, from low down 15.5, at night 16.3, at dusk 15.8, launch table 15.5, crew arm 16.3, space center 16.1, from high over it 16.6, at night 12.7, test stand 16.4, palms and scrub 14.6, hangar 13.5. All measured in one go on 2026-12-03; runs of the same scene differ by up to 2 ms.

## Engine Lab and test stand (built in Phase 14)
- **EngineCore** (`Source/EngineCore`, namespace `rocket`, plain C++ with standalone tests):
  - `Thermo`: chemical equilibrium of H, O, C and N gases from NASA's polynomials (Gibbs energy, element potentials), the flame's temperature from the propellants' enthalpies, and the expansion through the throat to the exit, still reacting on the way. There is no table of results: chamber temperature, c* and Isp are worked out, and agree with published CEA figures.
  - `EngineDesign` → `Evaluate` → `EnginePerformance`: flows, Isp at any pressure outside (with the flow tearing off an overexpanded bell), the pumps' power against the turbines' per cycle (pressure-fed, gas generator, staged combustion, full-flow, expander), heat flux and wall temperature at the throat, masses by component, sizes, cost, rated burn time, risks, and problems in plain words. `Impossible` ones can't be saved. Within about 5% on Isp and 25% on mass of real engines of seven classes.
  - `EngineRun`: start-up, throttle lag, shutdown, wear, warnings, failures (hard start, burn-through, turbopump, instability, torn bell, worn out). The same design, seed and commands always give the same run.
  - `EngineMesh`: the model, sized from the figures: the bell and chamber follow the inner wall's contour, pumps grow with their power, pipes run between the ports they join. Two pieces, one of which swings with the gimbal.
- **Own engines as parts** (`Vessels/CustomEngines`): `Data/Parts/custom/<id>.json` holds the design only. The part (`rocket::MakePart`) and its model are made from it when needed, so better maths improves saved engines too. Models are `UStaticMesh`es made at run time with three levels of detail; in editor builds the section info map has to be filled, or every section gets the material of its number. `SetCustomEngineDirectory` moves the folder, for tests.
- **Engine Lab** (`?mode=enginelab`, `AEngineLabDirector`, `AEngineLabPawn`, `SEngineLabPanel`): a hall (`SM_Site_Lab*`) with the engine on the crane's hook. A changed number is worked out at once. The model follows on a worker thread, coarse while a slider moves and then in full. The reflections are a captured sky light taken from where the engine hangs. The charts are `SLineChart` (`UI/PanelWidgets`).
- **Test stand** (`?mode=teststand`, `AEngineTestDirector`, `SEngineTestPanel`): the real stand at the cape. The engine is a vessel of one part, held still, with `AVessel::FEngineTest` in place of its own engine figures, so it burns, sounds and glows as in flight. The flame meets the bucket and leaves to the north as steam. The altitude cell (`SM_Site_TestShell`) closes round the engine, open towards the camera, and is pumped down to the air of any height up to 80 km. An engine that has run its rated time counts as tested.
- **The flame's shader** is `Shaders/Public/Plume.ush` since this phase, shared by `M_Plume` and the offline viewer (`python Tools/CloudLab/cloudlab.py --lab plume.hlsl --clouds Shaders/Public/Plume.ush --set width=1600,height=900 plume plume/day:u0=1.2,exposure=0.35`: six propellants side by side). Flames now also hide what is behind them (`Opaque`, alpha composite), soot lights up some diameters on, and Mach disks are cup-shaped with a glow behind them. `FxMath`'s `FlameLight` says how much light each propellant's flame casts: hydrogen's is hardly a tenth of kerosene's.
- **Frame time** (GTX 1060, 1080p, Medium): Lab 8–10 ms; stand 12–15 ms, from outside with the steam cloud 16–17 ms.
- **Frame time of the whole game after the fixes that followed** (round clouds, the hurricane's eye, hold-down arms, swinging nozzles; same machine and preset, all measured in one go on 2026-12-03, so these replace the lists of the earlier phases where a scene is in both):
  - Sky: hurricane 16.3 ms, its eye 16.0, low orbit 13.9, cumulus 12.5, deck 15.3, storm field 15.8, the same from high up 15.9, front 15.2.
  - Pad: 16.1, close up 16.5, vents 14.5, ignition 14.3, steam out of the trench 16.4, the same at night 16.6, liftoff 16.2, launch table 15.9, crew arm 15.9.
  - Complex: 16.2, by day 14.9, from low down 16.1, from high up 16.5, at night 16.2, at dusk 16.1; space center 15.9, from high over it 15.8; test stand 15.7.
  - Vessel: plume close up 16.6–17.0 in three runs (at the limit of 16.6), swinging nozzles 10.8, engine cluster 8.8, interstage 11.0, hangar 12.9.

## Verification
- **AstroCore + VesselCore standalone:** `Tools/AstroTests/build_tests.ps1` builds and runs the tests with MSVC only.
- **End-to-end:** PIE tests (`PlanetSim.Flight.*`, `PlanetSim.Vessel.*`, `PlanetSim.Hangar.*`, `PlanetSim.FlightUi.*`) cover:
  - 30 days of rails warp, and the Moon SOI transition.
  - The rocket standing on the pad, then lifting off.
  - An autopilot ascent to orbit with staging and booster packing.
  - Building, saving and launching a craft in the hangar.
  - SAS modes, the node autopilot against the prediction, the map view and vessel switching, a save/load round trip.
  - The Phase 4 milestone: from a 200 km parking orbit, plan the Moon transfer, warp to it and fly it, plan and fly a mid-course correction, then capture into low lunar orbit, all with maneuver nodes.
  - The torque response after a rails warp (the sleeping-body bug).
  - Phase 5 (`PlanetSim.Aero.*`): realistic max-Q on the ascent. The capsule survives LEO and 11 km/s reentries with its shield and splashes down under the parachute; without the shield it burns up.
  - Phase 6 (`PlanetSim.Fx.*`): the plume is far wider in vacuum than at sea level and the engine sounds muffled; 7.8 and 11 km/s reentries glow, throw sparks, shake and roar; separations and explosions make particles that die away.
  - Phase 14 (`PlanetSim.EngineLab.*`): designs survive their files, and bad files are refused; every preset has a model that fits its profile, with the right material on every section at every level; in the Lab, changed numbers change the engine, saving makes it a part that the hangar has, and an impossible one is refused; on the stand an engine reaches its sea-level thrust, swings its bell, gains thrust in the altitude cell and passes its rated time; an engine with too long a bell is shut down in time, or torn apart if left alone, and runs on in the cell. Standalone EngineCore tests: heat capacities, equilibrium, flame temperatures against CEA, seven real engines, cycle limits, flow separation, sane figures for designs all over the range, runs, and closed meshes.
  - Phase 13 (`PlanetSim.Site.*`): every model of the layout exists, and no plant hangs in the air or stands in water; the tower, arms and umbilicals suit the vessel, reach it without going into it, and are out of its way after liftoff; tanks vent until ignition, then the deluge runs; a lander comes to rest on the mound; the ground is flat and dry; the arms hold the rocket while its engines build their thrust, and below its weight, and let go at full thrust.
  - Phase 12 (`PlanetSim.Parts.*`, `PlanetSim.Visual.*`): every fixed part has a model within its profile's bounds, engines that gimbal a second one that swings about a point over its bell, tanks carry their structure, the interstage leaves with the lower stage, legs are out on the pad, go in, and come out near the ground, the canopy fills on its lines with every triangle facing its normal; sunlight is per pixel and the sky's sphere lies under the land; aurora only where it could be seen.
  - Phase 10 (`PlanetSim.Clouds.*`): the weather maps exist from the start, the same UT gives the same maps, hours later they have changed, and they rebuild in the background as game time passes; the volumetric clouds are drawn from the pad and low orbit, hand over to the shell far out (150,000 km) and vanish when the atmosphere is on Mars; the material is told of the strongest cyclone near the camera. Standalone WeatherCore tests: the climate grid, determinism, the rain belt following the Sun (12°N in July, south of the equator in January), clear subtropics, about two-thirds cover, storms drifting east, tropical cyclones only in season, strong ones with an eye, stratocumulus off Peru and a clear Sahara, smooth change minute to minute, ranges.
  - Phase 9 (`PlanetSim.Visual.*`): shock-cell spacing at sea level, 10 and 20 km and in vacuum, Mach disks, exit pressure, the propellant looks; part texture coordinates (an even number of metres around, metres along) and tangents; finishes from the catalogue and from modules, a material for every part; the graphics presets. A standalone TerrainCore test checks that detail coordinates line up across chunk edges.
  - Phase 8 (`PlanetSim.Mars.*`): from a parking orbit lined up with the window, plan and fly the ejection, two mid-course corrections and a final one inside Mars's SOI (periapsis within 10 km of the aim); and from that approach, entry behind the aeroshell, parachute, powered landing on MOLA terrain. Standalone tests cover the Lambert solver, the December 2026 window, the transfer and correction planners, the final periapsis correction and a Mars entry in the aero model.
  - Phase 7 (`PlanetSim.Planets.*`): terrain refines to full detail around the pad and coarsens from orbit; a lander descends under a simple controller and touches down at Tranquility Base on LOLA terrain (ground 1,894 m below the reference sphere, LOLA 1,920 m); the star catalogue loads and Mars sits within 0.002° of its ephemeris direction at a believable magnitude; the Moon in scaled space keeps its apparent size. Standalone TerrainCore tests cover the cube mapping, noise, craters (no seams), height-map sampling across face edges, quadtree tiling and chunk meshes, and check the Moon and Earth data at known places.
- **Screenshots:** `Tools/shots.ps1 <names>` runs the game (ignoring the mouse and keyboard, and without saving its preset) for each named scene and saves `Saved/Shots/<name>.png` with its mean and slowest frame times (`PLANETSIM_SHOT_RES=1920x1080` for the frame budget, `PLANETSIM_SHOT_PROFILE=1` for a GPU profile). The effects and materials were tuned this way, since the automation tests run without rendering.
- **UE automation:** `Tools/ue.ps1 test` builds the editor and runs every `PlanetSim.*` test headless (`-NullRHI`). It reads the results from `Saved/Logs/AutomationTests.log`.
- **Functional test maps:** scripted ascent to orbit, reentry with and without a shield, staging splits, craft JSON round trip, long-warp drift.

## Risks
| Risk | Mitigation |
|---|---|
| Precision at 1:1 | Frames above, tested in Phase 1 before any content |
| Only one SkyAtmosphere / VolumetricCloud per scene | Move them to the current body; ported post-process atmosphere for the rest |
| Terrain data size | Cube-face tiles, generation budget, moderate-resolution elevation data plus noise detail |
| Fast collisions | Continuous collision detection; distant objects stay on rails |
| Art workload | Procedural tanks, fairings and adapters first |
