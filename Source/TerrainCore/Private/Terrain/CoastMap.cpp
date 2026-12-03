#include "Terrain/CoastMap.h"

#include <algorithm>
#include <cstring>
#include <fstream>

namespace terrain {

namespace {

struct CoastHeader {
    char magic[4];
    uint32_t version;
    uint32_t tiles;
    uint32_t cells;
    float unit;
    uint32_t count;
};
static_assert(sizeof(CoastHeader) == 24);

}  // namespace

bool CoastMap::Load(const std::string& path, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    CoastHeader header{};
    if (!file || !file.read(reinterpret_cast<char*>(&header), sizeof(header)) || std::memcmp(header.magic, "PSCO", 4) != 0 || header.version != 1 ||
        header.tiles == 0 || header.tiles > 4096 || header.cells == 0 || header.cells > 1024) {
        if (error) {
            *error = "no usable coast map at " + path;
        }
        return false;
    }
    std::vector<int32_t> directory(static_cast<size_t>(kFaceCount) * header.tiles * header.tiles);
    const size_t tileSize = static_cast<size_t>(header.cells + 1) * (header.cells + 1);
    std::vector<int8_t> samples(tileSize * std::min<size_t>(header.count, directory.size()));
    file.read(reinterpret_cast<char*>(directory.data()), static_cast<std::streamsize>(directory.size() * sizeof(int32_t)));
    file.read(reinterpret_cast<char*>(samples.data()), static_cast<std::streamsize>(samples.size()));
    const bool complete = file && std::all_of(directory.begin(), directory.end(), [&](int32_t t) {
        return t >= -2 && (t < 0 || (static_cast<size_t>(t) + 1) * tileSize <= samples.size());
    });
    if (!complete) {
        if (error) {
            *error = path + " is damaged or cut short";
        }
        return false;
    }
    Assign(static_cast<int>(header.tiles), static_cast<int>(header.cells), header.unit, std::move(directory), std::move(samples));
    return true;
}

void CoastMap::Assign(int tiles, int cells, double unit, std::vector<int32_t> directory, std::vector<int8_t> samples) {
    tiles_ = tiles;
    cells_ = cells;
    unit_ = unit;
    directory_ = std::move(directory);
    samples_ = std::move(samples);
}

double CoastMap::Sample(const astro::Vec3d& direction) const {
    if (Empty()) {
        return 0.0;
    }
    const FacePoint p = DirectionToFace(direction);
    const int total = tiles_ * cells_;
    const double gx = std::clamp(0.5 * (p.u + 1.0), 0.0, 1.0) * total;
    const double gy = std::clamp(0.5 * (p.v + 1.0), 0.0, 1.0) * total;
    const int ix = std::min(static_cast<int>(gx), total - 1);
    const int iy = std::min(static_cast<int>(gy), total - 1);
    const int32_t tile = directory_[(static_cast<size_t>(p.face) * tiles_ + static_cast<size_t>(iy / cells_)) * tiles_ + static_cast<size_t>(ix / cells_)];
    if (tile < 0) {
        return tile == -1 ? Limit() : -Limit();
    }
    const int row = cells_ + 1;
    const int8_t* at = samples_.data() + static_cast<size_t>(tile) * row * row + static_cast<size_t>(iy % cells_) * row + ix % cells_;
    const double tx = gx - ix;
    const double ty = gy - iy;
    const double bottom = at[0] + (at[1] - at[0]) * tx;
    const double top = at[row] + (at[row + 1] - at[row]) * tx;
    return (bottom + (top - bottom) * ty) * unit_;
}

}  // namespace terrain
