# PlanetSim — Game Design Document

## Pitch
A sandbox spaceflight game. Build rockets from parts in a hangar, then launch them from real launch sites on a 1:1 Earth and fly them through the real Solar System. The game models orbital mechanics, aerodynamics, reentry heating and structural failure, with planet graphics built on techniques from Sebastian Lague's open-source projects.

## Locked decisions
| | |
|---|---|
| Engine | Unreal Engine 5.8: C++ core, Blueprint/UMG for UI and content |
| World | Real Solar System at 1:1 (Sun, 8 planets, major moons) |
| Vessel physics | One rigid body per vessel (welded part colliders), plus calculated joint-stress breakage and destruction from impacts and overheating. Decoupling or a break splits the vessel into new vessels |
| Modes | Sandbox only: every part unlocked, no science, career, crew or EVA |
| Target hardware | GTX 1060 6GB at 1080p/60 on Medium |

## Original-content rule
KSP-genre mechanics are fine. We don't copy KSP names, characters, planets, part art or mod assets. Parts get original generic names and models; their stats are based on real hardware (for example a "KL-900 kerolox booster engine", not a branded engine).

## Core loop
1. **Hangar:** pick parts, attach them, set up staging, check delta-v and TWR, save the craft.
2. **Launch:** the vessel spawns on a pad at a real launch site, held by launch clamps.
3. **Fly:** ascent and gravity turn, staging, circularisation, then plan transfers with maneuver nodes in the map view.
4. **Arrive:** capture, land on airless bodies, aerobrake, or reenter and splash down.
5. Repeat with bigger ambitions: the Moon, Mars, the outer planets.

## Features

### Hangar (vehicle editor)
- VAB-style camera: orbit around the vertical axis, scroll for height and zoom.
- Parts palette with categories, search and stat tooltips.
- Node-to-node snapping and surface attach. 1–8× radial symmetry, mirror symmetry, angle snap, offset and rotate gizmos.
- Change the root part, pick up whole subassemblies, delete, undo/redo.
- Procedural size-adjustable tanks, fairings and adapters (essential at 1:1 scale).
- Staging editor with automatic staging and drag-and-drop.
- Per-stage delta-v, TWR and burn time, at sea level and in vacuum, for any body. Centre of mass, thrust and lift markers.
- Warnings: no control part, no fuel, TWR below 1, aerodynamically unstable.
- Save/load crafts with thumbnails. Launch from a choice of real launch sites.

### Parts (sandbox catalog)
| Category | Examples |
|---|---|
| Command | Capsules (crewless control), probe cores |
| Propulsion | Liquid engines (kerolox, hydrolox, methalox, hypergolic), solid motors, RCS thrusters |
| Fuel | Procedural tanks for RP-1, LOX, LH2, LCH4, NTO, UDMH, hydrazine |
| Structure | Decouplers, radial decouplers, adapters, fairings, launch clamps |
| Aero | Nose cones, fins, wings, control surfaces |
| Recovery | Heat shields (ablator), parachutes, landing legs |
| Utility | Reaction wheels, batteries, solar panels, docking ports, lights |

### Flight
- **Controls:** WASD/QE attitude, Shift/Ctrl throttle, Z/X full/cut, Space stages, T SAS, R RCS, IJKL/HN translate, G gear, 1–0 action groups.
- **SAS modes:** hold, pro/retrograde, normal/anti-normal, radial in/out, target, maneuver.
- **Time warp:** 1–4× physics warp, then 5× up to 10,000,000× on rails.
- **HUD:**
  - Navball; speed mode (surface/orbit/target) and altitude.
  - Apoapsis and periapsis with time to each; Mach, dynamic pressure, heating, g-force.
  - Staging stack with fuel and temperature bars, resources, throttle, SAS/RCS, warp and UT/date.
- **Map view:**
  - Patched-conic orbits; markers for apoapsis, periapsis, ascending/descending nodes and SOI changes.
  - Maneuver nodes with drag handles; encounters and closest approach; target selection.
  - Log zoom from LEO out to the whole system.
- **Tracking station** to list and switch vessels; quicksave/quickload.

### Physics feel
- Real orbital mechanics with patched conics (one body's gravity at a time).
- Aero drag that depends on shape, Mach and stack shielding. Lift from wings and fins. Parachutes.
- Reentry heating that destroys unprotected parts. Heat shields ablate.
- Joints break under overload; parts break on hard impacts. Rockets stay rigid, with no wobble.

### Visuals and audio
- **Planets:**
  - Real elevation data plus procedural detail.
  - Physically based atmospheres on every atmospheric body.
  - Volumetric clouds on Earth, a planet-scale ocean, a real star field.
- **Reentry:**
  - Plasma sheath stretched along the airflow, shifting orange → pink/violet with speed.
  - Parts glow by temperature; sparks and ablation flakes, wake trail, heat haze, camera shake.
- **Engines:** plumes that widen as air pressure drops, with shock diamonds at sea level; pad steam and smoke; landing dust.
- **Other effects:** transonic vapor cone, explosions sized by remaining fuel, staging puffs.
- **Audio:** engines muffled in vacuum, wind tied to dynamic pressure, reentry roar.

## Roadmap
| Phase | What gets built | Done when |
|---|---|---|
| 0 Setup | UE 5.8 C++ project, git + LFS, modules, licence folder, quality defaults, docs | Project builds; AstroTests passes |
| 1 Orbital core & universe | AstroCore + tests; planet positions; UT and warp; floating origin and frames; textured Earth/Moon with SkyAtmosphere; test capsule; debug orbit lines | Capsule reaches LEO; 30 days at 100,000× warp moves periapsis by less than 1 m; Moon SOI transition works |
| 2 Parts & vessels | Part assets and modules, craft JSON, `AVessel`, fuel flow, staging, splitting, rails switching, debug HUD, basic SAS | A JSON-defined 2-stage rocket reaches orbit (no atmosphere yet) |
| 3 Hangar | Full vehicle editor | Build that rocket in the editor, save, load, launch |
| 4 Flight UI & map view | Navball/HUD, map view, maneuver nodes, encounters, SAS modes, tracking station, saves | Fly LEO → lunar orbit using maneuver nodes |
| 5 Atmosphere, aero, thermal | Atmosphere models, drag cubes, lift, parachutes, heating, ablators, splashdown, legs | Realistic max-Q; capsule survives 7.8 and 11 km/s reentry with a shield and burns up without one |
| 6 VFX & audio | Reentry, plumes, pad smoke, explosions, vapor cone, audio | Reentry looks and sounds right; plumes widen with altitude |
| 7 Planet rendering | Quadtree terrain, elevation data, ported SebLague noise/shading/atmosphere/ocean/clouds/stars, scaled space | Land on real Moon terrain; Earth looks right from orbit |
| 8 Solar System & polish | All bodies, gas giants and rings, docking, rovers, Space Center hub, menus, performance | Earth → Mars landing playable at 60 fps on Medium |

## Data sources
Public domain unless noted; check each license when downloading.
- Orbits and physical data: JPL SSD elements and physical data; IAU rotation models.
- Earth: NOAA ETOPO 2022 elevation; NASA Blue Marble NG, clouds and Black Marble.
- Moon: LRO LOLA elevation and LROC WAC imagery.
- Mars: MGS MOLA elevation and Viking mosaics.
- Other planets: MESSENGER, Magellan, Cassini and Voyager maps.
- Sky and atmosphere: Yale Bright Star Catalog; US Standard Atmosphere 1976.
- No KSP or RSS mod assets.
