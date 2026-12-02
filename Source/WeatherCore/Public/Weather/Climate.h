// WeatherCore: what the weather needs to know about the ground.
//
// Data/Weather/earth_climate.bin, made by Tools/Terrain/make_tiles.py climate:
//   "PSWC", int32 version (1), int32 width, int32 height, then five float32 fields
//   of width x height, row 0 at latitude 90 - half a cell, column 0 at longitude
//   -180 + half a cell:
//     land       fraction of the cell above sea level
//     elevation  mean height of the land, m
//     coast      distance to the coast, km (positive over the sea, negative over land)
//     landbelt   land fraction smoothed over about 6 degrees
//     upwelling  0..1, cool water off subtropical west coasts
#pragma once

#include "Weather/WeatherApi.h"

#include <memory>
#include <string>
#include <vector>

namespace weather {

struct ClimateCell {
    double land = 0.0;
    double elevation = 0.0;
    double coast = 1000.0;
    double landbelt = 0.0;
    double upwelling = 0.0;
};

class ClimateGrid {
public:
    WEATHERCORE_API bool Load(const std::string& path, std::string* error = nullptr);
    // A world without land, for tests.
    WEATHERCORE_API static std::shared_ptr<ClimateGrid> Ocean(int width = 72, int height = 36);

    // Bilinear, wrapping in longitude.
    WEATHERCORE_API ClimateCell Sample(double latitudeDeg, double longitudeDeg) const;
    bool Valid() const { return width_ > 0 && height_ > 0; }
    int Width() const { return width_; }
    int Height() const { return height_; }

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<float> fields_[5];
};

}  // namespace weather
