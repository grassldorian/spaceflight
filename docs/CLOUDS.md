# New clouds from scratch: research and proposal

**Status: researched and prototyped offline on 2026-12-13, then approved ("Implement now"). They are in the game since 2026-12-14, from the ground to orbit ("In the game" below); `ps.NewClouds 0` brings the old ones back until they are proven.**

## In short
- Flight Simulator keeps its clouds in a 3D grid that the weather fills, and traces rays through that grid. Our clouds are worked out from formulas at every sample of every ray.
- The grid is the part worth copying. It makes each sample cheap.
- The grid alone doesn't cure flicker: Flight Simulator players report grain and banding too. The best cure I found is in Guerrilla's slides for Horizon Forbidden West.
- Rust wouldn't fix the flicker. Clouds are drawn on the graphics card, and Unreal's programs for it are written in HLSL.

## How Flight Simulator does it
Asobo has published no technical description that I could find. This is pieced together from reports.

| What | How sure |
|---|---|
| A 3D grid with 64 vertical layers holds cloud density and characteristics. Cloud types from cumulus to cirrus come from density and height. | Article reporting the developers' Q&A, September 2024 [1] |
| Live weather arrives as about 60 layers. Clouds come from a separate source "more like a voxel". | Sebastian Wloch (Asobo), in a forum transcript [2] |
| A cloud layer in a weather preset has four settings: bottom, top, density, scattering. | Official SDK [3] |
| Light is dimmed by the air it crosses before it reaches a cloud, worked out by tracing rays. | Same article as [1]; it doesn't say who said so |
| The lowest cloud layer doubles as ground fog, and thick cloud gives more turbulence. | Same article [1] |
| A standard cloud pattern is shaped by scatter, coverage and density. | A meteorologist's tests on the forum [4], not Asobo |
| Clouds are smoothed over several frames, so a higher frame rate looks cleaner. | Players' explanation, not Asobo |

**Its weak spots:** players report grainy clouds and banding at thin edges, and the team logged the banding as a bug [5]. In November 2026 the developers also acknowledged weak thunderstorms and missing cloud types [6].

## What others add
- **Guerrilla, Horizon Forbidden West: Burning Shores** [7]. The best-documented grid clouds:
  - a coarse grid of 8 m cells, with fine detail added while drawing;
  - a distance field: rays take long steps through clear air and short ones at the cloud;
  - **the random shift of the samples changes every frame close by, but stands still far away, so distant clouds don't shimmer**;
  - sunlight stored in its own pass, refreshed over 8 frames;
  - the ray pass costs 2.2 to 4 ms on their hardware.
- **A hobby sky renderer** [8] tried a baked grid round the viewer. On an RTX 3090 a 512 x 512 x 64 grid took 2.5 to 4.4 ms to fill and cut the frame from about 22 to 17 ms. At 125 m a cell, clouds lost detail and looked like smooth blobs.
- **Toft, Bowles and Zimmermann** [9] went from 128 to 8 samples a ray with random shifts plus smoothing over frames. That is close to what Unreal does, and it is where our grain comes from.

## Why ours flicker
| | Today (Medium) | With a grid |
|---|---|---|
| One sample | Weather maps and many noise look-ups | One or two look-ups |
| Sunlight | Traced again from the samples | Read from a stored grid |
| Steps | 0.1 to 0.5 km apart, wherever the cloud is | Long in clear air, short at the cloud's edge |
| Shift per frame | Every pixel, at every distance | Only close by |

The storm view costs 7.9 ms for only 360 x 203 rays, so there is no room for more samples. Unreal sets the shift inside its own cloud code, so that can't be changed from a material.

## Proposal (as written before the prototype)
1. **Weather:** keep our own model. It already gives the same weather for the same date, with no live data.
2. **Cloud grid round the camera:** three nested boxes of 256 x 256 x 64 cells, 125, 250 and 500 m a cell, reaching 64 km each way. About 25 MB. The graphics card fills them a slice at a time as the craft moves. Fine detail is added while drawing.
3. **Sunlight grid:** coarser, refreshed over several frames. It also gives the shadows on the ground.
4. **Our own cloud pass** instead of Unreal's: steps led by the distance field, the shift frozen far away. Unreal offers a hook between the solid scene and the engine flames. Our pass must add its own haze, because Unreal's is already drawn by then.
5. **From orbit:** a flat layer filled from the same weather, as now. Whether the present one stays is decided on pictures.

The cell sizes are a starting point. The hobby project shows 125 m needs good added detail, and the GTX 1060 is several times slower than an RTX 3090.

## Rust
- **Graphics card:** Rust GPU outputs Vulkan and WebGPU code; Direct3D and HLSL aren't among its targets [10]. This game runs on Direct3D 12.
- **Processor:** Rust could work out the weather or fill the grid, linked in as a library. Rust is installed on this PC. But the graphics card is better suited to filling the grid, and the weather already exists in tested C++.
- **Rust bindings for Unreal** [11] cover gameplay, not rendering, and call themselves early-stage.

**Recommendation:** HLSL for the clouds, a thin C++ layer to connect them, no Rust.

## The prototype (2026-12-13)
`Tools/CloudLab/grid`: `gridlab.py` draws pictures, `measure.py` measures, `film.py` makes a video, `noise.py` bakes the bump noise (`Intermediate/CloudLab/billows.raw`). The right-hand side of every comparison is the game's present cloud code in the same program.

**What it does:** four nested boxes of 256 x 256 x 96 cells, from 100 m to 1.6 km a cell, reaching 200 km each way. They hold the depth inside a cloud; smaller grids hold the distance to the nearest cloud and the light from Sun and sky. Rays use no random shift at all, near or far. High thin clouds are one flat sheet.

**Measured** on the GTX 1060, single raw frames without smoothing over time. Jumps are in steps of 255, at 480 x 270; ray times at 960 x 540, median of 15.

| View | Still: today | Still: new | Moving: today | Moving: new | Rays: today | Rays: new |
|---|---|---|---|---|---|---|
| Storm | 5.39 | 0 | 6.96 | 0.13 | 18.4 ms | 8.8 ms |
| Cumulus | 11.02 | 0 | 15.10 | 0.34 | 18.8 ms | 7.5 ms |
| Horizon | 9.73 | 0 | 13.18 | 0.36 | 15.3 ms | 9.2 ms |
| Overcast | 7.39 | 0 | 10.32 | 0.13 | 16.7 ms | 7.2 ms |
| Above, 6 km | 6.22 | 0 | 8.70 | 0.43 | 29.8 ms | 6.1 ms |
| Climb, 20 km | 1.87 | 0 | 2.58 | 0.38 | 74.5 ms | 2.7 ms |
| Storm towers, 1.5 km | 13.36 | 0 | 12.83 | 0.20 | 7.4 ms | 12.4 ms |

Step 1 passes on grain and on ray cost in its two views, storm and cumulus. The ray cost leaves out the grids (next list).

**Still open**
- **Filling the grids:** 108 to 174 ms for all four boxes (6 ms under a plain overcast), plus about 5 ms for the distances and 12 to 18 ms for the light. The game has to spread this over many frames. Not tried.
- **Memory:** about 125 MB as it stands (worked out from the sizes, not measured), against the 25 MB proposed above. Smaller number formats or fewer cells would cut it.
- **Storm towers** cost more than today.
- **Cover** follows today's within about 10 points up to 80 % low cloud at depth 0.3; above that the new sky is fuller (98 % against 81 % at 95 %). Deeper clouds were checked only up to 45 %.
- A few speckled spots where rays miss thin cloud.
- The pattern lies on a flat plane round the start; for the whole planet it needs its own layout.
- Not looked at: sunset, night, rain, land below, orbit.

## In the game
Our own pass (`Source/PlanetSimShaders/Private/CloudPass.cpp`, `Shaders/Private/CloudGrid.usf`), drawn after the sky and before anything see-through. `UPlanetClouds` tells it every frame where the planet, the camera, the Sun and the Moon are. Nothing in it is random, so a still view stands still.

| Height of the camera | What is drawn |
|---|---|
| 0 to 10 km | Boxes of cells round the camera (`CloudGrid.ush`) |
| 10 to 34 km | Those close by; far away, maps of the same clouds seen from above (`CloudMaps.ush`) |
| 34 to 1500 km | Only those maps |
| 1500 to 3000 km | Those fade into the far layer (`M_CloudLayer`, `ps.CloudShellKm`) |

**From boxes to maps:** the maps come in from the horizon as the camera climbs: from 320 km away at 10 km up to 32 km away at 18 km, then all the way in between 26 and 34 km. Far from the camera the boxes' cells are too wide for small clouds, so with one fade for the whole picture those popped up in mid-climb. `ps.CloudMapsBeyond` sets the distance by hand (0: only maps; a large number: only boxes), to compare the two. They should agree in cover, light and colour.

**The boxes:** five, one inside the other, of 256 x 256 x 96 cells, from 0.1 km a cell, each 2.5 times as wide as the last. One more is spare: the next one is made there while the old one is still shown. A few pieces are made each frame (`Work`: 3, 4, 8 or 12 by preset).

**Heights and shapes** (2026-12-14): clouds as tall as real ones looked like pillars on a planet a fifth as wide.
- Heaps are 0.34 to 0.68 times as tall as wide (`PcTallOf`), storms end at 0.62 times their old height (`PcCeilingAt`), and the boxes at 8 km.
- A heap's surface is round heads on round heads with sharp creases between them (`PcPuffs`), flattened a little.

**A ray through the boxes** takes its long strides from the map of empty space (`PcClear`), and next to a cloud no step longer than about a cell. The fields are not distances: they can rise from "far" to a cloud's inside within one cell. Rays that trusted them landed up to 0.6 km inside, which showed as dark patches with straight edges and as torn shapes. The limit costs about a tenth of the ray time.

**Where a cloud touches the ground** the last step of a ray ends right at the ground (`PcUpTo`). Before, what lay between the last look and the mountain was left out, now more of it and now less. The compositing then fades the cloud over the stretch in which the ray gathered it, instead of over a fixed one, so the line between the two is soft.

**The maps:**
- They keep each cloud's top, bottom, how deep inside it a place is, and how wispy it is. A ray is traced against that relief.
- One map follows the camera (0.2 km a cell, 150 km each way), one holds the whole planet (a cube of 2048 x 2048 a face, 0.42 to 1.25 km a cell). When the weather changes, they are made anew a tile at a time.
- Each is two maps: the lower clouds, and the anvils above them. With one map for both, the towers under an anvil came out as ribbed pillars. The sheets of the middle layer lie on the second one, too; on the first they dripped down at their edges like a comb. (The map of the whole planet is too coarse for that to show and keeps them on the first.)
- Where one cell has an anvil and the next a sheet 3 km under it, the map reads as a curtain from one to the other, as thin as a few metres. Rays met it only here and there: rows of dots and contour lines in storms seen from 25 to 40 km. So `PcHighColumn` looks at the cells around when the map is made, and both end there. That costs the rays nothing; telling the two apart on every step took a quarter longer.
- A column's sides would go straight down from its top, like dripping wax. So a place is read up to 0.2 km to the side, differently at every height (`PcSwayed`), and the sides billow. It costs 0.6 to 0.9 ms on Medium and is off where a pixel is too wide to show it.
- Coarse maps of the highest cloud in every 4, 8 and 16 cells let rays pass through clear air in long steps. A ray always takes a last look just above the ground: without it, it stepped over low, thin decks, and what was left of them were squares the size of those blocks.
- For pixels wider than a cell there are smaller mips that hold the share of a cell that is covered (`MapMipsCS`). It follows from how fast the depth inside a cloud changes from cell to cell. Taking that depth for the way to the cloud's edge made one even veil of a broken deck.
- Two passes: the first finds where a ray meets the clouds, the second lights them there. One pass for both took twice as long (7 to 10 ms instead of 3 to 5).

**The cover** (2026-12-14) imitates satellite pictures. The weather maps have 8 km to a texel and say how much of each kind of cloud there is; `PcFieldsAt` (`CloudGrid.ush`) says how it is spread. The boxes and the maps from above both read it, so they agree.

| Kind | Pattern |
|---|---|
| Small heaps | Gathered into groups and streets along the wind, with clear air between them |
| Decks | Closed cells with darker seams; where they break up, the wind frays the edge |
| Cold air over a warmer sea | Open cells: rings of cloud round clear middles |
| Middle clouds | Streaks and flakes |
| Fronts, storm tops | A silky, streaked high sheet |

- `Tools/CloudLab/grid/satellite.py` draws any place from above and measures the cover (`--cover`) the way a satellite would, without the game.
- The same measure on NASA's picture of a day gives 0.68 with thin cloud and 0.57 without; the game's weather gives 0.70 and 0.60 (three different days; evening of 2026-12-14, with the flatter heaps and the feathers).
- From 1000 km the game hides 0.53 and 0.39 of the view at two places, where the fields themselves say 0.51 and 0.37. (With one even veil, the last point under "The maps", it was 0.54 and 0.44, and too much of that half covered.)
- `WeatherSettings::seed` is picked for a fair sky over the pad when a game starts. The lab has to ask for the weather at `astro::ClockSeconds(time)`, as the game does, or it shows another day.
- Hurricanes are out for now (`PC_HURRICANE` in `CloudGrid.ush`, `WeatherSettings::tropicalCyclones`).

**High clouds** (cirrus, 2026-12-14) are one sheet 6.2 km up, looked up once per ray (`PcHighClouds`).
- They are feathers: hooked heads with threads trailing off, drawn thread by thread into one picture (`Tools/Content/make_cloud_feathers.py`, `T_CloudFeathers`, 2048 x 2048 for 40 km). Red: long mares' tails, green: smaller, curled ones, blue: loose long threads. Noise drawn out along the wind, as before, was blotches.
- The picture lies there in patches some 50 km wide, each shifted at random and turned into its own wind, so nothing repeats (`PcFeathersAt`). One direction for a whole patch: the wind map has 8 bits, and its steps bend the threads when it is read for every pixel.
- They never close up: something always shines through.
- They are drawn where a ray goes up through the sheet and where it comes down again. With one crossing the whole far band at the horizon went out in the frame in which the camera passed 6.2 km. Within 1.5 km of the camera the sheet fades out.
- It costs less than the noise did: 0.3 to 0.4 ms less in the lab.

**Light:** sunlight through our own air, red at sunset; blue light from the sky; moonlight; lightning at night. The air in front of the clouds is the engine's, so they fade into the same haze as the ground.

**Shadows:** a map of four levels round the camera (`CloudShade.ush`), read by the Sun's light function.
- One level is redrawn a frame, after each box that is made anew. The old picture stays in use until then (`AreShadowsDrawn`). It must not hang on `IsReady`: that is false for three frames after every box, so the shadows went out for three frames, four times in five seconds at 600 m/s (until 2026-12-14).
- A level fades in or out within 0.4 s (`FShadowFade`) only where its box has gone to another place, or where nobody redraws it any more and the Sun has moved 2 degrees.
- The part of a level that is shown glides along with the camera. Its edge used to jump with the box.

**What stands behind the clouds** (stars, Milky Way, the Sun's glare, aurora) reads how much of the screen they cover from `RT_CloudCover`.

**Measured** (2026-12-14, GTX 1060, 1920 x 1080, `ProfileGPU`; ms for the clouds alone, the whole frame in brackets):

| View | Low | Medium | High |
|---|---|---|---|
| Launch pad, hardly a cloud | 0.2 (9.4) | 0.5 (12.3) | 1.5 (30) |
| Low over the sea, towering heaps | | 5.4 (15.6) | |
| Over a deck | | 4.6 (15.7) | |
| Beside a storm | 2.1 (12.2) | 5.7 (15.5) | 17 (44) |
| Broken clouds from 20 km | 2.4 (16.2) | 4.2 (16.9) | 21 (55) |
| Orbit, 150 km | 1.9 (16.0) | 4.3 (16.9 to 19.3) | 20 (63) |
| Orbit, 400 and 1500 km | | 2.5, 2.1 (16.3, 15.6) | |
| Straight down from 300 and 1000 km | | 4.0, 2.7 (19.7, 17.7) | |

- Low traces half a ray per pixel across and down, Medium three quarters, High and Epic one. Between 32 and 45 km up, where the clouds cost most, it is 0.42, 0.6, 0.85 and 1; higher up that would blur the small ones. High and Epic are meant for the RTX 5070 and were not measured on one.
- Measured again on Medium after the flatter shapes, the feathers and the fewer rays (evening of 2026-12-14; the clouds' two passes over the maps, the whole frame in brackets): 35 km 3.7 (17.1; 5.6 and 19.8 before the fewer rays), over a storm from 30 km 3.8 (17.7; 5.4 and 19.8), a deck from 60 km 3.2 (17.2), 100 km 3.3 (15.5), 150 km 3.8 (18.5). The frame as a whole varies by some 2 ms from run to run, mostly in the ground.
- On Medium the views from high up are up to 3 ms over the 16.6 that 60 frames a second need. The ground alone takes 6 to 7 ms there (`M_Terrain`), more than the clouds. In orbit it is another 2 to 4 ms in the frames in which a box is made anew for the shadows.
- **Steadiness:** a still sky changes by 0.02 to 0.04 steps of 255 (mean over patches of 16 pixels), from the ground as from orbit. 30 frames each in heaps, over a deck, at 20 and at 150 km, still and turning, had no jumps, nor had a launch, but for the moment the rocket goes through the high clouds at 6 km and one place at about 11 km where a cloud shadow came in from one frame to the next.
- **Memory** (worked out from the sizes): about 180 MB for the boxes, 220 MB for the maps, which are there only above some 4 to 6 km.

**Open:** a storm's height and whether it is there follow from the weather at every place, not at its own (`PcTowers`). Where the weather changes across one, its trunk is cut off, and a stump hangs from the anvil.

**Looking at it:** `ps.NewClouds`, `ps.CloudRays` (rays per pixel) and `ps.CloudWork` override the preset; `ProfileGPU` lists the passes under "PlanetSim clouds".

## Order of work
| Step | Passes when |
|---|---|
| 1. Offline prototype (CloudLab), game untouched | Same storm and cumulus views as today: grain at most a quarter of today's, at no higher cost, and you like the pictures |
| 2. Own pass in the game, ground views | Consecutive frames steady, still and turning; Medium within 16.6 ms at 1080p |
| 3. Sunlight, shadows, storms without daytime lightning flashes | No pulses on the launch tower; no hard shadow edges on mountains |
| 4. Climb, orbit, presets; old clouds removed | Steady at 10 km, 35 km and in orbit; all tests pass |

If step 1 fails, we stop there and the game has lost nothing.

## Not checked
- The Flight Simulator forum didn't answer (it may need a VPN); AVSIM and GeekWire refused. [2], [4] and [5] are from search excerpts, and for [2] the excerpt didn't name its page, so that link is my best guess.
- Guerrilla's slides [7] were read as search excerpts, not in full: the file is too large for the web reader.
- See also "Still open" under "The prototype".

## Sources
1. https://msfsaddons.com/2024/09/25/msfs-team-answers-questions-about-msfs-2024-in-latest-developer-livestream/
2. https://forums.flightsimulator.com/t/5-years-in-and-pretty-much-zero-improvements-to-clouds/637016?page=9
3. https://docs.flightsimulator.com/html/Content_Configuration/Flights_And_Missions/Weather_Definitions.htm
4. https://forums.flightsimulator.com/t/investigating-how-msfs-draws-clouds-for-weather/482387
5. https://forums.flightsimulator.com/t/clouds-on-high-or-ultra-have-banding/529822
6. https://fselite.net/content/msfs-nov-2026-stream-new-planes-growing-pains/
7. https://d3d3g8mu99pzk9.cloudfront.net/AndrewSchneider/Nubis%20Cubed.pdf
8. https://github.com/sf624/sky/issues/76
9. https://arxiv.org/pdf/1609.05344
10. https://rust-gpu.github.io/rust-gpu/book/print.html
11. https://github.com/viniciusmorgado/rusteal
