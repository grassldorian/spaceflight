#include "Terrain/HeightMap.h"

#include "Terrain/MappedFile.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>

namespace terrain {

namespace {

bool Fail(std::string* error, const std::string& message) {
    if (error) {
        *error = message;
    }
    return false;
}

// Finds "key": <number> after position start; returns false if missing.
bool FindNumber(const std::string& text, const std::string& key, size_t start, size_t end, double& out) {
    const std::string quoted = "\"" + key + "\"";
    const size_t at = text.find(quoted, start);
    if (at == std::string::npos || at >= end) {
        return false;
    }
    const size_t colon = text.find(':', at + quoted.size());
    if (colon == std::string::npos) {
        return false;
    }
    out = std::strtod(text.c_str() + colon + 1, nullptr);
    return true;
}

bool FindString(const std::string& text, const std::string& key, size_t start, size_t end, std::string& out) {
    const std::string quoted = "\"" + key + "\"";
    const size_t at = text.find(quoted, start);
    if (at == std::string::npos || at >= end) {
        return false;
    }
    const size_t open = text.find('"', text.find(':', at + quoted.size()) + 1);
    const size_t close = text.find('"', open + 1);
    if (open == std::string::npos || close == std::string::npos) {
        return false;
    }
    out = text.substr(open + 1, close - open - 1);
    return true;
}

double CatmullRom(double p0, double p1, double p2, double p3, double t) {
    return p1 + 0.5 * t * (p2 - p0 + t * (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3 + t * (3.0 * (p1 - p2) + p3 - p0)));
}

}  // namespace

bool ReadTerrainInfo(const std::string& path, TerrainInfo& out, std::string* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return Fail(error, "cannot open " + path);
    }
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const size_t probesAt = std::min(text.find("\"probes\""), text.size());
    double resolution = 0.0;
    if (!FindNumber(text, "resolution", 0, probesAt, resolution) || resolution < 2.0) {
        return Fail(error, "no resolution in " + path);
    }
    out = TerrainInfo{};
    out.resolution = static_cast<int>(resolution);
    FindNumber(text, "heightScale", 0, probesAt, out.heightScale);
    FindNumber(text, "heightOffset", 0, probesAt, out.heightOffset);
    FindNumber(text, "minHeight", 0, probesAt, out.minHeight);
    FindNumber(text, "maxHeight", 0, probesAt, out.maxHeight);
    size_t at = probesAt;
    while (at < text.size()) {
        const size_t open = text.find('{', at);
        if (open == std::string::npos) {
            break;
        }
        const size_t close = text.find('}', open);
        if (close == std::string::npos) {
            break;
        }
        TerrainProbe probe;
        if (FindString(text, "name", open, close, probe.name) && FindNumber(text, "latitude", open, close, probe.latitude) &&
            FindNumber(text, "longitude", open, close, probe.longitude) && FindNumber(text, "height", open, close, probe.height)) {
            out.probes.push_back(probe);
        }
        at = close + 1;
    }
    return true;
}

bool HeightMap::Load(const std::string& heightsPath, const TerrainInfo& info, std::string* error) {
    auto file = std::make_shared<MappedFile>();
    if (!file->Open(heightsPath, error)) {
        return false;
    }
    const size_t count = static_cast<size_t>(kFaceCount) * static_cast<size_t>(info.resolution) * static_cast<size_t>(info.resolution);
    if (file->Size() < count * sizeof(int16_t)) {
        return Fail(error, heightsPath + " is shorter than 6 faces of the stated resolution");
    }
    samples_ = static_cast<const int16_t*>(file->Data());
    keep_ = std::move(file);
    resolution_ = info.resolution;
    scale_ = info.heightScale;
    offset_ = info.heightOffset;
    FindRange(count);
    return true;
}

void HeightMap::Assign(std::vector<int16_t> samples, int resolution, double scale, double offset) {
    auto owned = std::make_shared<std::vector<int16_t>>(std::move(samples));
    samples_ = owned->data();
    const size_t count = owned->size();
    keep_ = std::move(owned);
    resolution_ = resolution;
    scale_ = scale;
    offset_ = offset;
    FindRange(count);
}

void HeightMap::FindRange(size_t count) {
    int16_t lo = 0, hi = 0;
    if (count > 0) {
        lo = hi = samples_[0];
        for (size_t k = 1; k < count; ++k) {
            lo = std::min(lo, samples_[k]);
            hi = std::max(hi, samples_[k]);
        }
    }
    minHeight_ = count == 0 ? 0.0 : lo * scale_ + offset_;
    maxHeight_ = count == 0 ? 0.0 : hi * scale_ + offset_;
}

double HeightMap::At(int face, int i, int j) const {
    i = std::clamp(i, 0, resolution_ - 1);
    j = std::clamp(j, 0, resolution_ - 1);
    const size_t index = (static_cast<size_t>(face) * resolution_ + static_cast<size_t>(j)) * resolution_ + static_cast<size_t>(i);
    return samples_[index];
}

double HeightMap::Sample(const astro::Vec3d& direction) const {
    return Sample(DirectionToFace(direction));
}

double HeightMap::Sample(const FacePoint& p) const {
    if (resolution_ == 0) {
        return 0.0;
    }
    const double gx = std::clamp(0.5 * (p.u + 1.0), 0.0, 1.0) * (resolution_ - 1);
    const double gy = std::clamp(0.5 * (p.v + 1.0), 0.0, 1.0) * (resolution_ - 1);
    const int ix = std::min(static_cast<int>(gx), resolution_ - 2);
    const int iy = std::min(static_cast<int>(gy), resolution_ - 2);
    const double tx = gx - ix;
    const double ty = gy - iy;
    double rows[4];
    for (int k = 0; k < 4; ++k) {
        const int j = iy - 1 + k;
        rows[k] = CatmullRom(At(p.face, ix - 1, j), At(p.face, ix, j), At(p.face, ix + 1, j), At(p.face, ix + 2, j), tx);
    }
    return CatmullRom(rows[0], rows[1], rows[2], rows[3], ty) * scale_ + offset_;
}

}  // namespace terrain
