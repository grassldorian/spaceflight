// TerrainCore: the cube-sphere that planet surfaces are built on.
//
// Body-fixed axes: +x towards longitude 0, +y towards 90 E, +z north. Six faces in
// order +X, -X, +Y, -Y, +Z, -Z, each with an outward normal n and axes a (u) and
// b (v), right-handed (a x b = n). The equatorial faces have a = east, b = north.
// The equal-angle mapping keeps cells close to the same size:
//     direction(u, v) = normalize(n + a tan(pi/4 u) + b tan(pi/4 v)),  u, v in [-1, 1].
// Tools/Terrain/make_tiles.py uses the same faces.
#pragma once

#include "Terrain/TerrainApi.h"

#include "Astro/Vec3d.h"

namespace terrain {

inline constexpr int kFaceCount = 6;

struct FaceAxes {
    astro::Vec3d normal;
    astro::Vec3d axisU;
    astro::Vec3d axisV;
};

TERRAINCORE_API const FaceAxes& Face(int face);

// Unit body-fixed direction of face coordinates (u, v in [-1, 1]).
TERRAINCORE_API astro::Vec3d FaceToDirection(int face, double u, double v);

struct FacePoint {
    int face = 0;
    double u = 0.0;  // [-1, 1]
    double v = 0.0;  // [-1, 1]
};

// The face a direction falls on and its coordinates there (any non-zero length).
TERRAINCORE_API FacePoint DirectionToFace(const astro::Vec3d& direction);

// Texture coordinates of face coordinates: texel centres, row 0 at v = +1.
inline double FaceTextureU(double u) { return 0.5 * (u + 1.0); }
inline double FaceTextureV(double v) { return 0.5 * (1.0 - v); }

}  // namespace terrain
