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
Source/PlanetSimShaders/          PostConfigInit module mapping Shaders/ to "/PlanetSim"
Source/PlanetSim/                 Runtime game module: Universe/ Planets/ Vessels/ Parts/ Hangar/
                                  Flight/ UI/ FX/ Save/
Source/PlanetSimEditor/           Editor tools: elevation → cube-face tiles, drag-cube baker,
                                  cloud-noise baker, part validator
Source/PlanetSimTests/            Automation tests; Private/AstroCore/ and Private/VesselCore/ hold
                                  the cases shared with the standalone runner
Tools/ue.ps1                      build / test / editor / projectfiles / content helper
Tools/Content/make_assets.py      Builds the materials under Content/PlanetSim (editor Python)
Tools/shots.ps1                   Captures named screenshot scenes (pad, liftoff, reentry, ...)
Tools/Terrain/make_tiles.py       Raw downloads -> cube-face heights, colour and cloud textures, star CSV
Data/Terrain/<Body>/              heights.r16 (6 faces x 1537^2 int16) + terrain.json
Data/Stars/bsc5.csv               Yale Bright Star Catalog
Data/Parts/*.json                 Part catalog (loaded at startup by UPartCatalogSubsystem)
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
- **Not built yet:** heat haze, a ribbon wake trail, RCS puffs, landing dust, sound files (the synth is a placeholder).

## Planets (built in Phase 7)
Pure logic is in TerrainCore (`terrain::`), tested standalone; Unreal side in `Planets/`.
- **Data pipeline:** `Tools/Terrain/make_tiles.py` (numpy + Pillow) reads the raw downloads in `Data/Raw` and resamples them onto the six cube faces:
  - Heights: 1537 × 1537 int16 per face on grid nodes, so neighbouring faces share their edges (`Data/Terrain/<Body>/heights.r16`, git-lfs). Moon from LOLA (half-metre steps, about 1.8 km apart), Earth from ETOPO1 (metres, about 6.5 km apart). `terrain.json` records probe heights read straight from the source (the Apollo 11 site is −1,921 m), which the tests compare against.
  - Colour: 2048² textures per face on texel centres (`Data/Raw/derived`, imported by `Tools/ue.ps1 content` into `Content/PlanetSim/Bodies/<Body>`). Earth's alpha is the water mask.
  - Clouds: procedural 2048² faces (domain-warped noise shaped by the climate belts: wet tropics, dry subtropics, stormy mid-latitudes).
- **Cube sphere:** equal-angle mapping `normalize(n + a·tan(πu/4) + b·tan(πv/4))`; the equatorial faces have east along u and north along v (`Terrain/CubeSphere.h`).
- **Surface height** (`TerrainModel::Height`): the height map (Catmull-Rom within a face) plus detail finer than the data, then flattened around launch sites:
  - Moon: fractal simplex relief (4 km down to metres, a few degrees of slope at every scale) and craters from 1.2 km radius down to 3 m. Craters come from a hashed 3D cell lattice per octave: each cell may own one crater, centred on the sphere, with SebLague's crater shape (cavity, flat floor, raised rim, smooth min/max). Sizes halve each octave with the cell size, which gives the lunar N ∝ D⁻² size distribution.
  - Earth: fractal relief scaled up inland and with height, ridge noise above 800 m, flat coastal plains, nothing under the sea. The pad sits on a disc flattened to sea level (1.5 km, blended out to 4 km).
  - A feature size drops octaves and craters finer than it (fading out between 4× and 2× the size), so coarse chunks are prefiltered.
  - Earth's water is wherever the height is below zero; the visible and solid surface there is sea level.
- **Quadtree** (`Terrain/Quadtree.h`): each face splits while the camera is closer than 1.6 chunk edges, down to about 1.2 m between vertices (level 19 on Earth, 17 on the Moon); chunks beyond the horizon stay coarse. A chunk's height range comes from its built mesh (children inherit it); a chunk whose range is only inherited can split at most two levels further, so refinement advances level by level instead of exploding with the whole planet's height range. About 700 chunks are drawn standing on the pad, about 180 from 400 km.
- **Chunks** are 32 × 32 quads plus a skirt, built on worker threads (`UE::Tasks`, 16 at a time, 16 uploads per frame) into pooled `UProceduralMeshComponent`s. Positions are relative to each chunk's centre, the chunk is placed relative to the body actor, and the actor at the body's centre in body-fixed axes, so floats stay precise at 1:1. Until a chunk is built its nearest built ancestor is drawn in its place; up to 2,500 built chunks are kept and the least recently used are evicted. The deepest six levels cast shadows.
- **Vertex colours** carry shading hints: R water (any height below zero), G how much finer the chunk is than the height data, B brightness variation. `M_Terrain` takes water and coastlines from the vertices close up and from the texture's alpha far away, so coastlines follow the smooth heights instead of 5 km texels.
- **Shading** (`M_Terrain`): colour texture × tint × vertex brightness, desaturated for the Moon (the LROC map is warmer than the eye sees it); water gets a dark sea colour close up and low roughness with higher specular, which gives the sun glint from orbit.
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
- **Camera** (`PlanetSim::ApplyCameraLook`, every camera): auto exposure kept within a daylight-to-dusk range with local exposure (a plume and a dark sky stay readable together); bloom and faint lens flares; a light filmic grade (contrast, saturation, vignette, a hint of chromatic fringing); tuned ambient occlusion; gentle motion blur (none in the map).
- **Sun:** the real 0.53° disc softens shadows; contact shadows; up to four shadow cascades out to 400 m for close-ups (three on Low and Medium); light-shaft bloom; and in the sky actor a very bright disc at the Sun's true size, hidden by planets, whose glare comes from the camera's bloom and flares.
- **Graphics presets** (`Flight/QualitySettings`, `ps.Quality`, `PsQuality`, a menu button): Low, Medium (default), High, Epic. Each sets the engine scalability groups one step above its name (Medium → engine High), shadow resolution and cascades, the anti-aliasing (TAA on Low and Medium, because TSR costs over 5 ms a frame on a GTX 1060; TSR on High and Epic), and PlanetSim's own budgets: ray-march steps (6/8/16/24), heat haze and shock collars (High+, not built yet) and boulder density (rock scatter not built yet).
- **Ray-marched effects** (`M_Plume`, `M_Plasma`, custom HLSL generated by `make_assets.py`): the effect mesh is only a capped cone or cylinder that covers the pixels. Each pixel takes its view ray into the mesh's local space, intersects the analytic volume, and only the far face marches, from the entry (or the camera) to the exit or the opaque scene depth, whichever is nearer (depth testing is off, so a plume entering the ground is cut exactly). Samples are jittered per pixel and frame for TSR to smooth. The meshes hang off the hull so they move with the rendered vessel.
- **Plumes and shock diamonds** (`FxMath`): the exit pressure comes from each engine's two Isps (the gap gives the exit area; exit pressure scales with thrust per exit area: about 43 kPa for the KL-9, 10 kPa for the vacuum engine). From a 7 MPa chamber and gamma 1.22 the jet's fully expanded Mach number and radius follow from isentropic flow, and the cells are Pack and Tam's 1.1 Dj √(Mj² − 1) long: 2.4 exit diameters at liftoff, 5 at 10 km, 11 at 20 km, fading out as the jet balloons (pe/pa from 1.5 to 15); strongly overexpanded jets show Mach disks. The shader draws the jet column and a glowing mixing layer around it, turbulence scrolling downstream, a hot core behind the nozzle, then per cell a thin bright Mach disk and a diamond of recompressed gas. Each propellant has its look: kerosene bright orange and sooty, hydrogen nearly invisible with bright Mach disks, methane blue-violet with pink diamonds, solids dazzling with no visible cells. The engine light flickers.
- **Reentry fire:** a white-hot shock layer standing off the front (stagnation colour about 5200 K), a sheath along the body with noisy flame tongues licking back off the shoulder, and a streaky ionised wake that fades downstream, coloured by `PlasmaColor` (orange to violet with speed); an orange light on the hull; sparks as before.
- **Condensation collar** (`M_Vapor`): a lit translucent bell from just outside the widest part of the vessel, solid at its sharp leading edge, noise-eroded and torn further back, strongest through Mach 0.85–1.15 in dense air.
- **Smoke:** camera-facing sprites shaded like lumpy spheres from the atmosphere's sun (wrapped diffuse plus sky light, so pad clouds are bright on the sunny side and grey underneath), billowy noise edges with a random rotation per puff, and soft depth fade where they meet the ground.
- **Spacecraft** (`M_Part`, `Materials/Parts/MI_Part_<Finish>`): parts have texture coordinates in metres (u around an even number of metres, v along the profile) and tangents; a finish picks a CC0 texture set whose brightness varies around the part's colour, with roughness, metalness, normals and AO from the set. Paint has panel seams (welds every 2.5 m, fainter seams every 2 m around) and slightly different panel shades. Soot and char (`Char`, by part id) build up: engines darken as they burn, skin above about 650 K chars, and it never comes back.
- **Ground detail** (`M_Terrain`, `Materials/Terrain/MI_Terrain_<Body>`): each pixel's detail position is its position in the chunk (full float precision) plus the chunk's offset from its origin snapped to 4096 m (custom primitive data), so textures tiling at powers of two continue seamlessly across chunks; a procedural mesh keeps only 16-bit UVs, too coarse for this. Triplanar ground and rock textures in body-fixed axes, blended by slope (rock above about 25–40°), modulate the colour map's brightness at 8 m (Earth) or 4 m, 32 m and 256 m scales, fading with distance; whiteout-blended detail normals; snow above 3,800 m on Earth. The Moon gets regolith, Mars sand ripples and red rock, Earth grass and rock.
- **Relief from afar:** `make_tiles.py normals` bakes per-face maps of the surface normal's deviation from the radial (2048 px for the Moon and Mars, 1024 for Earth). Where the mesh is coarser than the height data the shader takes the map's normal, so craters and ridges show from orbit.
- **Water:** on Earth's seas, crossing swell and chop (wavelengths that divide the detail period, each fading before it would alias) and surf along the coast.
- **Frame time** (GTX 1060, 1080p, Medium): 12.6–15.2 ms in every scene captured (plume close-up, max-Q, reentry, Moon and Mars surfaces, Earth from orbit and from 2.5 km).
- **Not built yet:** heat haze and Mach-cone refraction (High+), shock collars along the stack, volumetric clouds, boulder scatter, night-side city lights, pad steam and landing dust as separate effects.

## Weather and clouds (built in Phase 10)
- **WeatherCore** (`Source/WeatherCore`, plain C++ like TerrainCore, also in the standalone tests): Earth's weather as a pure function of UT, so time warp, saves and jumps need no state.
  - **Ground:** `Data/Weather/earth_climate.bin` (1° grid from the height data: land, elevation, distance to the coast, smoothed land, cool upwelling coasts off California, Peru, Namibia, north-west Africa and western Australia).
  - **Climate belts:** the rain belt (ITCZ) follows the thermal equator a month behind the Sun, swinging further over continents (the monsoons); subtropical highs near 27°; storm tracks near 48°, stronger in winter; polar stratus; afternoon convection over moist land; morning fog on cool coasts; dry land suppresses clouds.
  - **Storms** from a hashed schedule per basin and day: 8 extratropical basins (winter-heavy) whose cyclones drift east and poleward for 3–7 days, drawn as comma clouds (warm-front shield from cirrus to nimbostratus, a cold-front line of cumulonimbus with anvils, comma head, dry slot, open cells behind, warm-sector stratus) winding up as they occlude; 6 tropical-cyclone basins in their seasons (eye, eyewall, spiral bands, cirrus canopy) that track west, recurve, and decay over land and cold water.
  - **Noise** drifting east with the steering wind, re-seeded every 8 hours and cross-faded, so the sky moves and evolves without popping; each layer covers its regime's target fraction of the sky (thresholds at the noise's quantiles).
  - **Output:** low cover, convective depth (stratus .. cumulonimbus), mid cover, high cover, wind, precipitation and cloud base, as two RGBA maps (1024 × 512). The model covers about 0.6 of the planet (observed: about 0.67).
- **In the game** (`UPlanetWeather`): maps rebuilt on a worker thread every minute of game time (at once after a jump of hours), uploaded to two textures.
- **Volumetric clouds** (`M_VolumetricClouds`, `Shaders/Public/Clouds.ush`, UE's volumetric cloud renderer on the sky atmosphere's planet, Earth only):
  - Height profiles per type from the maps: stratus decks a few hundred metres thick with closed cells, cumulus with flat bases at the condensation level and rounded tops, altostratus at 3–5 km, cirrus streaked along the wind and thin enough to see through.
  - **Cumulonimbus** (`PSCStorm`): one continuous shape from base to anvil. The updraft is a Worley cell read at the point's place on the ground, so a column stays put with height; the same cell blurred says how strong the storm is. Strong storms reach the tropopause (16.5 km in the tropics, 9 km at the poles), where the blurred cell takes over with a lower bar and spreads into a flat anvil pushed downwind; weaker ones stop lower. 3D noise pushes the sides into turrets (fetched only near the surface). A broad noise field gathers storms into complexes whose anvils merge; where the maps are overcast at every level (a cyclone's core) they merge into one shield. Shaped offline in numpy against the baked noise before porting.
  - Shapes carved from baked noise by coverage: one rounded cloud per Worley cell, sized and merged by Perlin–Worley (all noise channels normalised to mean 0.5, spread 0.2, so shapes carve cleanly instead of breaking into specks), eroded by Worley detail within ~20 km. Far away the noise is read from blurrier mips. Layered clouds use noise flattened 2.5× vertically. Lightning flickers in active towers.
  - Drift: the whole field moves as one by an offset the director integrates from the wind where the camera is (wrapped every 1080 km, a multiple of every noise tile). Drifting each point by its own wind × time would shear the noise into ribs wherever the wind changes.
  - Twilight: past the terminator only the sky lights clouds and ground. The sky light is captured where the camera is (from orbit: in sunlight), so the terrain's ambient occlusion and the clouds' albedo carry a twilight factor from the Sun's elevation at the point (dipped for a cloud's height), relative to the camera's own: full while the Sun is up there, then falling by e every 1.5°. Sunset colours come from the engine: each cloud sample takes the Sun's light through the atmosphere.
  - Lit by the engine (multiple scattering, sky light, atmosphere transmittance, so sunsets colour the clouds). `PsCloudParam MultiScattering`, `MultiScatteringOcclusion` and `MultiScatteringEccentricity` tune how much light gets deep into them.
  - Cloud shadows on the ground and the vessel come from a map under the camera reaching 40–250 km (further from higher up). The engine doesn't check its bounds and repeats its border texels, which drew dark bands across the ground from orbit, so the shader fades clouds out of the shadow pass before the edge.
  - From 1500–2500 km up the flat cloud shell (`M_Clouds`, drawn from the same weather map) takes over.
  - Below the maps' resolution the shader adds its own organisation: the maps are read up to ~30 km off (warped by noise) so cloud areas get ragged edges, and low clouds gather into clusters and clear patches somewhat drawn out along the wind.
  - Quality presets set the samples per ray (the engine takes 96 × the component's scale: Low/Medium/High/Epic 80/128/256/512 along view rays, 4/6/10/16 towards the Sun over 3/5/8/12 km), how far rays reach (50/100/150/220 km), empty-space skipping and the cloud shadow map (the shadow pass skips cirrus and detail); fewer samples from orbit. The low-resolution clouds are composited with a jittered upsample so TAA can blend their noise (the default bilateral upsample left a dot per traced pixel). Low and Medium trace clouds at quarter resolution and rebuild them over frames; High traces at half resolution above 30 km (crisper, about 4 ms dearer from orbit on a GTX 1060), Epic always. The presets also set the sky atmosphere's ray samples (16/24/64/128), which it needs per pixel when seen from space.
  - Editor builds compile the cloud material's shaders the first time (minutes; cached after); the director creates the cloud component only once they exist, because the engine's cloud shadow pass can't run on a fallback material. `Tools/warm_shaders.ps1` runs the game until they are ready. A packaged game ships them compiled.
- **Not built yet:** rain shafts, the weather affecting flight (wind, gusts), Mars's water-ice clouds and dust storms.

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
  - Phase 10 (`PlanetSim.Clouds.*`): the weather maps exist from the start, the same UT gives the same maps, hours later they have changed, and they rebuild in the background as game time passes; the volumetric clouds are drawn from the pad and low orbit, hand over to the shell far out and vanish when the atmosphere is on Mars. Standalone WeatherCore tests: the climate grid, determinism, the rain belt following the Sun (12°N in July, south of the equator in January), clear subtropics, about two-thirds cover, storms drifting east, tropical cyclones only in season, stratocumulus off Peru and a clear Sahara, smooth change minute to minute, ranges.
  - Phase 9 (`PlanetSim.Visual.*`): shock-cell spacing at sea level, 10 and 20 km and in vacuum, Mach disks, exit pressure, the propellant looks; part texture coordinates (an even number of metres around, metres along) and tangents; finishes from the catalogue and from modules, a material for every part; the graphics presets. A standalone TerrainCore test checks that detail coordinates line up across chunk edges.
  - Phase 8 (`PlanetSim.Mars.*`): from a parking orbit lined up with the window, plan and fly the ejection, two mid-course corrections and a final one inside Mars's SOI (periapsis within 10 km of the aim); and from that approach, entry behind the aeroshell, parachute, powered landing on MOLA terrain. Standalone tests cover the Lambert solver, the December 2026 window, the transfer and correction planners, the final periapsis correction and a Mars entry in the aero model.
  - Phase 7 (`PlanetSim.Planets.*`): terrain refines to full detail around the pad and coarsens from orbit; a lander descends under a simple controller and touches down at Tranquility Base on LOLA terrain (ground 1,894 m below the reference sphere, LOLA 1,920 m); the star catalogue loads and Mars sits within 0.002° of its ephemeris direction at a believable magnitude; the Moon in scaled space keeps its apparent size. Standalone TerrainCore tests cover the cube mapping, noise, craters (no seams), height-map sampling across face edges, quadtree tiling and chunk meshes, and check the Moon and Earth data at known places.
- **Screenshots:** `Tools/shots.ps1 <names>` runs the game for each named scene and saves `Saved/Shots/<name>.png` with its mean frame time (`PLANETSIM_SHOT_RES=1920x1080` for the frame budget, `PLANETSIM_SHOT_PROFILE=1` for a GPU profile). The effects and materials were tuned this way, since the automation tests run without rendering.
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
