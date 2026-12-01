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
