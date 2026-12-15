#include "Terrain/CoastMap.h"

#include "Terrain/MappedFile.h"

#include <algorithm>
#include <cstring>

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

bool Fail(std::string* error, const std::string& message) {
    if (error) {
        *error = message;
    }
    return false;
}

}  // namespace

struct CoastMap::Owned {
    std::vector<int32_t> directory;
    std::vector<int8_t> samples;
    std::vector<float> lakes;
    std::vector<float> palettes;
    std::vector<uint8_t> indices;
};

bool CoastMap::Load(const std::string& path, std::string* error) {
    auto file = std::make_shared<MappedFile>();
    CoastHeader header{};
    if (!file->Open(path) || file->Size() < sizeof(header)) {
        return Fail(error, "no usable coast map at " + path);
    }
    std::memcpy(&header, file->Data(), sizeof(header));
    if (std::memcmp(header.magic, "PSCO", 4) != 0 || (header.version != 1 && header.version != 2) || header.tiles == 0 || header.tiles > 4096 ||
        header.cells == 0 || header.cells > 1024) {
        return Fail(error, "no usable coast map at " + path);
    }
    const uint8_t* bytes = static_cast<const uint8_t*>(file->Data());
    const uint64_t size = file->Size();
    uint64_t at = sizeof(header);
    auto fits = [&](uint64_t more) { return more <= size && at <= size - more; };
    const uint64_t entries = static_cast<uint64_t>(kFaceCount) * header.tiles * header.tiles;
    const uint64_t tileSize = static_cast<uint64_t>(header.cells + 1) * (header.cells + 1);
    if (!fits(entries * sizeof(int32_t))) {
        return Fail(error, path + " is damaged or cut short");
    }
    const int32_t* directory = reinterpret_cast<const int32_t*>(bytes + at);  // 4-byte aligned: right after the header
    at += entries * sizeof(int32_t);
    const float* lakes = nullptr;
    uint32_t lakeCount = 0;
    uint64_t stride = tileSize;  // version 1: the steps alone
    if (header.version == 2) {
        if (!fits(sizeof(lakeCount))) {
            return Fail(error, path + " is damaged or cut short");
        }
        std::memcpy(&lakeCount, bytes + at, sizeof(lakeCount));
        at += sizeof(lakeCount);
        if (lakeCount > (1u << 20) || !fits(lakeCount * uint64_t{sizeof(float)})) {
            return Fail(error, path + " is damaged or cut short");
        }
        lakes = reinterpret_cast<const float*>(bytes + at);
        at += lakeCount * uint64_t{sizeof(float)};
        stride = 4 * sizeof(float) + 2 * tileSize;  // levels, steps, which level per node
    }
    const uint64_t count = header.count;
    if (count > entries || !fits(count * stride)) {
        return Fail(error, path + " is damaged or cut short");
    }
    const int64_t lowest = header.version == 2 ? -2 - static_cast<int64_t>(lakeCount) : -2;
    for (uint64_t k = 0; k < entries; ++k) {
        if (directory[k] < lowest || directory[k] >= static_cast<int64_t>(count)) {
            return Fail(error, path + " is damaged or cut short");
        }
    }
    tiles_ = static_cast<int>(header.tiles);
    cells_ = static_cast<int>(header.cells);
    unit_ = header.unit;
    directory_ = directory;
    lakes_ = lakes;
    lakeCount_ = lakeCount;
    const uint8_t* records = bytes + at;
    if (header.version == 2) {
        palettes_ = {records, static_cast<size_t>(stride)};
        samples_ = {records + 4 * sizeof(float), static_cast<size_t>(stride)};
        indices_ = {records + 4 * sizeof(float) + tileSize, static_cast<size_t>(stride)};
    } else {
        palettes_ = {};
        samples_ = {records, static_cast<size_t>(stride)};
        indices_ = {};
    }
    keep_ = std::move(file);
    levels_.reset();
    return true;
}

// What is assigned is never changed afterwards: copies of the map share it.
void CoastMap::Assign(int tiles, int cells, double unit, std::vector<int32_t> directory, std::vector<int8_t> samples) {
    auto owned = std::make_shared<Owned>();
    owned->directory = std::move(directory);
    owned->samples = std::move(samples);
    tiles_ = tiles;
    cells_ = cells;
    unit_ = unit;
    directory_ = owned->directory.data();
    samples_ = {reinterpret_cast<const uint8_t*>(owned->samples.data()), static_cast<size_t>(cells + 1) * (cells + 1)};
    lakes_ = nullptr;
    lakeCount_ = 0;
    palettes_ = {};
    indices_ = {};
    keep_ = std::move(owned);
    levels_.reset();
}

void CoastMap::AssignLevels(std::vector<float> lakes, std::vector<float> palettes, std::vector<uint8_t> indices) {
    auto owned = std::make_shared<Owned>();
    owned->lakes = std::move(lakes);
    owned->palettes = std::move(palettes);
    owned->indices = std::move(indices);
    lakes_ = owned->lakes.empty() ? nullptr : owned->lakes.data();
    lakeCount_ = owned->lakes.size();
    palettes_ = owned->palettes.empty() ? View{} : View{reinterpret_cast<const uint8_t*>(owned->palettes.data()), 4 * sizeof(float)};
    indices_ = owned->indices.empty() ? View{} : View{owned->indices.data(), static_cast<size_t>(cells_ + 1) * (cells_ + 1)};
    levels_ = std::move(owned);
}

double CoastMap::Sample(const astro::Vec3d& direction, double* outLevel) const {
    if (outLevel) {
        *outLevel = 0.0;
    }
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
        if (tile <= -3 && outLevel && static_cast<size_t>(-3 - tile) < lakeCount_) {
            *outLevel = lakes_[static_cast<size_t>(-3 - tile)];
        }
        return tile == -1 ? Limit() : -Limit();
    }
    const int row = cells_ + 1;
    const size_t local = static_cast<size_t>(iy % cells_) * row + ix % cells_;
    const int8_t* at = reinterpret_cast<const int8_t*>(samples_.Tile(static_cast<size_t>(tile))) + local;
    const double tx = gx - ix;
    const double ty = gy - iy;
    const double bottom = at[0] + (at[1] - at[0]) * tx;
    const double top = at[row] + (at[row + 1] - at[row]) * tx;
    if (outLevel && indices_.base && palettes_.base) {
        // The water of the corner nearest to it (or deepest in it).
        const size_t corners[4] = {0, 1, static_cast<size_t>(row), static_cast<size_t>(row) + 1};
        size_t best = 0;
        for (size_t c = 1; c < 4; ++c) {
            if (at[corners[c]] < at[corners[best]]) {
                best = c;
            }
        }
        const uint8_t index = indices_.Tile(static_cast<size_t>(tile))[local + corners[best]] & 3u;
        float level = 0.0f;
        std::memcpy(&level, palettes_.Tile(static_cast<size_t>(tile)) + index * sizeof(float), sizeof(level));
        *outLevel = level;
    }
    return (bottom + (top - bottom) * ty) * unit_;
}

}  // namespace terrain
