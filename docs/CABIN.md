# Inside the capsules and the fighter

**Status: started on 2026-12-14. All four capsules and the first fighter cockpit are designed as models (`Tools/Blender/cabin.py` and `cockpit.py`). The FC-1's cockpit is in the game (flying since 2026-12-14, working screens since 2026-12-15); the capsules' insides are not yet. Since 2026-12-15 they are imported as Unreal assets (`Content/PlanetSim/Parts/SM_pod_c1_cabin`, `SM_pod_c19_cabin`, `SM_pod_c50_cabin`, `SM_pod_lc2_cabin`), so they are kept in the repository, but nothing loads them.**

## The goal
Press C and you sit in the capsule: the planet turns in the window, the screens in front of you work, and everything shakes and glows when it should.

## The five interiors

| Craft | Crew | What makes it different | Pictures (`docs/pictures`) |
|---|---|---|---|
| C-1 | 3, lying side by side | Three screens, two windows ahead and two at the feet | [`cabin_seat`](pictures/cabin_seat.png), [`cabin_hatch`](pictures/cabin_hatch.png), [`cabin_cut`](pictures/cabin_cut.png) |
| C-19 | 1, lying | The wall is a hand's width from the helmet | [`cabin_c19`](pictures/cabin_c19.png) |
| C-50 | 6, in two rows | Galley, wash room, sleeping bags, a ladder to the docking hatch | [`cabin_c50`](pictures/cabin_c50.png) |
| LC-2 | 2, standing | Big windows lean in over the desk, so the ground stays in view all the way down | [`cabin_lc2`](pictures/cabin_lc2.png) |
| FC-1 fighter | 1, sitting | Glass all round, figures hanging in the view ahead | [`cockpit_fc1`](pictures/cockpit_fc1.png) |

## The cabin of the C-1
- **Three couches.** The crew lie on their backs and look at the nose, with their feet at the hatch.
- **Up and down fit the nav ball.** W tips the nose towards the feet. In a climb towards orbit the crew fly heads up.
- **Windows are real holes** in the same places as on the hull, so sunlight falls through them and moves across the cabin as the craft turns.
- **The hull changes a little:** the two windows ahead of the crew grow from 26 x 36 cm to 36 x 42 cm and sit 6 cm higher. Before, the view out was too small.
- **The panel** has three screens, switches, warning lamps, four round gauges and an abort handle.
- **Round it:** lockers, circuit breakers, air hoses, handrails, a fire extinguisher, the docking hatch overhead.

## The C-19: one seat
- The window is straight ahead of the eyes, with a round one beside each shoulder.
- One big screen for flying, a small one for the map, three round gauges.
- **A column of lamps tells the flight:** liftoff, stages, orbit, retro, shield, drogue, main. Each comes on when its moment has passed.
- Two switch boards within reach of the arms. Food and water lie beside the hips, the parachute's box sits overhead.

## The C-50: six seats
- **Two pilots' places** at the outer seats of the front row, under three windows and a wide panel with five screens.
- The passengers behind have two more windows and a small screen each, on an arm.
- A ladder stands between the rows and leads up to the docking hatch.
- On the left a galley with water, a food warmer and drawers. On the right a wash room behind a curtain.

## The LC-2: standing at the window
- The pilots stand, held by belts and foot loops. That brings their eyes close to the glass.
- They look along the craft's belly side, so W tips the craft the way they look and D turns it right.
- The way out is under the desk, between the two. The way back to the ship is overhead.
- Two packs for walks outside hang at the back, with helmets. The engine's cover doubles as a stool.
- **A hand controller for each hand of each pilot:** one moves the craft, one turns it.

## The FC-1: a fighter's cockpit
- **One seat under one piece of glass.** The sill is low, so you can look down over the side.
- **Figures in the glass ahead (HUD):** speed, height, heading, and a horizon that lies on the real one.
- Three screens, a keypad with the radio above it, gear lever and gear lamps, two gauges, a compass.
- Stick between the knees, two throttles at the left hand, pedals.
- **An ejection seat** that leans back 20 degrees, with the striped handle between the knees. Whether it works in the game is decided with the planes.
- It uses the same directions as the capsules: the plane's nose is the craft's nose, the belly is the hatch side. The nav ball and keys need nothing new.
- Round it there is a first nose and canopy, to judge the view. The plane itself comes with `docs/PLANES.md`.

## Steps
Each ends with pictures and something to try.

### 1. The view from the seat
- The model goes into the game, with its own materials and lamps.
- C goes in and out. The mouse looks round, the wheel zooms, and a second key changes seats.
- From inside, the hull makes way for the cabin. Flames, plasma, clouds and the planet show through the windows.

*Done when:* you can fly a launch and a reentry from the seat, and Medium stays within 16.6 ms.

### 2. The screens work
- The FC-1's work since 2026-12-15 (`UI/CockpitScreens`, see ARCHITECTURE.md): flight, map and systems screens and the radio strip. The capsules' screens follow the same way.
- Left: nav ball, speed, height, climb. Middle: orbit map. Right: fuel, engine, heat, stages.
- They are drawn by the code that draws today's flight display, so both always show the same.
- Warning lamps and gauges follow the craft: fuel low, too hot, parachute, legs.

### 3. It feels alive
- Your head is pushed back under thrust and shakes with the air. In orbit, loose things float.
- Plasma lights the cabin orange during reentry. At night only the screens and lamps glow.
- Engines, wind and stage separations sound muffled from inside.

### 4. Switches you can click
- Staging, SAS, legs, lamps and the screens' keys, with the mouse.

### 5. The other cabins
- C-19, C-50 and LC-2 go in together with their capsules from `docs/PARTS.md`. Their insides are designed, the outsides are not.
- The fighter's cockpit goes in with the plane parts (`docs/PLANES.md`, step 2).

## How it is built
- `cabin_kit.py` holds what they share: walls with real openings, windows, hatches, seats, panels, lockers. `cabin.py` has one function for each capsule, `cockpit.py` the fighter.
- **The openings are written down once for each craft** (`C1_WINDOWS`, `C50_HATCH` and so on). The hull and the cabin both read them.
- Each becomes a model of its own (`SM_pod_c1_cabin`, ...), loaded only when someone looks inside:

| Model | Triangles |
|---|---|
| C-1 | 145,000 |
| C-19 | 94,000 |
| C-50 | 257,000 |
| LC-2 | 99,000 |
| FC-1 cockpit / nose | 45,000 / 19,000 |

- The C-50 is heavy for the GTX 1060. It needs a lighter version for Medium.
- The screens are the texture slots `Screen0` to `Screen2`, and `ScreenHud` and `ScreenRadio` in the fighter. The nav ball and texts are drawn with `FHudPaint` into a texture, 15 to 30 times a second.
- `ScreenHud` only adds light. Since 2026-12-15 the FC-1's head-up display is not a texture on it: the flight HUD draws it on the screen from the eye, through the glass's four corners (`"hud"` in `planes.json`), cut at its rim (`UI/CockpitHud`). That keeps the lines sharp and lets the world-fixed ones (horizon, ladder, the way the plane goes, the runway) sit on the world at any head position.
- The lettering is one picture for each cabin (`PanelFace`, drawn by `panel_face.py`), made from the same list as the switches.
- `cabin.CABINS` lists for each capsule where the eyes are and which way they look: the seat camera needs that.
- New: a seat camera next to `UOrbitCameraComponent`, and a key in `KeyBindings`.

## Open question
Whether crew members sit in the other seats. The first version has empty seats.
