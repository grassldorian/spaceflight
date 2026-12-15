#include "Terrain/Forest.h"

#include "Terrain/CubeSphere.h"
#include "Terrain/SurfaceMap.h"
#include "Terrain/Terrain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_set>

namespace terrain {

namespace {

constexpr double kTau = 6.28318530717958647692;
constexpr int kKinds = static_cast<int>(TreeKind::Count);
using Weights = std::array<double, kKinds>;

double Smooth(double a, double b, double x) {
    const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

uint64_t Mix(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

// Uniform in [0, 1) from a hash and a stream number.
double Unit(uint64_t h, int stream) {
    return static_cast<double>(Mix(h + 0x632BE59BD9B4E019ull * static_cast<uint64_t>(stream + 1)) >> 11) * (1.0 / 9007199254740992.0);
}

uint64_t CellHash(uint32_t seed, int face, int64_t i, int64_t j) {
    return Mix(Mix(Mix(static_cast<uint64_t>(seed) * 0x100000001B3ull + static_cast<uint64_t>(face)) + static_cast<uint64_t>(i)) + static_cast<uint64_t>(j));
}

// Smooth value noise on the face grid, wavelength `cells` grid cells: stands and clearings.
double Stands(uint32_t seed, int face, double i, double j, double cells) {
    const double x = i / cells, y = j / cells;
    const double fx = std::floor(x), fy = std::floor(y);
    const double tx = x - fx, ty = y - fy;
    const double sx = tx * tx * (3.0 - 2.0 * tx), sy = ty * ty * (3.0 - 2.0 * ty);
    auto at = [&](int dx, int dy) { return Unit(CellHash(seed ^ 0x5EEDu, face, static_cast<int64_t>(fx) + dx, static_cast<int64_t>(fy) + dy), 0); };
    return (at(0, 0) * (1.0 - sx) + at(1, 0) * sx) * (1.0 - sy) + (at(0, 1) * (1.0 - sx) + at(1, 1) * sx) * sy;
}

Weights Lerp(const Weights& a, const Weights& b, double t) {
    Weights w{};
    for (int k = 0; k < kKinds; ++k) {
        w[k] = a[k] + (b[k] - a[k]) * t;
    }
    return w;
}

// Which kinds grow where: by the yearly mean warmth (C) and moisture (under 0.25 desert, over 1 wet).
//                       Spruce Pine  Oak  Birch Rain Acacia Palm Bush
Weights KindWeights(double warmth, double moist) {
    static const Weights boreal{0.82, 0.03, 0.0, 0.15, 0.0, 0.0, 0.0, 0.0};
    static const Weights cool{0.42, 0.25, 0.15, 0.15, 0.0, 0.0, 0.0, 0.03};
    static const Weights mild{0.05, 0.25, 0.5, 0.12, 0.0, 0.0, 0.0, 0.08};
    static const Weights tropicWet{0.0, 0.0, 0.0, 0.0, 0.72, 0.0, 0.18, 0.1};
    static const Weights tropicDry{0.0, 0.0, 0.15, 0.0, 0.2, 0.2, 0.15, 0.3};
    static const Weights savanna{0.0, 0.0, 0.0, 0.0, 0.0, 0.55, 0.0, 0.45};
    static const Weights scrub{0.0, 0.1, 0.05, 0.0, 0.0, 0.0, 0.0, 0.85};
    const Weights tropic = moist > 0.8 ? Lerp(tropicDry, tropicWet, Smooth(0.8, 1.2, moist)) : Lerp(savanna, tropicDry, Smooth(0.35, 0.8, moist));
    Weights w = warmth < 6.0 ? Lerp(boreal, cool, Smooth(-2.0, 6.0, warmth))
              : warmth < 14.0 ? Lerp(cool, mild, Smooth(6.0, 14.0, warmth))
              : Lerp(mild, tropic, Smooth(15.0, 22.0, warmth));
    // Dry country away from the tropics: open scrub with a few pines.
    if (warmth < 18.0) {
        w = Lerp(w, scrub, Smooth(0.55, 0.25, moist));
    }
    return w;
}

TreeKind Pick(const Weights& w, double r) {
    double total = 0.0;
    for (double x : w) {
        total += x;
    }
    double at = r * total;
    for (int k = 0; k < kKinds; ++k) {
        at -= w[k];
        if (at < 0.0) {
            return static_cast<TreeKind>(k);
        }
    }
    return TreeKind::Bush;
}

}  // namespace

const char* TreeKindName(TreeKind kind) {
    static const char* const kNames[] = {"Spruce", "Pine", "Oak", "Birch", "Rainforest", "Acacia", "Palm", "Bush", "Fern", "Sapling"};
    const int k = static_cast<int>(kind);
    return k >= 0 && k < kKinds ? kNames[k] : "";
}

double TreeSpacing(TreeKind kind) {
    static const double kSpacing[] = {6.0, 8.0, 10.0, 6.5, 8.5, 16.0, 8.0, 5.0, 2.5, 3.5};  // rain forest: a closed canopy
    const int k = static_cast<int>(kind);
    return k >= 0 && k < kKinds ? kSpacing[k] : 8.0;
}

void ScatterTrees(const TerrainModel& model, const ChunkKey& key, const ForestSettings& settings, ForestTile& out) {
    out.key = key;
    out.trees.clear();
    const ChunkBounds bounds = ComputeChunkBounds(key, model.Radius(), 0.0, 0.0);
    out.up = FaceToDirection(key.face, bounds.u0 + 0.5 * bounds.size, bounds.v0 + 0.5 * bounds.size);
    out.origin = out.up * model.Radius();
    const SurfaceMap* surfaces = model.Surfaces();
    if (!surfaces || settings.density <= 0.0) {
        return;
    }
    const int cells = settings.cellsPerTile;
    const double faceCells = static_cast<double>(cells) * static_cast<double>(1 << key.level);
    const double cellMetres = bounds.edgeLength / cells;
    const int64_t i0 = static_cast<int64_t>(key.x) * cells, j0 = static_cast<int64_t>(key.y) * cells;
    const double step = std::max(1.0, 0.5 * cellMetres);
    // A plant of this kind at a spot, unless the ground there is water, its shore or bank, too steep
    // or flattened (streams: this plant's own random numbers from the cell's hash).
    auto Place = [&](const astro::Vec3d& direction, TreeKind kind, uint64_t h, int stream, const Surface& s) {
        for (const FlatSite& site : model.Settings().flatSites) {
            if (site.Distance(direction, model.Radius()) < site.blendRadius) {
                return;
            }
        }
        double shore = 0.0;
        const double height = model.HeightAndShore(direction, 2.0, shore);
        if (model.HasOcean() && shore < 4.0 + 6.0 * Unit(h, stream)) {
            return;  // water, and the beach or bank along it
        }
        // Slope: from the heights a few metres round it.
        const astro::Vec3d east = astro::Cross(std::fabs(direction.z) < 0.9 ? astro::Vec3d(0, 0, 1) : astro::Vec3d(1, 0, 0), direction).Normalized();
        const astro::Vec3d north = astro::Cross(direction, east);
        const double angle = step / model.Radius();
        const double he = model.Height((direction + east * angle).Normalized(), 2.0);
        const double hn = model.Height((direction + north * angle).Normalized(), 2.0);
        const double slope = std::hypot(he - height, hn - height) / step;
        if (slope > settings.maxSlope * (0.8 + 0.4 * Unit(h, stream + 1))) {
            return;
        }
        // Smaller towards the tree line, in the dry and on steep ground.
        const double hardship = Smooth(1.0, -5.0, s.warmth) + 0.6 * Smooth(0.5, 0.2, s.moist) + 0.5 * Smooth(0.3, 0.7, slope);
        TreeInstance tree;
        const astro::Vec3d at = direction * (model.Radius() + height) - out.origin;
        tree.x = static_cast<float>(at.x);
        tree.y = static_cast<float>(at.y);
        tree.z = static_cast<float>(at.z);
        tree.yaw = static_cast<float>(kTau * Unit(h, stream + 2));
        tree.scale = static_cast<float>((0.72 + 0.56 * Unit(h, stream + 3)) * (1.0 - 0.35 * std::min(hardship, 1.0)));
        tree.stretch = static_cast<float>(0.86 + 0.3 * Unit(h, stream + 4));
        if (kind == TreeKind::Fern) {
            tree.scale *= static_cast<float>(0.9 + 0.6 * Smooth(14.0, 24.0, s.warmth));  // tropical ferns grow large
        }
        tree.kind = kind;
        tree.variant = static_cast<uint8_t>(std::min(static_cast<int>(Unit(h, stream + 5) * kTreeVariants), kTreeVariants - 1));
        out.trees.push_back(tree);
    };
    for (int j = 0; j < cells; ++j) {
        for (int i = 0; i < cells; ++i) {
            const int64_t gi = i0 + i, gj = j0 + j;
            const uint64_t h = CellHash(settings.seed, key.face, gi, gj);
            const double fi = static_cast<double>(gi) + Unit(h, 0), fj = static_cast<double>(gj) + Unit(h, 1);
            const double u = -1.0 + 2.0 * fi / faceCells, v = -1.0 + 2.0 * fj / faceCells;
            const astro::Vec3d direction = FaceToDirection(key.face, u, v);
            const Surface s = surfaces->Sample(direction);
            if (s.trees < 0.02 || s.sand > 0.3) {
                continue;
            }
            // One chance per cell: as many trees as fill the cover with crowns of this kind, gathered
            // into stands (about 60 m and 250 m across) with clearings between.
            const double stands = 0.35 + 0.65 * Smooth(0.25, 0.7, 0.6 * Stands(settings.seed, key.face, fi, fj, 250.0 / cellMetres) +
                                                                    0.4 * Stands(settings.seed + 7u, key.face, fi, fj, 60.0 / cellMetres));
            const double cover = std::clamp(s.trees * (0.55 + 0.9 * stands) - 0.25 * (1.0 - stands) * (1.0 - s.trees), 0.0, 1.0);
            const TreeKind kind = Pick(KindWeights(s.warmth, s.moist), Unit(h, 2));
            const double crowns = std::pow(cellMetres / TreeSpacing(kind), 2.0);
            if (settings.trees && Unit(h, 3) < cover * crowns * settings.density) {
                Place(direction, kind, h, 4, s);
            }
            // Ferns under the trees: a chance of their own, at another spot in the cell; thickest in
            // the wet tropics, fewer in cool forests, none in the dry.
            const double under = std::clamp(1.3 * cover - 0.3, 0.0, 1.0) * Smooth(0.45, 0.8, s.moist) * Smooth(-3.0, 3.0, s.warmth) *
                                 (0.12 + 0.58 * Smooth(14.0, 22.0, s.warmth) * Smooth(0.8, 1.2, s.moist));
            if (settings.undergrowth && Unit(h, 10) < under * settings.density) {
                const double gi2 = static_cast<double>(gi) + Unit(h, 11), gj2 = static_cast<double>(gj) + Unit(h, 12);
                Place(FaceToDirection(key.face, -1.0 + 2.0 * gi2 / faceCells, -1.0 + 2.0 * gj2 / faceCells), TreeKind::Fern, h, 13, s);
            }
            // Young trees of the rain forest's understory, waiting for a gap in the canopy.
            const double young = std::clamp(1.3 * cover - 0.3, 0.0, 1.0) * Smooth(0.6, 1.0, s.moist) * Smooth(12.0, 20.0, s.warmth) * 0.1;
            if (settings.undergrowth && Unit(h, 19) < young * settings.density) {
                const double gi3 = static_cast<double>(gi) + Unit(h, 20), gj3 = static_cast<double>(gj) + Unit(h, 21);
                Place(FaceToDirection(key.face, -1.0 + 2.0 * gi3 / faceCells, -1.0 + 2.0 * gj3 / faceCells), TreeKind::Sapling, h, 22, s);
            }
        }
    }
}

std::vector<ChunkKey> TilesNear(const astro::Vec3d& position, double radius, double reach, const ForestSettings& settings) {
    std::vector<ChunkKey> keys;
    std::unordered_set<uint64_t> seen;
    const astro::Vec3d up = position.Normalized();
    const astro::Vec3d east = astro::Cross(std::fabs(up.z) < 0.9 ? astro::Vec3d(0, 0, 1) : astro::Vec3d(1, 0, 0), up).Normalized();
    const astro::Vec3d north = astro::Cross(up, east);
    const double tile = 0.5 * kTau * radius / 4.0 / static_cast<double>(1 << settings.tileLevel);  // a tile's side at a face's middle
    const double step = 0.4 * tile;
    const int n = static_cast<int>(std::ceil((reach + tile) / step));
    for (int b = -n; b <= n; ++b) {
        for (int a = -n; a <= n; ++a) {
            const double de = a * step, dn = b * step;
            if (de * de + dn * dn > (reach + tile) * (reach + tile)) {
                continue;
            }
            const astro::Vec3d d = (up + (east * de + north * dn) / radius).Normalized();
            const FacePoint p = DirectionToFace(d);
            const int count = 1 << settings.tileLevel;
            ChunkKey key;
            key.face = p.face;
            key.level = settings.tileLevel;
            key.x = std::clamp(static_cast<int>(std::floor((p.u + 1.0) * 0.5 * count)), 0, count - 1);
            key.y = std::clamp(static_cast<int>(std::floor((p.v + 1.0) * 0.5 * count)), 0, count - 1);
            if (seen.insert(key.Packed()).second) {
                keys.push_back(key);
            }
        }
    }
    return keys;
}

}  // namespace terrain
