// TerrainCore: distance to the nearest coast, finer than the height data.
//
// Data/Terrain/<Body>/coast.bin (Tools/Terrain/make_tiles.py coast) covers the six cube
// faces with tiles of cells x cells, storing only the tiles near a coast: int8 steps of
// `unit` metres on grid nodes, positive on land. Everything further than 127 steps from
// a coast reads as +-Limit().
#pragma once

#include "Terrain/CubeSphere.h"
#include "Terrain/TerrainApi.h"

#include <cstdint>
#include <string>
#include <vector>

namespace terrain {

class CoastMap {
public:
    TERRAINCORE_API bool Load(const std::string& path, std::string* error = nullptr);
    // directory: 6 x tiles x tiles entries (-1 all land, -2 all water, else a tile index).
    TERRAINCORE_API void Assign(int tiles, int cells, double unit, std::vector<int32_t> directory, std::vector<int8_t> samples);

    bool Empty() const { return tiles_ == 0; }
    double Limit() const { return 127.0 * unit_; }

    // Metres to the coast, positive on land (bilinear, clamped to +-Limit()).
    TERRAINCORE_API double Sample(const astro::Vec3d& direction) const;

private:
    int tiles_ = 0;
    int cells_ = 0;
    double unit_ = 1.0;
    std::vector<int32_t> directory_;
    std::vector<int8_t> samples_;
};

}  // namespace terrain
