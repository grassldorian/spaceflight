# More parts

**Status: design from 2026-12-14, waiting for your choice. No new part is in the game yet.**

Design sheet, to scale: [`docs/pictures/parts_sheet.png`](pictures/parts_sheet.png).

## What the game has and lacks
The game has 22 parts: a capsule, a probe, six engines and boosters, five tanks, two each of decouplers, heat shields and parachutes, a leg, an adapter and a nose cone.

Gaps found on 2026-12-14:
- **Methane engines can't fly.** The Engine Lab can design them, but there is no methane tank.
- **Only one size of decoupler and two of heat shield.** Tanks take any diameter, so most rockets don't match.
- **One engine under one tank.** Nothing holds two or three side by side.
- **The C-1's steering jets are only for show.** Only reaction wheels and swinging engines turn a craft, and it can't move sideways.
- **Nothing needs or makes electricity,** and nothing can dock.

## Step 1: parts that work with today's rules
In this order. Each group ends with pictures and something to build.

| Group | Parts | What they are for |
|---|---|---|
| Any size | Methane tank, decoupler, heat shield, truss | Set the diameter and length, as with today's tanks |
| Engines | KL-1 kerosene, MX-2300 and MV-2500 methane, HS-2300 hydrogen, OE-30 orbital | Small rockets, methane rockets, big hydrogen stages, course changes in space |
| Engine plate | Holds 2 to 7 engines | Your own clusters |
| Boosters | S-37 heavy booster, S-03 pusher | Heavy lifting, and throwing spent boosters clear |
| Landing | D-6 drogue, R-18 side parachute, L-9 booster leg | Slowing down early, heavy capsules, landing a first stage |
| Crew | C-19 solo capsule, C-50 large capsule, LC-2 lander cabin | One, six and two seats. Their insides are designed, see `docs/CABIN.md` |

### Numbers
Based on real engines and capsules of the same class.

| Part | Thrust in space | Isp in space / at sea level | Dry mass | Size |
|---|---|---|---|---|
| KL-1 | 920 kN | 311 / 282 s | 480 kg | bell 0.89 m |
| MX-2300 | 2,450 kN | 350 / 327 s | 1,700 kg | bell 1.3 m |
| MV-2500 | 2,500 kN | 380 s / space only | 2,100 kg | bell 2.4 m |
| HS-2300 | 2,280 kN | 452 / 366 s | 3,200 kg | bell 2.3 m |
| OE-30 | 30 kN | 319 s / space only | 110 kg | bell 0.84 m |
| S-37 | 6,500 kN for 97 s | 268 / 242 s | 40 t + 240 t of fuel | 3.7 x 20.5 m |
| S-03 | 90 kN for 0.8 s | 250 s | 25 kg + 30 kg of fuel | 0.32 x 1.25 m |
| C-19 | | | 1.2 t | 1.9 m |
| C-50 | | | 8.5 t | 5 m |
| LC-2 | | | 1.9 t | 2.9 m, no heat shield |

- The methane tank holds 85 t at 3.7 x 10 m, mixed 3.6 parts oxygen to 1 part methane.
- Landing speeds: C-19 under one R-18, 11 m/s. C-50 under four P-35, 7 m/s.

## Step 2: parts that need a new rule
Each rule is a piece of work of its own, with its own tests.

| Rule | Parts | What changes |
|---|---|---|
| Steering jets | T-4 jets and their tank; the C-1's own jets start to work | Turning without wheels, and moving sideways, forwards and back |
| Fairings | Fairing in any size | The cargo is covered from wind and heat, then the halves fall away |
| Electricity | Battery, SP-9 solar wings | Capsules and probes use power, the Sun gives it back, the planet's shadow matters |
| Docking | DP-1 docking port | Two craft become one, and part again |

Dish, lamp and ladder come along as details: the lamp lights, the others are for the look.

## Not in here
Fins, wings and landing gear belong to the planes (`docs/PLANES.md`), because they need lift. First models of them exist there: the FC-1 prototype.

## How each part is made
- Numbers and shape in `Data/Parts/core_parts.json`, the model in `Tools/Blender/parts.py`, as for the parts of Phase 12.
- "Any size" for decoupler, shield and truss is new in `vessel::ProceduralKind`, the hangar's sliders and `PartMeshBuilder`.
- Tests: every part has a model within its shape, loads, flies in a test craft, and old crafts and saves stay as they are.
- Medium stays within 16.6 ms at 1080p on the GTX 1060.
