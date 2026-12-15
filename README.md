# PlanetSim

A sandbox rocket building and spaceflight game in Unreal Engine 5.8, set in a Solar System at 1/5 scale: the real Sun, planets and moons at a fifth of their size and distance, with the same gravity at their surfaces, round a home planet of the game's own.

- Design: [docs/GDD.md](docs/GDD.md)
- Architecture: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- For agents and new contributors: [docs/HANDOFF.md](docs/HANDOFF.md) (where things stand), [docs/WORKFLOW.md](docs/WORKFLOW.md) (how to work), [docs/LESSONS.md](docs/LESSONS.md) (pitfalls), [docs/NEW_PC.md](docs/NEW_PC.md) (moving to a new PC)
- Third-party code: [ThirdParty/SebLague/NOTICE.md](ThirdParty/SebLague/NOTICE.md)
- Imagery and data credits: [ThirdParty/DATA_CREDITS.md](ThirdParty/DATA_CREDITS.md)

## Status
Phases 0–15 are built (Phase 8 without docking and rovers): project setup, the orbital core and universe, part-built vessels, the hangar (vehicle editor), the flight UI with the map view and maneuver nodes, the atmosphere (drag, reentry heating, heat shields, parachutes, splashdown), effects and sound (engine plumes that widen with altitude, smoke, reentry plasma, explosions, the vapour cone, procedural audio), planets (quadtree terrain from real Earth and Moon height data, Blue Marble and LROC colours, oceans with sun glint, a cloud shell, the star catalogue and the planets in the sky, scaled space), and the Solar System (Mars with MOLA terrain, Viking colours and a dusty sky; every planet drawn, Saturn's rings; interplanetary transfers; a Mars lander; a main menu), and a visual quality pass (a cinematic camera with bloom, lens flares and local exposure; ray-marched engine plumes with shock diamonds and Mach disks from the real nozzle physics; ray-marched reentry fire; a condensation collar at Mach 1; lit, billowing smoke; textured spacecraft with panel seams that soot up and char; ground detail on every body; relief maps that show craters from orbit; waves and surf on Earth's seas; graphics presets), and weather (a global weather model driving volumetric clouds: cumulus fields, stratocumulus decks, cumulonimbus towers with anvils, altostratus and cirrus; cyclones with fronts and comma clouds, tropical cyclones in season, the rain belt following the seasons; clouds that drift, evolve and cast shadows).
- Phase 11 (space realism) is built: the Sun (a diffraction starburst that fades behind planets, the vessel, air and cloud; no stars in a daylight sky), the sea (wind waves whose glitter matches from a boat and from orbit), coastlines with beaches and breakers, a sharper Earth, city lights on the night side, and rebuilt clouds (separate, torn cumulus with billows that shade each other, cirrus at every latitude, much less grain, a pattern that doesn't repeat), the aurora borealis and australis with the airglow on the limb, and sunlight coloured at each place, so ships are white in orbit and the Earth has its real colours. To come: the Milky Way, Earthshine, eclipse shadows.
- Phase 12 (parts overhaul) is built: every fixed part is a detailed model made by Blender scripts, tanks carry flanges, stringers, a cable tunnel and a feed line, an interstage hides the upper engine until it separates, nozzles glow and swing with the gimbal, the nine flames of the KL-9 merge, landing legs slide out (G) and parachutes open into striped canopies.
- Phase 13 (launch complex) is built: a pad with a flame trench, a launch table with hold-down arms, a service tower that fits the rocket and swings its arms back at liftoff, deluge water and steam, venting tanks, lightning masts, tanks and roads; a space center with the assembly building (the hangar is its high bay), launch control, the Engine Lab and the engine test stand; palms, pines and scrub; floodlights and street lamps at night. The arms really hold the rocket: press Space with the throttle up and the engines take 2.6 s to build their thrust, then it is let go (a rocket too heavy for its engines stays held).
- Phase 14 (Engine Lab and test stand) is built: design rocket engines from real parameters (propellants, cycle, thrust, chamber pressure, mixture ratio, expansion ratio and more), see at once what comes of them, save them as parts for the hangar, and fire them on the stand: sea level or altitude cell, throttle, gimbal, live read-outs, and failures if the design is too bold. Open it with **Engine Lab** on the main menu or in the hangar. Eight engines to start from are under **Open ..**.
- Phase 15 (menu) is built: a main menu over a live scene with slow camera moves, pages to launch any craft at any time of day, start one of eight missions, go on with a saved flight, and change every setting; the same menu over a paused flight (Esc); loading screens that stay until ground and clouds are there; interface sounds; autosave with a picture when a flight is left. Everything works with the arrow keys, Enter and Esc too.
- Phase 16 (a universe at 1/5 and a home planet) is under way. Every length is a fifth (`astro::kUniverseScale`), gravity at the surfaces stays, so speeds and times are 0.447 of the real ones: the home planet has a radius of 1,274 km, low orbit at 110 km is 3.4 km/s, a day lasts 10 h 44 min, and the Moon is 77,000 km away; the dates, seasons and the sky are as before. The air is 0.65 as tall (it ends at 91 km), heating reads speed / 0.447, so a 3.4 km/s reentry glows like a 7.8 km/s one. The home planet replaces Earth's map: continents, seas, mountain ranges cut by rivers, lakes at their own levels (some below sea level), biomes from its own climate, hill country and mountains with gullies and sharp crests (the ground shader carries them on between the mesh's points from a few kilometres away: 6 octaves to 15 km on Medium, all to 40-80 km on High and Epic, none on Low; `ps.GullyOctaves <n>` overrides it, 0 for none), dune seas in the deserts, forests of eight kinds of tree (spruce, pine, oak, birch, rain forest trees, palms, acacias, bushes; two models of each) with ferns and young trees under them round the camera, towns at night; the launch site keeps its place and its east-facing coast. Parts stay real, so the crafts have far more delta-v than they need for now.
- Phase 17 (clouds from high up) is under way: from 20 km up the clouds are a layer worked out per pixel from the weather maps (`Shaders/Public/CloudLayer.ush`) instead of traced through the volume: crisp at every distance and without grain, popcorn cumulus, open and closed cells, decks, storm anvils, altocumulus and cirrus at the planet's scale, standing up near the limb, lit through the air (red at the terminator, bluish towards the limb). Below 40 km the volumetric clouds draw the same clouds from the same field, at the air's 0.65 height scale, so nothing changes pattern on the way up; the Sun's light function draws the clouds' shadows at every height (the engine's cloud shadow map, 3.5 ms on Medium, is off). Shape it in CloudLab first: `python Tools/CloudLab/cloudlab.py --lab layer.hlsl --clouds "<root>/Shaders/Public/Clouds.ush;<root>/Shaders/Public/CloudLayer.ush" --sheet look homelow homenadir homehigh hometerminator` (`u0=3` the clouds alone for timing, `u0=6` their kinds, `u1` leaves layers out); `python -I Tools/Content/make_cloud_patterns.py` bakes their patterns and `PLANETSIM_ASSETS=cloudlayer` imports them with the material.
- Test stand console: `PsTest <start|stop|throttle 0-1|altitude km|gimbal deg|night 0/1|speed 1-10|abort 0/1|run seconds>`. `PsLabLook <yaw> <pitch> <zoom> <height share>` places the Lab's camera.
- The launch site: `PsPadTime <sun elevation> <1 morning | 0 evening> <most cloud cover, 0: any>` moves the clock on until the Sun is that high over the pad on a clear enough day, and puts a new craft there; `PsSite <east m> <north m> <height m>` hangs the vessel in the air by the pad (with `ps.HoverVessel 1` it stays there).
- Weather: `PsGoToWeather <cumulus|storm|deck|front> <height m> <km south>` takes you to a sunlit place with that weather (for `storm`, to clear air 60–120 km from the towers with the camera facing them and the Sun behind you); `PsWeather <days>` shows the sky that many days ahead; `PsCloudParam <name> <value>` tunes the cloud material live (Extinction, Albedo, MultiScattering, MultiScatteringOcclusion, MultiScatteringEccentricity); `ps.CloudViewSamples <n>` / `ps.CloudShadowSamples <n>` override the preset's cloud ray samples, `ps.CloudTraceKm <km>` how far rays go.
- The Sun and the night side: `ps.SunGlare <strength>` scales the starburst (1; 0 is off); `PsWorldParam CityLights <0-1>` sets how bright the city lights are (0.6). The aurora: `PsAurora <0-1>` sets how active it is (-1: what the date says), `ps.AuroraBrightness <x>` how bright; for a look, `PsAurora 0.5` then `PsGoToWeather aurora 300 0`, which finds a dark, clear place by the curtains.
- Eclipses: `PsEclipse <solar|total|lunar> <height m> <minutes later>` moves the clock to the next one (2027-02-06, a ring; the next total one is on 2027-08-02) and the vessel to the middle of it; `PsLook Sun 8` turns the camera to it. `ps.MilkyWay <x>` sets the Milky Way's brightness, `ps.NightLight <x>` that of moonlight and earthshine, `ps.Haze <x>` how hazy the Earth's air is (1 follows the weather), `ps.EclipseSky <x>` how much daylight is left in a total eclipse (0.035), `ps.HeatHaze <-1|0|1>` air that bends light behind engines and at shock waves (-1: High and Epic only; 1 needs `r.RefractionQuality 2`).
- Screenshot aids: `ps.HoverVessel 1` holds the active vessel still relative to the ground (mid-air views); `PsCameraBearing <deg>` turns the camera to look along a compass bearing; `PsLandSunlit Earth <sun elevation> <height m>` puts you where the Sun is that high (negative: past the terminator). `PsLandLit <latitude> <longitude> <sun elevation> <height m> [most cloud cover]` moves the clock on to an afternoon with the Sun that high over a place on the home planet and puts you there.
- Graphics: **Settings → Graphics** has the presets Low, Medium (the default, 8–16 ms a frame at 1080p on a GTX 1060), High and Epic, a level of its own for clouds, shadows, effects, textures, landscape, smoothing and resolution, and the frame rate live beside them. On Low and Medium the resolution drops for a moment when a frame would take too long. `PsQuality 0-3` in flight or the `ps.Quality` console variable set the preset too. Everything is saved in `Saved/Config/WindowsEditor/GameUserSettings.ini`.
- `PsTurn <pitch> <yaw> <roll>` (-1 to 1 each; `PsTurn 0 0 0` lets go) holds the stick over, to see the nozzles swing.
- Cinematic shots: `PsCameraFocus <m>` moves the point the camera circles along the vessel (negative towards the engines), so `PsCameraFocus -40` then `PsCamera 55 -4 70` frames a booster's plume.
- The standalone game opens on the main menu. Esc (F10 in the editor) opens the same menu over a flight, the hangar, the Engine Lab or the test stand.
- **Settings → Display** has the window, the field of view, the interface's size and what is behind the menu (evening or night at the Cape, over Earth, on the Moon, or a surprise); **Sound** the volumes; **Controls** the mouse and every flight key.
- Fly to Mars: choose **Missions → Fly to Mars** (or `PsCraft MarsLander` then `PsParking Mars`). In the map (M), press **Mars** in the planner to plan the transfer, stage once to light the transfer engine, **Warp to node** and **Execute**. On the way, plan a **Correct**ion (target periapsis 25 km) a month out and again two weeks before arrival, and once more inside Mars's SOI. Stage again to drop the transfer stage, hold retrograde, warp to the atmosphere and let the 9 m shield take the entry. Below about 12 km and 520 m/s stage again (shield off, parachute armed); near 1 km stage once more to light the descent engine and `PsCutChute`, then land.
- Press Play in the editor and a two-stage rocket ("Orbiter 2") stands on a pad on the home planet's east coast.
- Fly it yourself with the navball, or press F8 for the ascent autopilot.
- Press M for the map. Click your orbit to add a maneuver node, drag its handles, or use the planners (circularize, transfer to the Moon, course correction, capture), then **Warp to node** and **Execute**.
- Press H to open the hangar, build or edit a rocket, and press Launch.
- F5 saves the flight, F9 loads it. **Save flight** in the pause menu saves it under a name; **Flights** lists, loads and deletes saves (`Saved/Saves`). A flight you leave is kept as the autosave.
- Try a reentry: in the console (~) type `PsCraft Capsule`, then `PsReentry 3415 -2.2` (or `PsReentry 4840 -10.5` for a lunar return; a height in km and the angle between nose and air can follow, so `PsReentry 3415 -2.2 46 90` starts in the thick of it, broadside), stage to arm the parachute, and use physics warp (`.` up to 4x). `PsCraft CapsuleNoShield` shows what the heat shield is for.
- `Orbiter3` is Orbiter 2 with a recoverable capsule (heat shield and parachute).
- Land on the Moon: `PsCraft Lander`, then `PsLand -3.01 -23.42 300` hovers it 300 m above the Apollo 12 site (`PsLand 0.674 23.473 300` is Tranquility Base). Stage to light the descent engine and fly it down; the HUD shows the height above the ground.
- Look at the sky: `PsLook Mars 14` turns the camera towards Mars, 14° to the side of the vessel.
- Visit anywhere: `PsLandOn <body> <latitude> <longitude> <height m>` hovers the vessel above any body; `PsLandSunlit <body> <sun elevation> <height m>` picks a spot in afternoon light (`PsLandSunlit Saturn 40 400000000` for a look at the rings).

## Hangar controls
| Input | Action |
|---|---|
| Click a part in the left list | Pick it up |
| Left click | Place the held part (on a green node or a part's surface) / pick up a placed part with everything below it |
| Right click | Select a part (resize procedural parts, see its stage) / drop the held part |
| Esc, Delete | Drop the held part / delete the selected part |
| X / Shift+X | Radial symmetry 1, 2, 3, 4, 6, 8× |
| R / Shift+R | Rotate the held part 15° |
| Ctrl+Z / Ctrl+Y | Undo / redo |
| Right drag, wheel, middle drag | Orbit, zoom, move up/down |

## Engine Lab and test stand controls
| Input | Action |
|---|---|
| Right drag, wheel, middle drag | Turn, zoom, move up and down |
| F (Lab) | See the whole engine |
| Space (stand) | Start and stop the engine |
| Shift / Ctrl (stand) | Throttle up and down |

## Data
- `Data/Parts/custom/*.json`: engines saved in the Engine Lab (the design; the part and its model are made from it).
- `Data/Parts/*.json`: the part catalog (shape profile, mass, attach nodes, engine, tank, decoupler, command, heat-shield, parachute and leg modules; maximum temperature and crash tolerance).
- `Data/Crafts/*.craft.json`: craft designs, as a tree of parts with stages.
- `Data/Terrain/<Body>/`: heights on the six cube faces (`heights.r16`, int16 on 1537 × 1537 nodes per face; the home planet's 8193 × 8193, 805 MB) and `terrain.json` (resolution, height scale, probe heights for tests). The game maps these files and `coast.bin` instead of reading them in: only the parts in use are in memory, and the files can't be replaced while the game or the editor is running. Made by `Tools/Terrain/make_tiles.py` from the downloads in `Data/Raw` (not in git):
  - Moon: NASA SVS CGI Moon Kit, `ldem_16_uint.tif` (LRO LOLA, 16 px/deg) and `lroc_color_poles_8k.tif`.
  - Earth, the home planet: the game's own, made by `Tools/PlanetGen` (below); nothing downloaded. The real Earth (NOAA ETOPO1 ice surface, 3-arcminute subset from the ERDDAP `etopo180` dataset, and Blue Marble Next Generation, December, `world.200412.3x21600x10800.jpg`) is no longer used; `make_tiles.py realearth earth coast earthcolor climate lights` still builds it.
  - Earth at night (the real Earth only): NASA Black Marble 2016, 3 km, grey (`earth_lights/BlackMarble_2016_3km_gray_geo.tif`).
  - The Milky Way (downloaded, not used yet): NASA SVS Deep Star Maps 2020 (`milky_way/milkyway_2020_8k.exr`).
  - Mars: MGS MOLA MEGDR 16 px/deg (`megt90n000eb.img`, PDS Geosciences) and the USGS Viking global colour mosaic, 925 m (`Mars_Viking_ClrMosaic_global_925m.tif`).
  - Venus, Jupiter, Saturn, Neptune: NASA 3D Resources colour maps (small). Mercury and Uranus are procedural.
  - Clouds come from the weather model (WeatherCore); no cloud imagery is downloaded.
- `Data/Stars/bsc5.csv`: the Yale Bright Star Catalog (9,096 stars), from `bsc5.dat.gz`.
- The home planet: `Data/Planet/home.txt` is its layout, one continent, sea, island, mountain range, plateau, rift, volcano, crater or lake a line (the format is at its top), meant to be edited. `powershell -File Tools/PlanetGen/build.ps1 <repository> <output folder>` builds `planetgen.exe` there; `planetgen Data/Planet/home.txt <output folder> 8192` grows the planet (coasts, ranges lifted and cut by rivers, climate, lakes, biomes and towns; cube faces of 8192 cells, 0.245 km; about half an hour and 6 GB of memory; 4096 takes about ten minutes and 1.6 GB, for trying changes; `name=value` after it tries a setting, `keep=1` keeps the river flow so that `repaint=1` can paint it again); `python -I Tools/PlanetGen/preview.py <output folder> <picture.png>` draws a map of it; `python -I Tools/PlanetGen/make_planet.py <output folder>` turns it into the game's data (heights, water map, colour, lights, relief, climate, surface; about 17 minutes and 4 GB at 8192), then `Tools/ue.ps1 content`. The game and the editor must be closed meanwhile: they map the height and water files.
- Rebuilding the planet data: put the downloads in `Data/Raw/<folder>/` (see `make_tiles.py`), run `python -I Tools/Terrain/make_tiles.py`, then `Tools/ue.ps1 content` to import the face textures into `Content/PlanetSim/Bodies`. `make_tiles.py normals` bakes the relief maps (craters and ridges seen from afar) from `Data/Terrain` alone; `coast` makes the coast map, `earthcolor` only Earth's colour faces and `lights` the city lights.
- `Data/Terrain/Earth/coast.bin`: the water map: near the shores of the sea and of every lake, the distance to the shore on a 50 m grid and the level of the water (version 2, from `make_planet.py`; git-lfs, 124 MB). Without it the coastline follows the coarser height data.
- The Sun's starburst, the sea's waves and the ground seen from the air (forest canopy, open country) are baked too: `python -I Tools/Content/make_glare.py`, `make_waves.py` and `make_aerial.py` (into `Data/Raw/derived`), then `Tools/ue.ps1 content`. So is the Milky Way: `python Tools/Content/make_milkyway.py` (needs OpenCV) from `Data/Raw/milky_way/milkyway_2020_8k.exr`.
- `Tools/ue.ps1 content` rebuilds every material but imports only the textures whose source or settings changed (`Tools/Content/imports.json` remembers); delete an entry there to force an import.
- `Data/Weather/earth_climate.bin`: Earth's climate grid for the weather (land, elevation, distance to the coast, smoothed land, cool upwelling coasts), made for the home planet by `make_planet.py climate` (for the real Earth by `make_tiles.py climate`).
- `Data/UI/Fonts`: Barlow, Barlow Condensed and B612 Mono (SIL Open Font License, texts beside them). `python Tools/figure_font.py` makes the figures' font from B612 Mono (narrow points; needs fontTools). `Data/UI/Pictures`: the pictures on the menu's cards and loading screens, the game's own: `Tools\shots.ps1 pic_orbit pic_reentry pic_lunarreturn pic_moon pic_mars pic_marsentry pic_flight pic_landing pic_pad pic_hangar pic_lab pic_stand`, then `python Tools/pictures.py`.
- Cloud noise: `python -I Tools/Content/make_noise.py` bakes the 3D Perlin–Worley and Worley noise the clouds are carved from (into `Data/Raw/derived/Noise`), and `Tools/ue.ps1 content` turns it into volume textures.
- After editing `Shaders/Public/Clouds.ush` or running `Tools/ue.ps1 content`, run `Tools/warm_shaders.ps1` once: the cloud shaders take about 25 minutes to compile the first time, and the clouds stay hidden until they are ready. Shape the clouds in the offline viewer first, where a change takes a second: `python Tools/CloudLab/cloudlab.py --sheet look orbit cumulus storm cirrus` (pictures in `Intermediate/CloudLab`; see `docs/ARCHITECTURE.md`).
- Surface textures (spacecraft finishes, the launch site and ground detail): twenty CC0 sets from ambientCG (see `ThirdParty/ambientCG/NOTICE.md`) in `Data/Raw/ambientcg/<Set>/`; `python -I Tools/Content/make_textures.py` prepares them and `Tools/ue.ps1 content` imports them into `Content/PlanetSim/Surfaces`.
- Each part in `Data/Parts/*.json` has a `finish` (`paint`, `foam`, `metal`, `ablator`, `tiles` or `concrete`) that picks its material; `color` tints it. Engines can say how their nozzles look (`nozzleRadius`, `nozzleRing` and `nozzleRingRadius` for clusters, `nozzleTemperature` in K for bells that glow), and where they swing from (`gimbalZ` in m; the model is then in two files, `SM_<id>` and `SM_<id>_gimbal`), legs how far they slide in and how long that takes (`travel` in m, `moveTime` in s).
- Part models: `Tools/Blender/build_parts.py` (Blender 4.2, headless) models the fixed parts into `Data/Raw/derived/Parts`: `& "C:\Program Files\Blender Foundation\Blender 4.2\blender.exe" -b --factory-startup -P Tools\Blender\build_parts.py -- engine_kv980 --preview` (no ids: all of them; previews in `Intermediate/Parts`). Then `$env:PLANETSIM_ASSETS='parts'; Tools\ue.ps1 content`. A part without a model shows its profile turned round its axis.
- The launch site: `Tools/Blender/build_site.py` models it in the same way (`-- TowerStorey Vab --preview`; no ids: all of it, about two minutes), and `Data/Sites/cape.json` says where things stand. After moving roads, buildings or lamps there, run `python Tools/Content/make_site_ground.py`, which draws the ground map and the lamps' light and scatters the plants (`cape_plants.json`). Then `$env:PLANETSIM_ASSETS='site,terrain'; Tools\ue.ps1 content`.

## Flight controls
The keys as delivered; **Settings → Controls** changes them.

| Keys | Action |
|---|---|
| W/S, A/D, Q/E | Pitch, yaw, roll (on the pad, W tips the nose over to the east) |
| Shift / Ctrl, Z, X | Throttle up/down, full, cut |
| Space | Next stage |
| T | Toggle SAS (modes are the buttons right of the navball) |
| G | Landing legs out or in (they come out by themselves below 500 m on the way down) |
| , . / | Time warp down, up, stop |
| [ ] | Switch vessel |
| M | Map view |
| F5 / F9 | Quicksave / quickload |
| R | Relaunch |
| H | Back to the hangar |
| F8 | Ascent autopilot to 200 km |
| F6 | Cheat: jump to a 400 km orbit |
| F7 | Cheat: jump onto a lunar transfer |
| F1, F3 | Hide the UI, frame debug info |
| Esc (F10 in the editor) | Menu: resume, save, load, settings, leave |
| Right mouse drag, wheel | Orbit camera, zoom |

**Planes** (the FC-1) start on runway 09, south-west of the pad. They roll with A/D and have the rudder on Q/E; the other keys of their own:

| Keys | Action |
|---|---|
| F / V | Flaps down / up a step (half for take-off, all the way for landing) |
| B | Air brake |
| Space (held) | Wheel brakes |
| P | Parking brake (lets go by itself when you throttle up) |
| G | Wheels up or down |
| T | Stability help on or off |
| C | From behind, cockpit, free view |

From the cockpit (C) the head-up display in the glass ahead shows what the plane does: the ring with wings is where it is going, the W where the nose points, speed on the left, height on the right, heading along the top with a diamond for the way to the runway, and near it the runway's outline. The head moves with the load and the plane shakes; **Settings → Display → Head movement** turns that down. The screens below it work too: the nav ball with speed and height on the left, a map with the runway in the middle, engine, fuel and wheels on the right, and the way home over the keypad.

Take off at about 70 m/s, climb, then wheels and flaps up. Land at 75 to 80 m/s with the flaps down. The last tenth of the throttle lights the afterburner. The buttons right of the navball do the same, and start again on the runway, in the air or 5 km before it. **Missions** has a first flight and a landing.

**Flight stick:** plug one in at any time. Stick, twist (rudder; nose wheel on the ground), throttle lever, hat (look round) and twelve buttons: 1 wheel brakes, 2 air brake, 3 and 4 flaps up and down, 5 wheels, 6 view, 7 parking brake, 8 stability help. The lever takes over once you move it. **Settings → Flight stick** shows what the game reads and changes all of it; it works for rockets too. Made for a Thrustmaster T.A320 Pilot and a T.Flight Stick X, but any stick Windows knows should do.

Console: `PsFly <height m> <speed m/s>`, `PsApproach <m before the runway>`, `PsView <0 behind | 1 cockpit | 2 free>`, `PsPlane <flaps 0-2> <air brake> <wheel brake> <parking brake> <help>` (-1 leaves one alone), `PsStick <right> <back> <twist> <throttle> [buttons] [hat]` (a made-up stick; nothing: the real one).

Click the button over the speed, left of the navball, to switch between surface, orbit and target speed. The arcs round the ball are throttle (left) and the fuel the engines can reach (right). The prograde and retrograde markers show once the craft moves. The HUD grows and shrinks with **Settings → Display → Interface size**.

## Map view
| Input | Action |
|---|---|
| Right mouse drag, wheel | Rotate, zoom |
| Tab | Focus the vessel, Earth or the Moon |
| Click an orbit | Add a maneuver node there |
| Drag a node handle | Change prograde (yellow), normal (purple) or radial (cyan) Δv; the farther you pull, the faster it changes |
| Delete | Delete the selected node |

The planners are top right. The maneuver panel under them edits the selected node in steps, shows the burn time and the resulting orbit and encounter, and has **Execute** (the node autopilot flies it) and **Warp to node**. The tracking list (bottom left) lets you fly or target any vessel, and target or focus the Moon.

Console commands (~): `PsOrbit <km>`, `PsMoon`, `PsMoonTransfer <periapsis km>`, `PsExecuteNode`, `PsWarpToNode`, `PsMap`, `PsSave <name>`, `PsLoad <name>`, `PsWarp <index>`, `PsAscent <km>`, `PsRelaunch`, `PsCraft <name>` (relaunch with another craft), `PsReentry <m/s> <flight-path degrees> [<height km> <nose degrees>]`, `PsStage`, `PsThrottle <0-1>`, `PsCamera <distance m> <pitch> <yaw>`, `PsHud <0|1>`, `PsNavLog <seconds>` (what feeds the navball, to `Saved/Logs/navball.csv`), `PsLand <latitude> <longitude> <height m>` (Moon), `PsLandOn <body> <lat> <lon> <height m>`, `PsLandSunlit <body> <sun elevation> <height m>`, `PsLook <body> <offset degrees>`, `PsParking <planet>` (parking orbit lined up with the next transfer window), `PsCutChute`, `PsWorldParam <name> <value>` (a look constant shared by the planet materials).

## Prerequisites
- Unreal Engine 5.8
- Visual Studio 2022 17.14+ with the "Game development with C++" workload and a Windows SDK
- git + git-lfs

## Modules
| Module | Type | Purpose |
|---|---|---|
| `AstroCore` | Runtime | Plain C++20 orbital maths, no Unreal types |
| `VesselCore` | Runtime | Plain C++20 vessel logic: parts, crafts, mass, fuel flow, staging |
| `TerrainCore` | Runtime | Plain C++20 planet surfaces: cube-sphere mapping, height maps, noise and craters, quadtree, chunk meshes |
| `WeatherCore` | Runtime | Plain C++20 weather of the Earth, as a function of time |
| `EngineCore` | Runtime | Plain C++20 rocket engine design: combustion, cycles, masses, test runs, models |
| `PlanetSimShaders` | Runtime (PostConfigInit) | Maps `Shaders/` to the virtual path `/PlanetSim` |
| `PlanetSim` | Runtime (primary) | The game; `Universe/AstroConversions.h` converts AstroCore ↔ Unreal space |
| `PlanetSimEditor` | Editor | Editor tools (later phases) |
| `PlanetSimTests` | Editor | Automation tests, including the shared AstroCore cases |

## Working with the Unreal project
`Tools/ue.ps1` finds the engine on its own: from `PLANETSIM_UE_ROOT`, then the Epic Launcher's install list, then common folders on every drive (for example `G:\UE\UE_5.8`). Run these from the project folder:

```powershell
powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 build
```

```powershell
powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 test
```

```powershell
powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 editor
```

```powershell
powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 projectfiles
```

- `build` compiles the editor.
- `test` builds, then runs every `PlanetSim.*` automation test headless and exits non-zero on any failure.
- `editor` opens the editor.
- `projectfiles` generates the Visual Studio solution.
- `content` regenerates the materials in `Content/PlanetSim/Materials` from `Tools/Content/make_assets.py` (headless editor; log in `Saved/Logs/MakeAssets.log`).

## Screenshot a scene without playing
`-PsScreenshot=<file.png>` saves a screenshot, including the UI, after `-PsScreenshotDelay` seconds (default 8), then quits. `-PsCommands="PsOrbit 200;PsMap"` runs console commands two seconds after the first scene starts (not again in later ones, such as a rocket launched from the hangar). Add `-unattended` so no dialog (such as a graphics-driver warning) can block the run. Choose the scene with the map URL options:

```powershell
& "G:\UE\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "$PWD\PlanetSim.uproject" "/Engine/Maps/Entry?mode=hangar?craft=Orbiter2" -game -windowed -ResX=1600 -ResY=900 -unattended -PsScreenshot="$PWD\Saved\Shots\hangar.png"
```

Named scenes, saved to `Saved/Shots/<name>.png` (pad, padclose, vents, ignition, padfire, padfirenight, complex, complexday, complexlow, complexhigh, complexdusk, complexnight, table, crewarm, scrub, spacecenter, spacecenterup, spacenight, teststand, lab, lababove, labclose, labback, standready, standfire, standclose, standwide, standnight, standmethane, standhydrogen, standgoliath, standgimbal, standfail, standcell, hangar, capsule, interstage, cluster, gimbal, upperengine, marslander, legsin, canopy, lander, liftoff, ascent, plumeclose, maxq, plume20km, vacuum, map, reentry, lunarreturn, chute, earthorbit, cumulus, cumulustop, cirrus, storm, stormhigh, deck, sunset, sunsetback, dusk, terminator, nightside, front, milkyway, milkywayup, eclipse, eclipsesky, eclipseorbit, lunareclipse, bloodmoon, behindmoon, earthshine, moonlight, transonic, shockwaves, earthhigh, sealow, seamid, seasunset, seasunsethigh, shore, coast, citylights, aurora, auroraup, auroraorbit, aurorasouth, earthfar, cloudtops, moonsun, padterrain, moonlanding, moonhorizon, moonorbit, mars, marssurface, marshorizon, marsorbit, saturn, jupiter; the menu's scenes and pages: menu, menucape1–5, menunight, menunight1, 2 and 4, menuorbit, 1 and 2, menumoon, 1 and 2, menulaunch, menumissions, menuflights, menusettings, menudisplay, menusound, menucontrols, menucredits, menucover, pausemenu, pausesave, pausehangar; and pic_* for the menu's pictures). Shots are 1600 × 900 unless `PLANETSIM_SHOT_RES` is set (for example `1920x1080` to check the frame budget), at the Medium preset unless `PLANETSIM_SHOT_QUALITY` is set (0–3). The log also lists where each planet appears on screen, and the last line printed for each shot is its frame time, averaged over the two seconds before the shot. `PLANETSIM_SHOT_PROFILE=1` also writes a GPU profile (ProfileGPU) to `Saved/Logs/PlanetSim.log`, and `PLANETSIM_SHOT_EXTRA` adds console commands (for example `r.VolumetricRenderTarget.Mode 1`) for experiments. `PLANETSIM_SHOT_MACH` (as the transonic and shockwaves scenes do by themselves) makes the shot wait, from its delay on, until the vessel is at that Mach number. Screenshot runs ignore the mouse and keyboard and leave the saved graphics preset alone:

```powershell
powershell -ExecutionPolicy Bypass -File Tools\shots.ps1 liftoff vacuum reentry
```

To try the menus and loading screens in a real run without hands, `-PsPlay` plays a script: seconds since the start, then `key <name>`, `type <text>`, `click <x> <y>` (pixels), `shot <name>` (to `Saved/Shots/play_<name>.png`) or a console command. It changes the player's own settings and saves, like a player would.

```powershell
& "G:\UE\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "$PWD\PlanetSim.uproject" "/Engine/Maps/Entry?mode=menu" -game -windowed -ResX=1920 -ResY=1080 -unattended -PsPlay="9 key Down|10 key Enter|11 shot missions|12 quit"
```

Menu console: `PsMenu <launch|missions|flights|save|settings|display|sound|controls|credits|none|cover>` opens a page (over a flight: the pause menu), `PsMenuShot <number> <share>` stops the main menu's camera in one shot (share below 0: plays on), `PsHangarLook <yaw> <pitch> <distance m> <up m>` places the hangar's camera, `-PsNoUi` leaves the interface out of a screenshot.

## AstroCore tests without Unreal
These need only Visual Studio 2022:

```powershell
powershell -ExecutionPolicy Bypass -File Tools\AstroTests\build_tests.ps1
```

The test cases live in `Source/PlanetSimTests/Private/AstroCore/`. The same files compile here, through `Tools/AstroTests/TestMain.cpp`, and in Unreal, through `AstroCoreAutomation.cpp`.
