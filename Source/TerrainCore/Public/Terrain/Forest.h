// TerrainCore: where the trees of the home planet stand.
//
// The planet is cut into tiles (the chunks of one quadtree level, about a kilometre across), and
// every tile has its own fixed set of trees: the same on every visit, whatever detail the ground is
// drawn with. A fine grid over each cube face gives every few metres a chance of a tree, taken
// where the surface map's tree cover says so, thinned into stands and clearings; the kind follows
// warmth and moisture (spruce and birch in the cold, pine and oak in between, rainforest, palms
// and acacia in the warmth, bushes where it is dry), and no tree stands in water, on the shore, on
// cliffs, on sand or on a flattened site such as the launch site. Under the trees, the undergrowth:
// ferns, with a chance of their own in every cell, most in the wet tropics, and there young trees too.
#pragma once

#include "Astro/Vec3d.h"
#include "Terrain/Quadtree.h"
#include "Terrain/TerrainApi.h"

#include <cstdint>
#include <vector>

namespace terrain {

class TerrainModel;

enum class TreeKind : uint8_t { Spruce, Pine, Oak, Birch, Rainforest, Acacia, Palm, Bush, Fern, Sapling, Count };

// Ferns and saplings: the undergrowth, which the game draws only near the camera.
constexpr bool IsUndergrowth(TreeKind kind) { return kind == TreeKind::Fern || kind == TreeKind::Sapling; }

// Models of each kind (the game picks one by TreeInstance::variant).
constexpr int kTreeVariants = 2;

TERRAINCORE_API const char* TreeKindName(TreeKind kind);

// The ground each kind needs to itself (m): its crown's width, roughly.
TERRAINCORE_API double TreeSpacing(TreeKind kind);

struct ForestSettings {
    int tileLevel = 11;      // quadtree level of a tile (about 0.98 km on the home planet)
    int cellsPerTile = 192;  // candidate spots along a tile's side (about 5 m apart)
    double density = 1.0;    // share of the trees kept (the quality preset's)
    double maxSlope = 0.7;   // steeper (rise per metre) is rock: no trees
    bool trees = true;       // scatter the trees
    bool undergrowth = true; // and the undergrowth under them (the game scatters it apart, in tiles two levels finer with
                             // a quarter of the cells each: the same grid of spots, near the camera only)
    uint32_t seed = 41;
};

struct TreeInstance {
    float x = 0.0f, y = 0.0f, z = 0.0f;  // body-fixed, m, from the tile's origin
    float yaw = 0.0f;                    // rad about the local vertical
    float scale = 1.0f;
    float stretch = 1.0f;  // height against width: scale across, scale * stretch up
    TreeKind kind = TreeKind::Spruce;
    uint8_t variant = 0;   // which of the kind's kTreeVariants models
};

struct ForestTile {
    ChunkKey key;
    astro::Vec3d origin;  // body-fixed, m: on the sphere of the planet's radius, at the tile's middle
    astro::Vec3d up;      // the local vertical there
    std::vector<TreeInstance> trees;
};

// The trees of one tile (key.level must be settings.tileLevel). Needs the model's surface map;
// without one the tile is empty.
TERRAINCORE_API void ScatterTrees(const TerrainModel& model, const ChunkKey& key, const ForestSettings& settings, ForestTile& out);

// The tiles with a part within reach (m) of a body-fixed position (also across cube-face edges).
TERRAINCORE_API std::vector<ChunkKey> TilesNear(const astro::Vec3d& position, double radius, double reach, const ForestSettings& settings);

}  // namespace terrain
