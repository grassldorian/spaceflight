// TerrainCore: dune fields where the ground is loose sand.
//
// Dunes across the wind: a long gentle windward side and a slip face at sand's angle of repose,
// crests most of a kilometre apart and bent into crescents, with smaller dunes riding on the big
// ones. The wind comes from the latitude: the trade winds below about 26 degrees carry the sand
// towards the west and the equator, the westerlies above 34 towards the east and the pole; between
// them both patterns cross into networks of star dunes. Where the sand thins out the crests break
// up into separate dunes, and then there are none.
#pragma once

#include "Astro/Vec3d.h"
#include "Terrain/TerrainApi.h"

#include <cstdint>

namespace terrain {

struct DuneSettings {
    double height = 0.0;      // m, crest over trough where the sand is deep; 0: no dunes
    double spacing = 900.0;   // m between crests
    double slipSlope = 0.62;  // tan(32 degrees): sand's angle of repose
    double minSand = 0.08;    // share of sand below which there are none
    uint32_t seed = 0;
};

// Which way the sand moves at a place: a unit vector along the ground (body-fixed, z north).
TERRAINCORE_API astro::Vec3d DuneWind(const astro::Vec3d& direction);

// How high the dunes stand over the ground between them, 0 to about settings.height, at a place
// with this share of loose sand on a body of this radius (m). Features finer than featureSize (m)
// are smoothed to their mean, so that coarse meshes stand as high on average as fine ones.
TERRAINCORE_API double DuneHeight(const astro::Vec3d& direction, double radius, double sand, const DuneSettings& settings,
    double featureSize);

}  // namespace terrain
