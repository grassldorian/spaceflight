# Ported SebLague code

Every file in this project that contains code ported or adapted from
[Sebastian Lague's repositories](https://github.com/SebLague) must be listed
here, and must keep a header comment naming its source file. All sources
below are MIT-licensed (see `LICENSE.txt`). The game's credits screen must
credit Sebastian Lague.

**Do not port from `Smoke-Simulation`**: it has no license, so it is ideas only.

| Our file | Source repo → file | Status |
|---|---|---|
| `Source/TerrainCore/Private/Terrain/Noise.cpp`, `Public/Terrain/Noise.h` | Solar-System → `Assets/Scripts/Celestial/Shaders/Includes/SimplexNoise.cginc` (Keijiro Takahashi's port of Ashima Arts' webgl-noise, MIT), `FractalNoise.cginc` (simple and ridge noise), `Craters.cginc` (crater shape), `Math.cginc` (smooth min/max); layering after `Compute/Height/MoonHeight.compute` | Ported (Phase 7): double precision, metres, feature-size filtering, hashed multi-scale crater lattice |
| _(ground shading material functions)_ | Solar-System → `Celestial/Shading/*`, `Shaders/Surface/Earth.shader`, `Includes/Triplanar.cginc` | Not used: `M_Terrain`'s triplanar ground detail (Phase 9) is written from scratch |
| _(post-process ocean)_ | Solar-System → `Shaders/PostProcessing/OceanEffect.shader` | Planned (Phase 7) |
| _(post-process atmosphere, non-primary bodies)_ | Solar-System → `Shaders/PostProcessing/Atmosphere.shader`, `Compute/Atmosphere/AtmosphereTexture.compute`; Fluid-Planet → `Assets/Graphics/Celestial/Atmosphere/*` | Planned (Phase 7) |
| _(star field)_ | Geographical-Adventures → `Assets/Scripts/Game/Solar System/StarRenderer.cs`, `StarData.cs` | Not used: `ASkyActor` is written from scratch |
| _(lat/long maths)_ | Geographical-Adventures → `Assets/Scripts/Game/Misc/GeoMaths.cs`, `Shader Common/GeoMath.hlsl` | Planned (Phase 7) |
| _(cloud noise baker)_ | Clouds → `Assets/Scripts/Clouds/Noise/Compute/NoiseGenCompute.compute`, `WeatherMapGen.compute` | Planned (Phase 7) |
| _(cube-sphere chunk mesher)_ | Procedural-Planets → `TerrainFace.cs` | Not used: TerrainCore has its own equal-angle cube sphere and chunk mesher |
