// TerrainCore: what grows on the ground and what it is made of, about a kilometre a sample.
//
// Data/Terrain/<Body>/surface.bin (Tools/PlanetGen/make_planet.py surface): header 'PSSU',
// version 1, samples a face side; then the six cube faces, rows of increasing v, four bytes a
// sample: tree cover, warmth (annual mean, -20 to 30 C), moisture (rain against what the warmth
// takes up, 0 to 2) and loose sand. Samples sit at cell centres, as planetgen's cells do. The
// file is mapped, not read: only the parts in use are in memory.
#pragma once

#include "Terrain/CubeSphere.h"
#include "Terrain/TerrainApi.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace terrain {

struct Surface {
    double trees = 0.0;   // share of the ground under trees, 0..1
    double warmth = 0.0;  // annual mean at the ground, C
    double moist = 0.0;   // under 0.25 desert, over 1 wet
    double sand = 0.0;    // share of loose sand, 0..1
};

class SurfaceMap {
public:
    TERRAINCORE_API bool Load(const std::string& path, std::string* error = nullptr);
    // For tests: size samples a face side, 6 * size * size * 4 bytes in the file's order.
    TERRAINCORE_API void Assign(int size, std::vector<uint8_t> samples);

    bool Empty() const { return size_ == 0; }
    int Size() const { return size_; }

    // Bilinear between sample centres; at a face's edges the nearest samples of that face.
    TERRAINCORE_API Surface Sample(const astro::Vec3d& direction) const;

private:
    int size_ = 0;
    const uint8_t* samples_ = nullptr;
    std::shared_ptr<const void> keep_;  // the mapped file, or what Assign was given
};

}  // namespace terrain
