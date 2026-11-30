# PlanetSim — Technical Architecture

See [GDD.md](GDD.md) for the game design and roadmap.

## Project layout
```
PlanetSim.uproject
Source/AstroCore/                 Plain C++20, no UE types: orbits, Kepler solver, patched conics,
                                  planet positions and rotation, atmosphere models, rocketry maths.
                                  Built two ways: as a UE module, and as the standalone test exe
                                  in Tools/AstroTests.
Source/PlanetSimShaders/          PostConfigInit module mapping Shaders/ to "/PlanetSim"
Source/PlanetSim/                 Runtime game module: Universe/ Planets/ Vessels/ Parts/ Hangar/
                                  Flight/ UI/ FX/ Save/
Source/PlanetSimEditor/           Editor tools: elevation → cube-face tiles, drag-cube baker,
                                  cloud-noise baker, part validator
Source/PlanetSimTests/            Automation tests; Private/AstroCore/ holds the AstroCore cases
                                  shared with the standalone runner
Tools/ue.ps1                      build / test / editor / projectfiles helper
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
| `Astro/Soi.h` | SOI radius; SOI entry search between two orbits; SOI exit time |
| `Astro/Maneuvers.h` | Vis-viva, circular speed, Hohmann transfer |
| `Astro/Rocketry.h` | Tsiolkovsky delta-v, burn time, TWR |
| `Astro/SolarSystem.h` | Body table (GM, radius, rotation, atmosphere id), JPL planet elements, Moon elements, IAU rotation, body positions at UT |
| `Astro/Atmosphere.h` | US Standard Atmosphere 1976 (0–86 km by formula, 86–1000 km tabulated) and a Mars model |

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
- **Physics/render frame (UE world):**
  - The origin follows the active vessel and re-centres when the vessel is more than 2 km away.
  - Velocity re-centres once the frame speed passes 300 m/s (KSP calls this Krakensbane).
  - Drag and heating use velocity relative to the rotating air.
- **Frame axes:** body-fixed rotating below a per-body altitude (about 100 km for Earth), applying Coriolis and centrifugal forces. Inertial above that altitude.
- **Near bodies vs scaled space:** the current SOI body and its moons within about 5×10⁶ km render at true scale. Farther bodies render as scaled-down stand-ins at a capped distance, keeping their apparent size.

## Simulation loop
- `UUniverseSubsystem` (GameInstance subsystem): UT, warp, planet positions, vessel registry, SOI transitions, origin manager.
- **Bodies:** always on rails (JPL elements + rates; Moon from mean elements with precessing node and apsides).
- **Vessels:** off rails (Chaos rigid body, fixed async physics tick of about 50 Hz) within about 2.5 km of the active vessel. Otherwise on rails (`astro::Orbit`, or fixed lat/lon if landed).
- **Gravity:** only the current SOI body pulls, applied by us with Chaos gravity off. This matches the on-rails model, so switching modes doesn't make orbits drift.
- **Warp:** 1–4× physics warp (more substeps), then 5×–10,000,000× on rails, blocked in atmosphere, under thrust and below altitude limits.
- **Patched conics:** SOI entry/exit via `astro::Soi`. The predicted chain feeds the map view. Maneuver nodes are delta-v (prograde/normal/radial) at a UT.

## Vessel model
- **`UPartDefinition`** (PrimaryDataAsset):
  - Mesh with sockets `Node_Top`, `Node_Bottom`, `Node_Srf*` (attach nodes with size class).
  - Dry mass, max temperature, thermal mass, crash tolerance, joint strength.
  - Baked drag cube, attach rules, and instanced `UPartModule`s.
- **Modules:** CommandCore, Engine, Tank, Decoupler, ReactionWheel, RCS, AeroSurface/ControlSurface, Parachute, HeatShield, LandingLeg (raycast spring-damper), SolarPanel, Battery, Fairing, LaunchClamp, DockingPort.
- **Craft file** (`Saved/Crafts/*.craft.json`): `parts[] {id, def, parentId, parentNode, childNode, localTransform, symmetryGroup, stage, moduleState{}}`, plus `stages[]`, `name` and `version`.
- **`AVessel`:**
  - The root part simulates; the other parts' colliders are welded to it, giving one Chaos body.
  - Mass, centre of mass and inertia are recalculated as propellant drains.
  - Forces are applied per part; gravity and frame forces act at the centre of mass.
- **Joint stress:** each joint's load = sum over the child subtree of (mᵢ·aᵢ − Fextᵢ). It breaks above its strength. Impacts and overheating destroy parts. Any change in structure splits the vessel into new `AVessel`s.
- **Fuel flow:** stack crossfeed, decouplers block (toggleable), fuel lines, outermost stages drain first.

## Aero and thermal
- **Atmosphere:** US76 for Earth; Mars now; Venus, Titan and gas giants in Phase 5.
- **Drag:** baked 6-direction drag cubes, stack shielding, Cd vs Mach. Wings use lift and drag vs angle-of-attack curves.
- **Heating:** q = k·√(ρ/rₙ)·v³ (Sutton–Graves), scaled by exposure. Radiative cooling εσT⁴, conduction, ablation. Parts are destroyed at max temperature.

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
- **AstroCore standalone:** `Tools/AstroTests/build_tests.ps1` builds and runs the tests with MSVC only.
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
