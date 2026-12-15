#include "Terrain/Quadtree.h"

#include <algorithm>
#include <cmath>

namespace terrain {

namespace {

constexpr double kHalfPi = 1.57079632679489661923;

// How much finer than the height data a chunk is: 1 up to half the data's spacing, 0 from twice that.
double NearWeight(double dataSpacing, double feature) {
    return dataSpacing > 0.0 ? std::clamp((2.0 * dataSpacing - feature) / (1.5 * dataSpacing), 0.0, 1.0) : 1.0;
}

// A little brightness variation at the scale of a chunk's vertices (0.5: none). On the ground only:
// on coarse chunks the noise would show as blotches from orbit.
double BrightnessVariation(const astro::Vec3d& p, double feature) {
    const double strength = 0.35 * std::clamp((300.0 - feature) / 250.0, 0.0, 1.0);
    if (strength <= 0.0) {
        return 0.5;
    }
    FractalSettings shade;
    shade.wavelength = feature * 6.0;
    shade.amplitude = 1.0;
    shade.octaves = 3;
    shade.seed = 29;
    return std::clamp(0.5 + strength * FractalNoise(p, shade, 0.0), 0.0, 1.0);
}

astro::Vec3d SurfaceNormal(const astro::Vec3d& du, const astro::Vec3d& dv, const astro::Vec3d& p) {
    const astro::Vec3d n = astro::Cross(du, dv).Normalized();
    return astro::Dot(n, p) < 0.0 ? -n : n;
}

}  // namespace

uint32_t CoarserNeighbours(const ChunkKey& key, const std::function<bool(const ChunkKey&)>& displayed) {
    if (key.level == 0) {
        return 0;
    }
    const int cells = 1 << key.level;
    const double size = 2.0 / cells;
    // Coarser by one level as a rule; a few more while finer ones are still being built.
    const auto coarser = [&](int dx, int dy) {
        ChunkKey neighbour{key.face, key.level, key.x + dx, key.y + dy};
        if (neighbour.x < 0 || neighbour.y < 0 || neighbour.x >= cells || neighbour.y >= cells) {
            // On the next face: where a point just past the edge falls.
            const FacePoint p = DirectionToFace(FaceToDirection(key.face, -1.0 + (neighbour.x + 0.5) * size, -1.0 + (neighbour.y + 0.5) * size));
            neighbour.face = p.face;
            neighbour.x = std::clamp(static_cast<int>((p.u + 1.0) / size), 0, cells - 1);
            neighbour.y = std::clamp(static_cast<int>((p.v + 1.0) / size), 0, cells - 1);
        }
        const ChunkKey own = key.Parent();
        for (int up = 0; up < 4 && neighbour.level > 0; ++up) {
            neighbour = neighbour.Parent();
            if (up == 0 && neighbour == own) {
                return false;  // a sibling: their parent isn't on display while this chunk is
            }
            if (displayed(neighbour)) {
                return true;
            }
        }
        return false;
    };
    const bool left = coarser(-1, 0), right = coarser(1, 0), bottom = coarser(0, -1), top = coarser(0, 1);
    uint32_t bits = (left ? 1u : 0u) | (right ? 2u : 0u) | (bottom ? 4u : 0u) | (top ? 8u : 0u);
    bits |= left || bottom || coarser(-1, -1) ? 16u : 0u;
    bits |= right || bottom || coarser(1, -1) ? 32u : 0u;
    bits |= left || top || coarser(-1, 1) ? 64u : 0u;
    bits |= right || top || coarser(1, 1) ? 128u : 0u;
    return bits;
}

double ChunkVertexSpacing(const ChunkKey& key, double radius) {
    return kHalfPi * radius / static_cast<double>(1 << key.level) / kChunkQuads;
}

int MaxUsefulLevel(double radius, double finestFeature) {
    const double cells = kHalfPi * radius / (kChunkQuads * std::max(finestFeature, 0.01));
    return std::clamp(static_cast<int>(std::ceil(std::log2(std::max(cells, 1.0)))), 0, 24);
}

ChunkBounds ComputeChunkBounds(const ChunkKey& key, double radius, double minHeight, double maxHeight) {
    ChunkBounds b;
    b.size = 2.0 / static_cast<double>(1 << key.level);
    b.u0 = -1.0 + key.x * b.size;
    b.v0 = -1.0 + key.y * b.size;
    const astro::Vec3d centreDir = FaceToDirection(key.face, b.u0 + 0.5 * b.size, b.v0 + 0.5 * b.size);
    b.centre = centreDir * (radius + 0.5 * (minHeight + maxHeight));
    double r = 0.0;
    for (int j = 0; j <= 2; ++j) {
        for (int i = 0; i <= 2; ++i) {
            const astro::Vec3d d = FaceToDirection(key.face, b.u0 + 0.5 * i * b.size, b.v0 + 0.5 * j * b.size);
            r = std::max(r, astro::Distance(d * (radius + minHeight), b.centre));
            r = std::max(r, astro::Distance(d * (radius + maxHeight), b.centre));
        }
    }
    b.radius = r;
    const astro::Vec3d a = FaceToDirection(key.face, b.u0, b.v0 + 0.5 * b.size);
    const astro::Vec3d c = FaceToDirection(key.face, b.u0 + b.size, b.v0 + 0.5 * b.size);
    b.edgeLength = astro::AngleBetween(a, c) * radius;
    return b;
}

void EstimateChunkRange(const TerrainModel& terrain, const ChunkKey& key, double& minHeight, double& maxHeight) {
    const double size = 2.0 / static_cast<double>(1 << key.level);
    const double u0 = -1.0 + key.x * size;
    const double v0 = -1.0 + key.y * size;
    const double feature = ChunkVertexSpacing(key, terrain.Radius());
    minHeight = 1e30;
    maxHeight = -1e30;
    for (int j = 0; j <= 2; ++j) {
        for (int i = 0; i <= 2; ++i) {
            const double h = terrain.SurfaceHeight(FaceToDirection(key.face, u0 + 0.5 * i * size, v0 + 0.5 * j * size), feature);
            minHeight = std::min(minHeight, h);
            maxHeight = std::max(maxHeight, h);
        }
    }
    // Relief between the samples.
    const double margin = 0.1 * feature * kChunkQuads + 0.25 * (maxHeight - minHeight);
    minHeight -= margin;
    maxHeight += margin;
}

void SelectChunks(const TerrainModel& terrain, const astro::Vec3d& camera, const LodSettings& lod, std::vector<ChunkKey>& out,
                  const ChunkRangeLookup& lookup) {
    out.clear();
    const double radius = terrain.Radius();
    const double minH = terrain.MinSurfaceHeight();
    const double maxH = terrain.MaxSurfaceHeight();
    // Farthest visible distance to a point at the highest terrain, past the horizon of the lowest.
    const double low = radius + minH;
    const double cameraDistance = camera.Length();
    const double horizon = cameraDistance > low ? std::sqrt(cameraDistance * cameraDistance - low * low) : 0.0;
    const double visible = horizon + std::sqrt(std::max((radius + maxH) * (radius + maxH) - low * low, 0.0));

    // An inherited range is only a guess: a chunk whose range is that many levels
    // away from a known one doesn't split further yet. Refinement then advances a
    // couple of levels per round of builds instead of exploding: with the whole
    // body's height range, every tiny chunk within kilometres would split.
    constexpr int kMaxGuessedLevels = 2;
    struct Item {
        ChunkKey key;
        double lo, hi;  // inherited height range
        int guessed;    // levels since the range was last known
    };
    std::vector<Item> stack;
    for (int face = 0; face < kFaceCount; ++face) {
        stack.push_back({{face, 0, 0, 0}, minH, maxH, 0});
    }
    while (!stack.empty()) {
        const Item item = stack.back();
        stack.pop_back();
        double lo = item.lo, hi = item.hi;
        int guessed = item.guessed;
        if (lookup) {
            double knownLo = 0.0, knownHi = 0.0;
            if (lookup(item.key, knownLo, knownHi)) {
                lo = knownLo;
                hi = knownHi;
                guessed = 0;
            }
        } else if (item.key.level > 0) {
            EstimateChunkRange(terrain, item.key, lo, hi);
            guessed = 0;
        }
        const ChunkBounds b = ComputeChunkBounds(item.key, radius, lo, hi);
        const double distance = std::max(0.0, astro::Distance(camera, b.centre) - b.radius);
        const bool beyondHorizon = cameraDistance > low && distance > visible;
        const bool tooFlat = item.key.level < lod.minLevel && cameraDistance < lod.minLevelReach;
        if (item.key.level < lod.maxLevel && guessed < kMaxGuessedLevels && !beyondHorizon &&
            (tooFlat || distance < lod.splitFactor * b.edgeLength)) {
            // Children inherit this range, widened a little for finer detail.
            const double margin = 0.02 * b.edgeLength;
            for (int child = 3; child >= 0; --child) {
                stack.push_back({item.key.Child(child), lo - margin, hi + margin, guessed + 1});
            }
        } else {
            out.push_back(item.key);
        }
    }
}

astro::Vec3d DetailOrigin(const astro::Vec3d& chunkOrigin) {
    return {std::round(chunkOrigin.x / kDetailPeriod) * kDetailPeriod, std::round(chunkOrigin.y / kDetailPeriod) * kDetailPeriod,
            std::round(chunkOrigin.z / kDetailPeriod) * kDetailPeriod};
}

void BuildChunkMesh(const TerrainModel& terrain, const ChunkKey& key, ChunkMesh& out) {
    constexpr int N = kChunkQuads;
    constexpr int G = N + 3;  // with a one-vertex border for normals
    const double radius = terrain.Radius();
    const double size = 2.0 / static_cast<double>(1 << key.level);
    const double u0 = -1.0 + key.x * size;
    const double v0 = -1.0 + key.y * size;
    const double feature = ChunkVertexSpacing(key, radius);

    std::vector<astro::Vec3d> points(static_cast<size_t>(G) * G);
    std::vector<double> rawHeights(static_cast<size_t>(G) * G);
    std::vector<double> shores(static_cast<size_t>(G) * G, 0.0);
    std::vector<GullyDetail> gullies(static_cast<size_t>(G) * G);
    double lo = 1e30, hi = -1e30;
    for (int j = 0; j < G; ++j) {
        for (int i = 0; i < G; ++i) {
            const double u = u0 + (i - 1) * size / N;
            const double v = v0 + (j - 1) * size / N;
            const astro::Vec3d d = FaceToDirection(key.face, u, v);
            double level = 0.0;
            const double h = terrain.HasOcean() ? terrain.HeightAndShore(d, feature, shores[static_cast<size_t>(j) * G + i], &level,
                                                                         &gullies[static_cast<size_t>(j) * G + i])
                                                : terrain.Height(d, feature);
            rawHeights[static_cast<size_t>(j) * G + i] = h;
            const double surface = terrain.HasOcean() ? std::max(h, level) : h;
            if (i > 0 && j > 0 && i < G - 1 && j < G - 1) {
                lo = std::min(lo, surface);
                hi = std::max(hi, surface);
            }
            points[static_cast<size_t>(j) * G + i] = d * (radius + surface);
        }
    }
    out.origin = FaceToDirection(key.face, u0 + 0.5 * size, v0 + 0.5 * size) * radius;
    const int surfaceCount = (N + 1) * (N + 1);
    const int skirtCount = 4 * N;
    const size_t total = static_cast<size_t>(surfaceCount + skirtCount);
    out.positions.assign(total * 3, 0.0f);
    out.normals.assign(total * 3, 0.0f);
    out.uvs.assign(total * 2, 0.0f);
    out.heights.assign(total, 0.0f);
    out.colors.assign(total * 4, 0);
    out.parentNormals.assign(total * 3, 0.0f);
    out.gullies.assign(total * 4, 0.0f);
    out.vertexSpacing = feature;
    out.indices.clear();
    out.surfaceVertexCount = surfaceCount;
    out.minHeight = lo;
    out.maxHeight = hi;

    auto setVertex = [&](int index, const astro::Vec3d& p, const astro::Vec3d& n, double u, double v, double h) {
        const astro::Vec3d rel = p - out.origin;
        out.positions[index * 3 + 0] = static_cast<float>(rel.x);
        out.positions[index * 3 + 1] = static_cast<float>(rel.y);
        out.positions[index * 3 + 2] = static_cast<float>(rel.z);
        out.normals[index * 3 + 0] = static_cast<float>(n.x);
        out.normals[index * 3 + 1] = static_cast<float>(n.y);
        out.normals[index * 3 + 2] = static_cast<float>(n.z);
        out.uvs[index * 2 + 0] = static_cast<float>(FaceTextureU(u));
        out.uvs[index * 2 + 1] = static_cast<float>(FaceTextureV(v));
        out.heights[index] = static_cast<float>(h);
    };
    out.nearWeight = NearWeight(terrain.DataSpacing(), feature);
    out.parentNearWeight = key.level > 0 ? NearWeight(terrain.DataSpacing(), 2.0 * feature) : out.nearWeight;
    // The parent's grid over this chunk: every other vertex, at twice the feature size, with a border
    // of one for its normals. What a coarser neighbour has along a shared side is the same numbers.
    constexpr int H = N / 2 + 1;  // the parent's vertices along this chunk
    std::vector<astro::Vec3d> parentNormal(static_cast<size_t>(H) * H);
    std::vector<double> parentShade(static_cast<size_t>(H) * H, 0.5);
    if (key.level > 0) {
        constexpr int B = H + 2;
        std::vector<astro::Vec3d> coarse(static_cast<size_t>(B) * B);
        for (int j = 0; j < B; ++j) {
            for (int i = 0; i < B; ++i) {
                const astro::Vec3d d = FaceToDirection(key.face, u0 + 2.0 * (i - 1) * size / N, v0 + 2.0 * (j - 1) * size / N);
                coarse[static_cast<size_t>(j) * B + i] = d * (radius + terrain.SurfaceHeight(d, 2.0 * feature));
            }
        }
        for (int j = 0; j < H; ++j) {
            for (int i = 0; i < H; ++i) {
                const size_t c = static_cast<size_t>(j + 1) * B + (i + 1);
                parentNormal[static_cast<size_t>(j) * H + i] = SurfaceNormal(coarse[c + 1] - coarse[c - 1], coarse[c + B] - coarse[c - B], coarse[c]);
                parentShade[static_cast<size_t>(j) * H + i] = BrightnessVariation(coarse[c], 2.0 * feature);
            }
        }
    }
    // Between the parent's vertices: the middle of an edge, or of the diagonal its quads are cut along.
    const auto ofParent = [&](const auto& values, int i, int j) {
        const size_t a = static_cast<size_t>(j / 2) * H + i / 2, b = static_cast<size_t>((j + 1) / 2) * H + (i + 1) / 2;
        return (values[a] + values[b]) * 0.5;
    };
    // Fine chunks draw the waterline themselves (R crosses one half at the shore, over a width
    // of six vertices or 120 m); coarser ones leave it to the colour map. A says which.
    const double shoreWidth = std::max(6.0 * feature, 120.0);
    out.shoreWidth = shoreWidth;
    const double coastWeight = std::clamp((700.0 - feature) / 400.0, 0.0, 1.0);
    const bool lakes = terrain.HasLakes();
    auto setColor = [&](int index, const astro::Vec3d& p, double h, double shore) {
        const double water = terrain.HasOcean() ? std::clamp(0.5 - shore / shoreWidth, 0.0, 1.0) : 0.0;
        // Without lakes of its own, high ground keeps the colour map's lakes: the model's only water is the sea.
        const double ownShore = coastWeight * (lakes ? 1.0 : std::clamp((50.0 - h) / 15.0, 0.0, 1.0));
        out.colors[index * 4 + 0] = static_cast<uint8_t>(std::lround(water * 255.0));
        out.colors[index * 4 + 2] = static_cast<uint8_t>(std::lround(BrightnessVariation(p, feature) * 255.0));
        out.colors[index * 4 + 3] = static_cast<uint8_t>(std::lround(ownShore * 255.0));
    };
    std::vector<astro::Vec3d> normals(static_cast<size_t>(surfaceCount));
    for (int j = 0; j <= N; ++j) {
        for (int i = 0; i <= N; ++i) {
            const size_t g = static_cast<size_t>(j + 1) * G + (i + 1);
            const astro::Vec3d n = SurfaceNormal(points[g + 1] - points[g - 1], points[g + G] - points[g - G], points[g]);
            const int index = j * (N + 1) + i;
            normals[static_cast<size_t>(index)] = n;
            setVertex(index, points[g], n, u0 + i * size / N, v0 + j * size / N, rawHeights[g]);
            setColor(index, points[g], rawHeights[g], shores[g]);
            const astro::Vec3d coarser = key.level > 0 ? ofParent(parentNormal, i, j).Normalized() : n;
            out.colors[index * 4 + 1] = key.level > 0 ? static_cast<uint8_t>(std::lround(ofParent(parentShade, i, j) * 255.0)) : out.colors[index * 4 + 2];
            out.parentNormals[index * 3 + 0] = static_cast<float>(coarser.x);
            out.parentNormals[index * 3 + 1] = static_cast<float>(coarser.y);
            out.parentNormals[index * 3 + 2] = static_cast<float>(coarser.z);
            out.gullies[index * 4 + 0] = static_cast<float>(gullies[g].along.x);
            out.gullies[index * 4 + 1] = static_cast<float>(gullies[g].along.y);
            out.gullies[index * 4 + 2] = static_cast<float>(gullies[g].along.z);
            out.gullies[index * 4 + 3] = static_cast<float>(gullies[g].strength);
        }
    }
    for (int j = 0; j < N; ++j) {
        for (int i = 0; i < N; ++i) {
            const uint32_t p00 = static_cast<uint32_t>(j * (N + 1) + i);
            const uint32_t p10 = p00 + 1;
            const uint32_t p01 = p00 + static_cast<uint32_t>(N + 1);
            const uint32_t p11 = p01 + 1;
            out.indices.insert(out.indices.end(), {p00, p10, p11, p00, p11, p01});
        }
    }

    // Skirt: the edge loop again, hanging down by two vertex spacings plus the local relief.
    std::vector<int> loop;
    for (int i = 0; i < N; ++i) loop.push_back(i);                          // bottom, left to right
    for (int j = 0; j < N; ++j) loop.push_back(j * (N + 1) + N);            // right, upwards
    for (int i = N; i > 0; --i) loop.push_back(N * (N + 1) + i);            // top, right to left
    for (int j = N; j > 0; --j) loop.push_back(j * (N + 1));                // left, downwards
    const double drop = 2.0 * feature + 0.002 * feature * N;
    for (int k = 0; k < skirtCount; ++k) {
        const int edge = loop[static_cast<size_t>(k)];
        const astro::Vec3d p = astro::Vec3d(out.positions[edge * 3], out.positions[edge * 3 + 1], out.positions[edge * 3 + 2]) + out.origin;
        const astro::Vec3d down = p.Normalized() * drop;
        const int index = surfaceCount + k;
        const double u = static_cast<double>(out.uvs[edge * 2]) * 2.0 - 1.0;
        const double v = 1.0 - static_cast<double>(out.uvs[edge * 2 + 1]) * 2.0;
        setVertex(index, p - down, normals[static_cast<size_t>(edge)], u, v, out.heights[edge]);
        for (int c = 0; c < 4; ++c) {
            out.colors[index * 4 + c] = out.colors[edge * 4 + c];
            out.gullies[index * 4 + c] = out.gullies[edge * 4 + c];
        }
        for (int c = 0; c < 3; ++c) {
            out.parentNormals[index * 3 + c] = out.parentNormals[edge * 3 + c];
        }
    }
    for (int k = 0; k < skirtCount; ++k) {
        const uint32_t a = static_cast<uint32_t>(loop[static_cast<size_t>(k)]);
        const uint32_t b = static_cast<uint32_t>(loop[static_cast<size_t>((k + 1) % skirtCount)]);
        const uint32_t sa = static_cast<uint32_t>(surfaceCount + k);
        const uint32_t sb = static_cast<uint32_t>(surfaceCount + (k + 1) % skirtCount);
        // The loop runs counter-clockwise seen from outside, so (a, sa, sb) faces outwards.
        out.indices.insert(out.indices.end(), {a, sa, sb, a, sb, b});
    }
}

}  // namespace terrain
