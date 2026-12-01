# PlanetSim — Technical Architecture

See [GDD.md](GDD.md) for the game design and roadmap.

## Project layout
```
PlanetSim.uproject
Source/AstroCore/                 Plain C++20, no UE types: orbits, Kepler solver, patched conics,
                                  planet positions and rotation, atmosphere models, rocketry maths.
                                  Built two ways: as a UE module, and as the standalone test exe
                                  in Tools/AstroTests.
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
Tools/ue.ps1                      build / test / editor / projectfiles helper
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
- **Flight conditions** (`AVessel::GetConditions`): dynamic pressure and max-Q, Mach, g-force (thrust + aero + contact), hottest part, ablator used, splashed or landed. The HUD shows them. Parts glow orange to white as their skin passes 800 K (a stand-in for Phase 6's plasma).
- **SAS stiffness:** the rate loop closes in 2.5 physics steps (at least 0.1 s), and pointing asks for 1.2 rad/s per radian of error, capped at 0.25 rad/s. Before, a capsule's small inertia gave SAS only ~8 kN·m per radian of error, against ~30 kN·m per radian of aerodynamic torque.
- **Vessels never sleep.** A body with zero velocity (off rails, coasting at the frame origin) would fall asleep, and a sleeping Chaos body ignores torque (forces wake it, torques don't). SAS then barely turned the vessel after a time warp. `ApplyMassProperties` sets `ESleepType::NeverSleep`.
- **Not built yet:** wings and fins (lift), joint stress, terrain (contact is against the smooth sphere), wind.

## Rendering
- **Terrain:** cube-sphere quadtree of 33×33-vertex chunks with skirts, split by on-screen error (max depth about 18 for Earth). Generated asynchronously; positions stored as doubles relative to the origin. Collision only near the vessel.
- **Heights:** real elevation data (16-bit cube-face tiles) plus SebLague's ported fractal, ridge and crater noise.
- **Shading:** global colour maps (streaming virtual textures) seen from orbit, blending to SebLague's ported slope/height triplanar biome shading up close.
- **Atmosphere:** UE SkyAtmosphere moves to the current SOI body. SebLague's ported post-process atmosphere covers every other body.
- **Clouds:** UE Volumetric Cloud on Earth, with noise baked by the ported Clouds generator, plus a 2D shell for distant views.
- **Ocean:** SebLague's ported post-process ocean.
- **Sky and light:** sun light aimed from the sun to the origin; planet-shadow maths; star field from the Yale Bright Star Catalog.
- **GTX 1060 budget:** Lumen and Nanite off, cascaded shadows, TSR, scalability presets.

## SebLague reuse map
See `ThirdParty/SebLague/NOTICE.md` for the file-by-file list and status.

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
