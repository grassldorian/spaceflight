// TerrainCore: a planet's measured heights on the six cube faces.
//
// Data/Terrain/<Body>/heights.r16 holds 6 faces x N x N little-endian int16
// samples on grid nodes (u = -1 + 2i/(N-1), rows of increasing v), so faces share
// their edge samples. height = sample * heightScale + heightOffset (m above the
// body's reference radius). terrain.json next to it gives N, the scale and offset,
// and a few probe heights read straight from the source data, for tests.
// The file is mapped, not read: only the parts in use are in memory.
#pragma once

#include "Terrain/CubeSphere.h"
#include "Terrain/TerrainApi.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace terrain {

struct TerrainProbe {
    std::string name;
    double latitude = 0.0;   // deg
    double longitude = 0.0;  // deg
    double height = 0.0;     // m
};

struct TerrainInfo {
    int resolution = 0;
    double heightScale = 1.0;
    double heightOffset = 0.0;
    double minHeight = 0.0;
    double maxHeight = 0.0;
    std::vector<TerrainProbe> probes;
};

// Reads terrain.json (the small fixed format the tiler writes).
TERRAINCORE_API bool ReadTerrainInfo(const std::string& path, TerrainInfo& out, std::string* error = nullptr);

class HeightMap {
public:
    TERRAINCORE_API bool Load(const std::string& heightsPath, const TerrainInfo& info, std::string* error = nullptr);
    // Builds from samples (6 * N * N, face-major, row-major), for tests.
    TERRAINCORE_API void Assign(std::vector<int16_t> samples, int resolution, double scale, double offset);

    bool Empty() const { return resolution_ == 0; }
    int Resolution() const { return resolution_; }
    double MinHeight() const { return minHeight_; }
    double MaxHeight() const { return maxHeight_; }

    // Smooth (Catmull-Rom) height at a direction or face point, m.
    TERRAINCORE_API double Sample(const astro::Vec3d& direction) const;
    TERRAINCORE_API double Sample(const FacePoint& point) const;

private:
    double At(int face, int i, int j) const;
    void FindRange(size_t count);

    const int16_t* samples_ = nullptr;
    std::shared_ptr<const void> keep_;  // what holds the samples: a mapped file or a vector
    int resolution_ = 0;
    double scale_ = 1.0;
    double offset_ = 0.0;
    double minHeight_ = 0.0;
    double maxHeight_ = 0.0;
};

}  // namespace terrain
