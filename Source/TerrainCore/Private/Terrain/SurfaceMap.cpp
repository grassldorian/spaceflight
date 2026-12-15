#include "Terrain/SurfaceMap.h"

#include "Terrain/MappedFile.h"

#include <algorithm>
#include <cstring>

namespace terrain {

namespace {

struct SurfaceHeader {
    char magic[4];
    uint32_t version;
    uint32_t size;
};
static_assert(sizeof(SurfaceHeader) == 12);

bool Fail(std::string* error, const std::string& message) {
    if (error) {
        *error = message;
    }
    return false;
}

}  // namespace

bool SurfaceMap::Load(const std::string& path, std::string* error) {
    auto file = std::make_shared<MappedFile>();
    SurfaceHeader header{};
    if (!file->Open(path) || file->Size() < sizeof(header)) {
        return Fail(error, "no usable surface map at " + path);
    }
    std::memcpy(&header, file->Data(), sizeof(header));
    if (std::memcmp(header.magic, "PSSU", 4) != 0 || header.version != 1 || header.size == 0 || header.size > 16384) {
        return Fail(error, "no usable surface map at " + path);
    }
    const uint64_t bytes = uint64_t{kFaceCount} * header.size * header.size * 4;
    if (file->Size() < sizeof(header) + bytes) {
        return Fail(error, path + " is damaged or cut short");
    }
    size_ = static_cast<int>(header.size);
    samples_ = static_cast<const uint8_t*>(file->Data()) + sizeof(header);
    keep_ = file;
    return true;
}

void SurfaceMap::Assign(int size, std::vector<uint8_t> samples) {
    if (size <= 0 || samples.size() < size_t{kFaceCount} * size * size * 4) {
        *this = SurfaceMap();
        return;
    }
    auto owned = std::make_shared<std::vector<uint8_t>>(std::move(samples));
    size_ = size;
    samples_ = owned->data();
    keep_ = owned;
}

Surface SurfaceMap::Sample(const astro::Vec3d& direction) const {
    if (Empty()) {
        return {};
    }
    const FacePoint p = DirectionToFace(direction);
    const double last = size_ - 1.0;
    const double gx = std::clamp(0.5 * (p.u + 1.0) * size_ - 0.5, 0.0, last);
    const double gy = std::clamp(0.5 * (p.v + 1.0) * size_ - 0.5, 0.0, last);
    const int ix = std::min(static_cast<int>(gx), size_ - 2 < 0 ? 0 : size_ - 2);
    const int iy = std::min(static_cast<int>(gy), size_ - 2 < 0 ? 0 : size_ - 2);
    const double tx = size_ > 1 ? gx - ix : 0.0, ty = size_ > 1 ? gy - iy : 0.0;
    const int nx = size_ > 1 ? 1 : 0;
    const size_t row = static_cast<size_t>(size_) * 4;
    const uint8_t* at = samples_ + (static_cast<size_t>(p.face) * size_ + static_cast<size_t>(iy)) * row + static_cast<size_t>(ix) * 4;
    const uint8_t* up = size_ > 1 ? at + row : at;
    double value[4];
    for (int k = 0; k < 4; ++k) {
        const double bottom = at[k] + (at[4 * nx + k] - at[k]) * tx;
        const double top = up[k] + (up[4 * nx + k] - up[k]) * tx;
        value[k] = (bottom + (top - bottom) * ty) / 255.0;
    }
    Surface s;
    s.trees = value[0];
    s.warmth = -20.0 + 50.0 * value[1];
    s.moist = 2.0 * value[2];
    s.sand = value[3];
    return s;
}

}  // namespace terrain
