// TerrainCore: distance to the nearest shore, and the level of the water there.
//
// Data/Terrain/<Body>/coast.bin covers the six cube faces with tiles of cells x cells,
// storing only the tiles near a shore: int8 steps of `unit` metres on grid nodes, positive
// on land. Everything further than 127 steps from a shore reads as +-Limit().
// Version 1 (Tools/Terrain/make_tiles.py coast) knows only the sea. Version 2
// (Tools/PlanetGen/make_planet.py) adds lakes: each tile has a palette of up to four water
// levels and every node the index of the water nearest to it; tiles inside a lake name
// it from a table of lake levels. The file is mapped, not read: only the tiles in use are
// in memory.
#pragma once

#include "Terrain/CubeSphere.h"
#include "Terrain/TerrainApi.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace terrain {

class CoastMap {
public:
    TERRAINCORE_API bool Load(const std::string& path, std::string* error = nullptr);
    // directory: 6 x tiles x tiles entries (-1 all land, -2 all water, else a tile index).
    TERRAINCORE_API void Assign(int tiles, int cells, double unit, std::vector<int32_t> directory, std::vector<int8_t> samples);
    // Version 2: directory entries -3 - k name lakes[k]; per tile record four palette levels
    // and per node an index into them (same layout as samples).
    TERRAINCORE_API void AssignLevels(std::vector<float> lakes, std::vector<float> palettes, std::vector<uint8_t> indices);

    bool Empty() const { return tiles_ == 0; }
    bool HasLevels() const { return palettes_.base != nullptr || lakeCount_ > 0; }
    double Limit() const { return 127.0 * unit_; }

    // Metres to the shore, positive on land (bilinear, clamped to +-Limit()), and the level
    // of the nearest water (m; 0, the sea, without levels).
    TERRAINCORE_API double Sample(const astro::Vec3d& direction, double* outLevel = nullptr) const;

private:
    // Per tile record, a block of bytes `stride` apart (in the file: the records' parts).
    struct View {
        const uint8_t* base = nullptr;
        size_t stride = 0;
        const uint8_t* Tile(size_t tile) const { return base + tile * stride; }
    };
    struct Owned;  // what Assign and AssignLevels are given

    int tiles_ = 0;
    int cells_ = 0;
    double unit_ = 1.0;
    const int32_t* directory_ = nullptr;
    const float* lakes_ = nullptr;
    size_t lakeCount_ = 0;
    View samples_;   // int8 steps
    View palettes_;  // four float levels (not always aligned in the file)
    View indices_;   // per node, which of the four
    std::shared_ptr<const void> keep_;    // the mapped file, or what Assign was given (copies share it)
    std::shared_ptr<const void> levels_;  // what AssignLevels was given
};

}  // namespace terrain
