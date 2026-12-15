// TerrainCore: noise and craters for surface detail finer than the height data.
//
// Ported from Sebastian Lague's Solar-System (MIT): simplex noise
// (Includes/SimplexNoise.cginc, itself Keijiro Takahashi's port of Ashima Arts'
// webgl-noise, MIT), fractal and ridge noise (Includes/FractalNoise.cginc) and the
// crater shape (Includes/Craters.cginc, smooth min/max from Includes/Math.cginc).
// Changes: double precision, physical units (metres), octaves finer than a
// requested feature size are faded out (so coarse chunks are prefiltered), and
// craters come from a hashed cell lattice at several sizes instead of a list, so
// they continue down to metre scale anywhere on a planet.
#pragma once

#include "Terrain/TerrainApi.h"

#include "Astro/Vec3d.h"

#include <cstdint>

namespace terrain {

// 3D simplex noise, roughly in [-1, 1].
TERRAINCORE_API double SimplexNoise(const astro::Vec3d& p);

// Sum of octaves. The first octave has the given wavelength (m) and amplitude (m);
// each next octave's wavelength shrinks by lacunarity and amplitude by persistence.
struct FractalSettings {
    double wavelength = 1000.0;
    double amplitude = 0.0;
    int octaves = 0;
    double persistence = 0.5;
    double lacunarity = 2.0;
    uint32_t seed = 0;
};

// Fractal noise at a position in metres. Octaves with wavelengths below about four
// times featureSize fade out; featureSize 0 keeps them all.
TERRAINCORE_API double FractalNoise(const astro::Vec3d& p, const FractalSettings& settings, double featureSize);

// Ridge noise in [0, amplitude-ish]: sharp crests where the noise crosses zero.
TERRAINCORE_API double RidgeNoise(const astro::Vec3d& p, const FractalSettings& settings, double featureSize, double power = 2.0,
                                  double gain = 1.0);

// Gullies down a slope (erosion noise, our own): per octave a lattice of cells, each with stripes
// that run down the slope at a phase of its own, blended smoothly from cell to cell. Each octave
// follows the slope that the coarser ones left, so the gullies branch, with spurs and sharp crests
// between them. up: the unit normal; slope: the gradient of the ground underneath (m per m, uphill,
// along the ground). Returns metres, within about +-(the sum of the amplitudes).
struct ErosionSettings {
    double wavelength = 1000.0;  // m between the first octave's gullies
    double amplitude = 0.0;      // m
    int octaves = 0;
    double persistence = 0.5;
    double steer = 1.0;      // how strongly the sides of a gully turn the finer ones
    double sharpness = 0.0;  // 0: rounded crests and gullies; 1: sharp crests, V-shaped gullies
    uint32_t seed = 0;
    // Gridded: the terrain shader draws the octaves a chunk's vertices are too far apart for, from the
    // same numbers (Tools/Content/make_assets.py, TERRAIN_HLSL). Wavelengths are powers of two of at most
    // 4096 m (so whole cells fit the shader's detail origins, see DetailOrigin), the cells are not
    // offset, the hash is 32-bit and the wave a polynomial: sharp crests, and gullies rounded or, with
    // sharpness, V-shaped.
    bool gridded = false;
};

// Where an erosion sum stops: the slope that the octaves summed so far leave (m per m, along the
// ground), from which the next octave would continue.
struct ErosionState {
    astro::Vec3d along;
};

// The 32-bit cell hash of gridded erosion noise (the shader computes the same).
TERRAINCORE_API uint32_t GullyHash(int32_t x, int32_t y, int32_t z, uint32_t salt);
TERRAINCORE_API double ErosionNoise(const astro::Vec3d& p, const astro::Vec3d& up, const astro::Vec3d& slope, const ErosionSettings& settings,
                                    double featureSize, ErosionState* outState = nullptr);

// Craters at sizes from maxRadius down to minRadius, halving each octave. Each
// octave places at most one crater per cubic cell of cellFactor * radius, with the
// given probability, centred on the sphere through the sample point.
struct CraterSettings {
    double maxRadius = 0.0;    // m; 0 disables craters
    double minRadius = 2.0;    // m
    double cellFactor = 4.0;
    double probability = 0.35;
    double depthRatio = 0.45;  // relief / radius for a fresh crater
    double rimWidth = 0.6;     // in radii beyond the edge
    double rimSteepness = 0.6;
    double smoothness = 0.25;
    uint32_t seed = 1;
};

// Height change (m) from craters at a body-fixed position on (or near) a sphere of
// the given radius. Craters smaller than featureSize are skipped.
TERRAINCORE_API double CraterHeight(const astro::Vec3d& position, double sphereRadius, const CraterSettings& settings,
                                    double featureSize);

TERRAINCORE_API double SmoothMin(double a, double b, double k);
TERRAINCORE_API double SmoothMax(double a, double b, double k);

}  // namespace terrain
