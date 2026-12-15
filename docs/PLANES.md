# Planes, a plane hangar and a runway

**Where it stands (2026-12-14):** step 1 is built, and so is the plain part of step 4 (the strip, its markings and edge lights, starting on it). The test plane is the FC-1 itself. It flies by keys or with a flight stick; how it works is in `ARCHITECTURE.md`, "Planes". Still to come: plane parts to build with, the plane hangar, the runway's taxiway, buildings, approach lights and glide path lights.

**Status: approved as suggested on 2026-12-13, then moved to a later phase the same day. Reentry and exhaust effects come first. Nothing flies yet. Since 2026-12-14 there are models of a first set of plane parts and of a small fighter made from them, the FC-1 (see "The FC-1 prototype" below), with a cockpit to sit in (`docs/CABIN.md`).**

## The goal
Build a plane in its own hangar, roll onto a runway, take off, fly it by hand, and land it again. Later, fly a spaceplane from that runway to orbit and back. Wings and fins work on rockets too.

## What the game has today

| Already there | Missing |
|---|---|
| Air with the right density, pressure and speed of sound at every height | Lift: the air only pushes parts back |
| One solid body per craft, with the force on each part at its own place | Wings, tails and control surfaces |
| Pitch, yaw and roll keys, and an attitude hold (SAS) | Wheels, steering and brakes |
| Landing legs with springs | Jet engines: every engine carries its own oxygen |
| Parts whose size you set (tanks, adapters, noses) | Parts that aren't round: every shape is a turned profile |
| A hangar with copies round the axis | Left-right mirroring |
| Roads and buildings at the space center | A runway, and a way to start a flight anywhere but the pad |

## Where the runway goes
- **Place:** 4.6 km south of the launch pad's latitude and 2.6 km west of the pad, running east-west. The road that already leads south from the launch control center is extended to it.
- **Why there:** the land is dry, 1.5 m above the sea and already level to within 20 cm. Take-offs go east, the best direction for reaching orbit, well clear of the pad and over the sea from 4.4 km past the runway's end. Hills to the west stay below a normal landing approach.
- **Size:** 3,000 m long and 60 m wide. Rough sums, to be checked in flight:

| Plane | Stall speed | Take-off run | Landing run |
|---|---|---|---|
| Trainer, 6.5 t | 56 m/s | 650 m | 800 m |
| Light fighter, 12 t | 73 m/s | 650 m | 1,250 m |
| Spaceplane, 60 t full | 75 m/s | 600 m with strong engines | 1,300 m full, 500 m empty |

## The steps
Each step ends with something you can try and pictures. Nothing is committed until you say so.

### 1. Flying (first, because everything else depends on it)
- **Wings make lift.** Each wing is worked out in strips along its span, from its area, shape, sweep and angle to the air. It stalls when pulled too hard, loses lift and gains drag near the speed of sound, and floats a little close to the ground.
- **Planes settle by themselves.** The strips feel the craft's own turning, which is what damps a real plane.
- **Control surfaces:** ailerons, elevators, rudder, flaps and air brakes. SAS uses them too, more gently the faster you fly.
- **Wheels:** springs, rolling, sideways grip, steering and brakes. A parked plane stands still.
- **A plain test plane** made of simple shapes, started on flat ground.

*Done when:* the test plane takes off, climbs, turns, stalls, recovers and lands by hand, and rockets fly exactly as they did before.

**You fly it here, before anything else is built.** If it doesn't feel right, we tune it at this point.

### 2. Plane parts
- **Wings and tails you can resize:** root and tip width, span, sweep and thickness, with control surfaces as part of the wing and fuel inside it.
- **Bodies:** a cockpit, a nose, fuselage sections and a tail cone. First models of these, and of wings, tails, wheels and a jet, exist: see "The FC-1 prototype".
- **Landing gear:** nose wheel and main gear, folding away.
- **Jet engines:** an efficient one for slower planes and one with an afterburner for supersonic flight. They burn the kerosene the game already has, need an air intake, and fade out in thin air.
- **Wings break** when overloaded, with a warning first.

*Done when:* three planes built from these parts (trainer, fighter, cargo plane) fly and land.

### 3. The plane hangar
- A wide hall of its own by the runway, with doors open to the apron. You build the plane lying flat on its wheels.
- **Left-right mirroring:** place one wing and the other appears.
- **Markers** for the centre of mass, full and empty, and the centre of lift, with a plain answer: stable, twitchy or won't fly.
- **Figures:** stall speed, take-off run, top speed and range, next to the rocket figures.
- **Warnings** such as "no nose wheel", "the tail hits the ground on take-off" and "no air intake".

*Done when:* a plane can be built from nothing, saved, loaded and flown without leaving the game.

### 4. The runway
- The strip with markings, edge and approach lights, and the red and white lights that show whether you are too high or too low.
- A taxiway, an apron, the hangar building, a small control tower and a windsock.
- **Start a flight from the runway or the pad.** The game picks by the kind of craft, and you can change it.
- The runway is marked on the map, with its direction and distance in flight.

*Done when:* you can land at night by the lights alone, and the view stays within 16.6 ms a frame on Medium.

### 5. Flying comfort and the spaceplane
- A chase camera that follows the plane.
- Plane readings on the HUD, in the look the HUD session is designing now: airspeed, climb rate, angle to the air, gear, flaps and brakes.
- An optional autopilot that holds height and heading.
- **A combined engine** that breathes air up to about Mach 4 to 5, then switches to rocket mode. Starting the rocket part at 1,300 m/s cuts its propellant from about two thirds of the craft's mass to about half (rough sums, hydrogen and oxygen).
- Heat on wing edges, and heat tiles for wings.
- Two missions: a first flight, and runway to orbit and back.

*Done when:* the spaceplane takes off, reaches orbit, comes back and lands on the same runway.

## The FC-1 prototype
A small fighter for one pilot, our own design, made to try the parts out on. Its models come from `Tools/Blender/plane.py`; in the game it is one part (`Data/Parts/planes.json`) and a craft, `FC-1`.

Pictures: [`fighter_flight`](pictures/fighter_flight.png), [`fighter_back`](pictures/fighter_back.png), [`fighter_parked`](pictures/fighter_parked.png), [`plane_parts`](pictures/plane_parts.png); the panel's screens: [`planepanel`](pictures/planepanel.png).

**The parts**

| Part | What it is |
|---|---|
| FC-1 cockpit and nose | The cockpit with its inside, under one clear canopy |
| Middle body | Fuel inside, an air intake on either side, bays for the wheels |
| Tail body | Goes round the engine; two small keels and a landing hook |
| J-80 jet | Fan, core and afterburner, with petals that open and close |
| Wing | Flap, aileron and slats that move; its sizes are numbers, so other wings come from the same code |
| Tailplane | Turns as a whole |
| Fin | With a rudder; the FC-1 has two, leaning outwards |
| Nose wheel, main wheels | Legs, brakes, open doors and dark bays; the wheels stand on the ground. No folded version yet |
| Drop tank | 0.8 m³ (620 kg of fuel) under each wing, optional |

**Would it fly?** On paper, yes. Where the lift acts was worked out from the model's own wing and tail shapes (vortex lattice, low speed, body left out). The weights, the engine's thrust and the most lift the wing can give are assumptions for a plane of this size, to be checked by the flight model in step 1.

| Figure | Value |
|---|---|
| Length, span, height | 14.0 m, 9.3 m, 4.2 m |
| Wing area | 31 m² |
| Weight empty, with 3.2 t of fuel, with full drop tanks too | 7.0 t, 10.2 t, 11.6 t |
| Balance point ahead of the lift | 6 % of the mean chord, full or empty: stable, but lively |
| Stall speed at 10.2 t | 68 m/s clean, 58 m/s with flaps |
| Thrust to weight at 10.2 t | 0.80, or 1.25 with the afterburner (80 and 125 kN) |
| Nose wheel carries | 14 % of the weight |
| Nose can rise on take-off | 15° before the folded landing hook touches |

Not measured: whether 3.2 t of fuel really fits beside the air ducts. It hardly changes the balance, because the fuel sits at the balance point.

## Choices for you
My suggestion comes first; "fine as suggested" is enough.
1. **How real?** Real behaviour, with stability help switched on by default. The other way is an easier, more arcade feel.
2. **Keys for planes:** A/D roll and Q/E rudder, as most flight games do it. Rockets keep theirs, and every key can be changed.
3. **What do you fly with?** Keyboard only, or also a gamepad or joystick? If you have one, I'd add it in step 1, because it changes how the plane has to be tuned.
4. **Spaceplane now or later?** Now, as step 5. Leaving it out saves the combined engine and the wing heating.

## Not in this plan
Crosswind (the weather has wind, but it doesn't push on craft yet), aircraft carriers, seaplanes, propellers and helicopters.

## When
After the ground, cloud and HUD work, since all of it shares one PC and some of the same files. No downloads are needed: the models come from our own Blender pipeline, and the asphalt and concrete textures are already here.

---

## Technical notes (for whoever builds it)

**Flight model** (`VesselCore`, plain C++ with standalone tests)
- New `Wing.h`: a panel of 3 to 6 strips; lift slope from aspect ratio and sweep, stall, Mach effects, induced drag, ground effect, control deflection as a change of angle. `AeroEnvironment` gains the angular velocity. Only parts with a wing use it, so rockets don't change; a test compares their flights before and after.
- `UpdateAerothermal` and `UpdateSurfaceContact` run once a frame with the frame's own step, up to 0.1 s. That is fine at 60 fps, but a plane's pitch swing (4 to 7 rad/s) and stiff wheels get shaky near 10 fps or in physics warp. Work out air and wheel forces in steps of at most 1/120 s over a predicted motion, and hand Chaos the average.
- The same stepping flies whole planes in the standalone tests: trim, take-off run, stall and recovery, stability with the mass ahead of and behind the lift.

**Shapes that aren't round** (the widest change)
- `PartDefinition::profile` feeds mass and inertia, drag, heating, buoyancy, collision hulls, contact points, meshes, effects and picking in the hangar. Add a wing shape beside the profile, and give each of these a version for it. Do this before making any final part.
- `ProceduralKind` gains `Wing`. `CraftPart` gains its sizes and a `mirrored` flag, because a mirrored wing isn't a turned one.

**Wheels:** `LegModule` is the starting point; friction splits into rolling and sideways. A standing wheel needs a fixed anchor, or a parked plane creeps.

**Engines:** `EngineModule` has only rocket figures (Isp in vacuum and at sea level). Add a jet module: thrust and fuel use from Mach and air density, with intake area as the limit.

**Hangar:** `AttachSurface` has `symmetry` as copies round the axis; add a mirror across the plane between the belly (+X) and the nose (+Z). `AHangarDirector` stands the craft upright in the high bay: add a lying pose and a second bay. Save the kind of craft in its file.

**Site**
- Centre of the strip: 2,600 m west and 4,600 m south of the pad (`cape.json` axes: `[-2600, -4600]`).
- `terrain::FlatSite` is a disc: add a strip with ends and a width. `Forest.cpp` and the shore code loop over the same list.
- The planet curves 0.88 m over half the strip, so the runway is built in sections that follow it, at a constant height above the sea.
- The painted ground map (4,096 m round `[-1150, 450]`) doesn't reach this far: the runway gets its own.
- `SpawnVesselOnPad` is the only start: add one for the runway.

**Checks:** standalone and Unreal tests for each step, frame times at 1080p on Medium within one sitting, and all old tests.
