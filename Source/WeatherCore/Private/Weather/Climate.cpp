#include "Weather/Climate.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>

namespace weather {

bool ClimateGrid::Load(const std::string& path, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        if (error) *error = "cannot open " + path;
        return false;
    }
    char magic[4] = {};
    int32_t header[3] = {};
    file.read(magic, 4);
    file.read(reinterpret_cast<char*>(header), sizeof(header));
    if (!file || std::memcmp(magic, "PSWC", 4) != 0 || header[0] != 1 || header[1] <= 0 || header[2] <= 0) {
        if (error) *error = "not a version 1 climate grid: " + path;
        return false;
    }
    const size_t count = static_cast<size_t>(header[1]) * static_cast<size_t>(header[2]);
    for (std::vector<float>& field : fields_) {
        field.resize(count);
        file.read(reinterpret_cast<char*>(field.data()), static_cast<std::streamsize>(count * sizeof(float)));
    }
    if (!file) {
        if (error) *error = "truncated climate grid: " + path;
        return false;
    }
    width_ = header[1];
    height_ = header[2];
    return true;
}

std::shared_ptr<ClimateGrid> ClimateGrid::Ocean(int width, int height) {
    auto grid = std::make_shared<ClimateGrid>();
    grid->width_ = width;
    grid->height_ = height;
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    for (std::vector<float>& field : grid->fields_) {
        field.assign(count, 0.0f);
    }
    std::fill(grid->fields_[2].begin(), grid->fields_[2].end(), 3000.0f);  // far from any coast
    return grid;
}

ClimateCell ClimateGrid::Sample(double latitudeDeg, double longitudeDeg) const {
    ClimateCell cell;
    if (!Valid()) {
        return cell;
    }
    // Cell centres: row r at latitude 90 - (r + 0.5) * 180 / height.
    const double y = std::clamp((90.0 - latitudeDeg) / 180.0 * height_ - 0.5, 0.0, height_ - 1.0);
    double x = (longitudeDeg + 180.0) / 360.0 * width_ - 0.5;
    x -= std::floor(x / width_) * width_;
    const int y0 = std::min(static_cast<int>(y), height_ - 1);
    const int y1 = std::min(y0 + 1, height_ - 1);
    const int x0 = static_cast<int>(x) % width_;
    const int x1 = (x0 + 1) % width_;
    const double fy = y - y0, fx = x - std::floor(x);
    double values[5];
    for (int f = 0; f < 5; ++f) {
        const std::vector<float>& field = fields_[f];
        const double top = field[static_cast<size_t>(y0) * width_ + x0] * (1.0 - fx) + field[static_cast<size_t>(y0) * width_ + x1] * fx;
        const double bottom = field[static_cast<size_t>(y1) * width_ + x0] * (1.0 - fx) + field[static_cast<size_t>(y1) * width_ + x1] * fx;
        values[f] = top * (1.0 - fy) + bottom * fy;
    }
    cell.land = values[0];
    cell.elevation = values[1];
    cell.coast = values[2];
    cell.landbelt = values[3];
    cell.upwelling = values[4];
    return cell;
}

}  // namespace weather
