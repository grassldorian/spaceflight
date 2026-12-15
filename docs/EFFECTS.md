# Better reentry, exhaust and smoke

**Status: approved as suggested on 2026-12-14. The ground build and step 1 (reentry) are in the game. Next is step 2, the smoke prototype.**

## The goal
Reentry that looks like real footage from every side, for any craft. Flames that come alive at ignition, in the climb and in space. Smoke with real volume: it billows over the pad, hangs behind the rocket as one trail, casts shadows and catches the light.

## What was wrong on 2026-12-14
Checked on 2026-12-14 in fresh pictures and in the code. Pictures: [`docs/pictures/effects_today.jpg`](pictures/effects_today.jpg).

### Reentry
| Problem | Why |
|---|---|
| The glow looks like a clean glass bubble with a tube behind it | It is drawn round a plain cylinder, whatever the craft looks like |
| It can sit in the wrong place | It is centred on the centre of mass. On an empty upper stage that is 1.9 m off, so the hot end can stick out |
| Side boosters stick out of it | Only the widest single part counts, not where the parts are |
| The wake starts with a hard edge | Two separate pieces meet there without blending |
| The wake is one smooth beam and fades against the bright planet | Few, slow swirls, and it only adds light |
| Hot engines turn lemon yellow, the heat shield flat white | The colour has no blue at all below 1,900 K and is then made 40 times brighter |
| The tank beside a glowing engine stays spotless | Only whole parts glow, with no heat or soot on their neighbours |
| A return from the Moon is hardly stronger than one from low orbit | The glow stops growing at 650 kW/m². By my estimate low orbit peaks near 1,500 and the Moon near 3,400, so at their hottest only the colour tells them apart |

### Exhaust and smoke
| Problem | Why |
|---|---|
| Behind a climbing rocket there is a row of separate dots | About 16 puffs a second, however fast it flies |
| The pad cloud is a flat pale blob | Round flat pictures turned to the camera, with no shadow in or under them |
| It is expensive | At the test stand flames and smoke take 4.6 ms, and the frame takes 20.8 ms (the limit is 16.6) |
| Puffs in space are swept away at once (from the code) | They are slowed by air even where there is none |
| Dust on the Moon would rise like warm smoke (from the code) | Same rules as on Earth |
| In space the flame is a plain orange cone | One soft shape, the same from start to cut-off |

## The steps
Each step ends with pictures and something you can try. Nothing is committed until you say so.

### 1. Reentry (done 2026-12-14)
- **The glow follows the craft's real shape,** boosters included, and however it tumbles.
- **A thin, fierce layer on the side that meets the air** instead of a bubble. Flames lick off the edges and close up behind the craft into a ragged, flickering wake.
- **Colour and strength follow the speed:** a faint pink at first, then orange, then white-hot. A return from the Moon looks clearly more violent.
- **Hot metal in its real colours:** dark red, orange, yellow-white, hottest at the edges, fading into the next part. Soot stays on afterwards.
- **Sparks as streaks,** not dots.

*Done when:* the capsule, an empty stage and a tumbling rocket with boosters look right from every side, by day and by night.

### 2. A smoke prototype outside the game
- Built in our own test program, as with the new clouds. The game isn't touched.
- Three scenes: the pad cloud, the trail of a climbing rocket, the test stand.

*Done when:* it costs no more on your GTX 1060 than today's puffs in the same views, and you like the pictures. If it fails, the game has lost nothing and we improve the flat puffs instead.

### 3. Volumetric smoke in the game
- **The pad:** steam and smoke pour out of both ends of the trench, roll over the ground and rise.
- **The trail:** one unbroken column that widens, bends in the wind and slowly thins out. In cold, damp air higher up it turns into a white condensation trail.
- **Solid motors:** thick white smoke that lasts.
- **Light:** sunlight on the bright side, shade on the other, orange from the flames below. It casts shadows on the ground and on the rocket.
- **Landings:** red dust on Mars. On the Moon, flat fast sheets of dust that fall straight back, because there is no air.
- **The test stand, explosions and stage separation** use the same smoke.

### 4. Flames
- **Ignition and cut-off:** the flame builds up, steadies, and dies away.
- **At the ground:** a brighter core, sharper shock diamonds, burning edges that break up.
- **Several engines:** their flames join into one.
- **In space:** a wide, thin, almost clear fan instead of an orange cone. At dawn and dusk the Sun lights it from below.

### 5. Reentry with smoke
- A glowing trail stays in the sky behind the craft for a while, then a thin smoke trail lower down.
- Parts that burn up break away with trails of their own.

### 6. Checks
All tests, new ones for each fix, frame times at 1080p on Medium, then you play it.

## Frame time
- **Medium on the GTX 1060:** a launch takes 16.0 to 16.1 ms today, so there is no room for extras. The new smoke has to take the place of the old one.
- **High and Epic:** finer smoke and longer trails, meant for the RTX 5070. They can't be judged properly before that card is in.

## Choices for you
My suggestion comes first; "fine as suggested" is enough.
1. **How real should it look?** Like real footage, a little brighter. The other way is more dramatic than real.
2. **How much smoke behind a rocket?** Real kerosene rockets leave only a thin trail in clear air. I suggest a bit more than that, so there is always something to see, and a lot for solid motors. The other way is strictly real.
3. **If smoke is too slow for Medium?** Medium gets better flat puffs, and High and Epic get the volume. The other way is a lower resolution for everyone.

## Not in this plan
Smoke you can push around by flying through it, sound, and new engine or part models.

## When
One step after the other, in the order above. The HUD build needs the same PC, so they take turns. No downloads are needed.

---

## Technical notes (for whoever builds it)

**Reentry:** built; how it works is in `docs/ARCHITECTURE.md` (*Reentry fire*, *Hot metal and soot*).

**Particles** (`FxManager`): `Drag` and `Rise` need the air's density. Emission goes by distance flown, not by time.

**Volumetric smoke**
- The same way as the clouds (`Source/PlanetSimShaders`, `docs/CLOUDS.md`): boxes of cells round the camera, one inside the other (first guess: three of 128 x 128 x 128, 1, 4 and 16 m a cell), so near smoke is fine and the trail reaches about 1 km each way. Further off, a ribbon facing the camera.
- The game keeps puffs and trail points as now (position, radius, density, heat, age) and moves them with wind, buoyancy and air density. The graphics card writes them into the boxes, adds the billows from a baked noise, and works out sunlight and flame light in a coarser grid. One ray for every two to four pixels reads it.
- It has to be sorted with the clouds: a rocket climbs through them. Best in the same place in the frame, with depth from both.
- Ground shadow: into the Sun's light function next to the clouds' (`CloudShade.ush`).
- Lessons from the clouds: no random shift per frame, spread the filling over frames, measure with `ProfileGPU`.

**Looked at and not chosen**
- *Niagara Fluids* (in the engine, marked beta): simulates the gas itself in a fixed box. Too heavy for a GTX 1060 by my estimate, not measured, and a trail many kilometres long doesn't fit a box.
- *Smoke simulated in Blender and played back* (Unreal's Heterogeneous Volumes): good for one fixed scene, but it can't react to wind, thrust or the craft.

**Measured today** (GTX 1060, 1080p, Medium; translucency holds both flames and smoke)

| View | Frame | Flames and smoke |
|---|---|---|
| Liftoff, flame in front, few puffs | 16.1 ms | 1.1 ms |
| Test stand, big cloud | 20.8 ms | 4.6 ms |
| Return from the Moon, close up | 17.9 ms | not split out |

**Shared files:** the clouds' pass belongs to the clouds session; start step 3 when the old clouds are out. `make_assets.py` gets small, careful edits.
