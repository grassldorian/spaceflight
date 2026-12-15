#include "TestFramework.h"

#include "Astro/SolarSystem.h"
#include "Terrain/CubeSphere.h"
#include "Terrain/HeightMap.h"
#include "Terrain/Noise.h"
#include "Terrain/Quadtree.h"
#include "Terrain/SurfaceMap.h"
#include "Terrain/Terrain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <unordered_set>

using namespace terrain;

namespace {

constexpr double kPi = 3.14159265358979323846;

astro::Vec3d RandomDirection(std::mt19937& rng) {
    std::normal_distribution<double> n(0.0, 1.0);
    return astro::Vec3d(n(rng), n(rng), n(rng)).Normalized();
}

astro::Vec3d LatLonDirection(double latDeg, double lonDeg) {
    return astro::LatLonAltToBodyFixed(latDeg * kPi / 180.0, lonDeg * kPi / 180.0, 0.0, 1.0);
}

std::string TerrainDataDir(const char* body) {
    // Source/PlanetSimTests/Private/TerrainCore/ -> project root.
    const std::filesystem::path root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path().parent_path();
    return (root / "Data" / "Terrain" / body).string();
}

// A smooth function of direction, to check sampling against.
double Analytic(const astro::Vec3d& d) { return 1000.0 * d.x + 600.0 * d.z * d.z - 300.0 * d.y * d.z; }

std::shared_ptr<HeightMap> AnalyticMap(int n) {
    std::vector<int16_t> samples(static_cast<size_t>(kFaceCount) * n * n);
    for (int face = 0; face < kFaceCount; ++face) {
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                const astro::Vec3d d = FaceToDirection(face, -1.0 + 2.0 * i / (n - 1), -1.0 + 2.0 * j / (n - 1));
                samples[(static_cast<size_t>(face) * n + j) * n + i] = static_cast<int16_t>(std::lround(Analytic(d) * 10.0));
            }
        }
    }
    auto map = std::make_shared<HeightMap>();
    map->Assign(std::move(samples), n, 0.1, 0.0);
    return map;
}

}  // namespace

ASTRO_TEST("Terrain/cube faces map directions both ways and share their edges") {
    std::mt19937 rng(1);
    double worst = 0.0;
    for (int k = 0; k < 20000; ++k) {
        const astro::Vec3d d = RandomDirection(rng);
        const FacePoint p = DirectionToFace(d);
        worst = std::max(worst, astro::Distance(FaceToDirection(p.face, p.u, p.v), d));
        ASTRO_CHECK(std::fabs(p.u) <= 1.0 + 1e-12 && std::fabs(p.v) <= 1.0 + 1e-12);
    }
    ASTRO_CHECK(worst < 1e-12);
    // Faces are right-handed and outward.
    for (int face = 0; face < kFaceCount; ++face) {
        ASTRO_CHECK_NEAR(astro::Distance(astro::Cross(Face(face).axisU, Face(face).axisV), Face(face).normal), 0.0, 1e-15);
    }
    // The equatorial faces have east along u and north along v.
    const astro::Vec3d east = FaceToDirection(0, 0.01, 0.0);
    ASTRO_CHECK(east.y > 0.0 && std::fabs(east.z) < 1e-12);
    ASTRO_CHECK(FaceToDirection(2, 0.0, 0.5).z > 0.0);
    // Cells stay within a factor of 1.5 in size (equal-angle mapping).
    const double centre = astro::AngleBetween(FaceToDirection(0, 0.0, 0.0), FaceToDirection(0, 0.01, 0.0));
    const double corner = astro::AngleBetween(FaceToDirection(0, 0.99, 0.99), FaceToDirection(0, 1.0, 0.99));
    ASTRO_CHECK(corner / centre > 0.6 && corner / centre < 1.5);
}

ASTRO_TEST("Terrain/simplex noise is smooth, bounded and repeatable") {
    std::mt19937 rng(2);
    double lo = 1e9, hi = -1e9, worstStep = 0.0, sum = 0.0;
    for (int k = 0; k < 20000; ++k) {
        const astro::Vec3d p = RandomDirection(rng) * 50.0;
        const double a = SimplexNoise(p);
        lo = std::min(lo, a);
        hi = std::max(hi, a);
        sum += a;
        worstStep = std::max(worstStep, std::fabs(SimplexNoise(p + astro::Vec3d(1e-3, 0, 0)) - a));
        ASTRO_CHECK(SimplexNoise(p) == a);
    }
    ASTRO_CHECK(lo > -1.05 && hi < 1.05 && hi - lo > 1.2);
    ASTRO_CHECK(std::fabs(sum / 20000.0) < 0.05);
    ASTRO_CHECK(worstStep < 0.01);
    // Large coordinates (metres on a planet) still work.
    ASTRO_CHECK(std::fabs(SimplexNoise(astro::Vec3d(6.37e6, 1.2e6, -3.3e6) / 4.0)) <= 1.05);
}

ASTRO_TEST("Terrain/fractal detail drops octaves finer than the feature size") {
    FractalSettings s;
    s.wavelength = 1000.0;
    s.amplitude = 50.0;
    s.octaves = 10;
    const astro::Vec3d p(1.7e6, 2.3e5, -4.4e5);
    // With a feature size above every wavelength nothing is left.
    ASTRO_CHECK(FractalNoise(p, s, 1e6) == 0.0);
    // Coarse and fine agree on the large shapes: the finer octaves add little.
    std::mt19937 rng(3);
    double diff = 0.0;
    for (int k = 0; k < 2000; ++k) {
        const astro::Vec3d q = p + RandomDirection(rng) * 5000.0;
        diff = std::max(diff, std::fabs(FractalNoise(q, s, 0.0) - FractalNoise(q, s, 100.0)));
    }
    ASTRO_CHECK(diff < 20.0);
}

ASTRO_TEST("Terrain/craters dent the surface without seams") {
    CraterSettings s;
    s.maxRadius = 400.0;
    s.minRadius = 10.0;
    const double radius = 1737400.0;
    const astro::Vec3d base = astro::Vec3d(0.3, 0.8, 0.52).Normalized();
    const astro::Vec3d east = astro::Cross(astro::Vec3d(0, 0, 1), base).Normalized();
    double lo = 0.0, hi = 0.0, worstStep = 0.0;
    double previous = CraterHeight(base * radius, radius, s, 0.0);
    // Walk 40 km in 2 m steps: no jumps (a crater cut off at a cell edge would show).
    for (int k = 1; k <= 20000; ++k) {
        const astro::Vec3d d = (base + east * (k * 2.0 / radius)).Normalized();
        const double h = CraterHeight(d * radius, radius, s, 0.0);
        worstStep = std::max(worstStep, std::fabs(h - previous));
        lo = std::min(lo, h);
        hi = std::max(hi, h);
        previous = h;
    }
    ASTRO_CHECK(lo < -50.0);  // big craters were crossed
    ASTRO_CHECK(hi > 5.0);    // and their rims
    ASTRO_CHECK(worstStep < 3.0);
    ASTRO_CHECK(CraterHeight(base * radius, radius, CraterSettings{}, 0.0) == 0.0);
}

ASTRO_TEST("Terrain/height maps sample smoothly and seamlessly across faces") {
    const auto map = AnalyticMap(129);
    std::mt19937 rng(4);
    double worst = 0.0;
    for (int k = 0; k < 5000; ++k) {
        const astro::Vec3d d = RandomDirection(rng);
        worst = std::max(worst, std::fabs(map->Sample(d) - Analytic(d)));
    }
    ASTRO_CHECK(worst < 2.0);
    // Either side of a face edge gives the same height.
    for (double t = -0.95; t < 0.95; t += 0.1) {
        const astro::Vec3d edge = FaceToDirection(0, 1.0, t);
        const astro::Vec3d a = FaceToDirection(0, 1.0 - 1e-9, t);
        const astro::Vec3d b = (edge + (edge - a)).Normalized();
        ASTRO_CHECK_NEAR(map->Sample(a), map->Sample(b), 0.05);
    }
}

ASTRO_TEST("Terrain/the quadtree refines under the camera and stays coarse far away") {
    TerrainModel moon(MoonTerrainSettings(1737400.0), nullptr);
    LodSettings lod;
    lod.maxLevel = MaxUsefulLevel(1737400.0, 1.0);
    ASTRO_CHECK(lod.maxLevel >= 15 && lod.maxLevel <= 17);
    const astro::Vec3d down = astro::Vec3d(0.2, -0.5, 0.84).Normalized();
    std::vector<ChunkKey> chunks;
    SelectChunks(moon, down * (1737400.0 + 2.0), lod, chunks);
    int deepest = 0;
    double area = 0.0;
    for (const ChunkKey& k : chunks) {
        deepest = std::max(deepest, k.level);
        const double s = 2.0 / (1 << k.level);
        area += s * s;
    }
    ASTRO_CHECK(deepest == lod.maxLevel);
    ASTRO_CHECK_NEAR(area, 6.0 * 4.0, 1e-9);  // the chunks tile every face exactly once
    std::printf("  %zu chunks on the ground\n", chunks.size());
    ASTRO_CHECK(chunks.size() < 2000);
    // From high orbit the whole Moon is a handful of chunks.
    SelectChunks(moon, down * 20.0e6, lod, chunks);
    ASTRO_CHECK(chunks.size() <= 6 * 16);
}

ASTRO_TEST("Terrain/a planet with air stays round enough from far away") {
    TerrainSettings smooth;
    smooth.radius = 6371.0e3;
    smooth.finestFeature = 50.0;
    TerrainModel earth(smooth, nullptr);
    LodSettings lod;
    lod.maxLevel = MaxUsefulLevel(smooth.radius, smooth.finestFeature);
    lod.minLevel = 2;
    lod.minLevelReach = 100.0 * smooth.radius;
    const astro::Vec3d down = astro::Vec3d(0.2, -0.5, 0.84).Normalized();
    std::vector<ChunkKey> chunks;
    SelectChunks(earth, down * 30.0e6, lod, chunks);
    double area = 0.0;
    for (const ChunkKey& k : chunks) {
        const double s = 2.0 / (1 << k.level);
        area += s * s;
        // What faces the camera is fine enough: the quads' middles are under 0.3 km below the sphere.
        const ChunkBounds b = ComputeChunkBounds(k, smooth.radius, 0.0, 0.0);
        if (astro::Dot(b.centre.Normalized(), down) > 0.3) {
            ASTRO_CHECK(k.level >= 2);
            const double half = 0.5 * std::sqrt(2.0) * b.edgeLength / kChunkQuads;
            ASTRO_CHECK(half * half / (2.0 * smooth.radius) < 300.0);
        }
    }
    ASTRO_CHECK_NEAR(area, 6.0 * 4.0, 1e-9);
    ASTRO_CHECK(chunks.size() <= 6 * 16);
    // A dot in the sky needn't be.
    SelectChunks(earth, down * 1.0e9, lod, chunks);
    ASTRO_CHECK(chunks.size() == 6);
}

ASTRO_TEST("Terrain/chunk meshes sit on the surface with outward normals and a skirt") {
    TerrainModel moon(MoonTerrainSettings(1737400.0), AnalyticMap(65));
    const ChunkKey key{2, 9, 300, 211};
    ChunkMesh mesh;
    BuildChunkMesh(moon, key, mesh);
    const int n = kChunkQuads + 1;
    ASTRO_CHECK(mesh.surfaceVertexCount == n * n);
    ASTRO_CHECK(mesh.positions.size() == (static_cast<size_t>(n * n) + 4 * kChunkQuads) * 3);
    ASTRO_CHECK(mesh.indices.size() == static_cast<size_t>(kChunkQuads * kChunkQuads * 6 + 4 * kChunkQuads * 6));
    const double feature = ChunkVertexSpacing(key, moon.Radius());
    double worst = 0.0;
    for (int v = 0; v < mesh.surfaceVertexCount; v += 37) {
        const astro::Vec3d p = astro::Vec3d(mesh.positions[v * 3], mesh.positions[v * 3 + 1], mesh.positions[v * 3 + 2]) + mesh.origin;
        const astro::Vec3d nrm(mesh.normals[v * 3], mesh.normals[v * 3 + 1], mesh.normals[v * 3 + 2]);
        worst = std::max(worst, std::fabs(p.Length() - moon.Radius() - moon.Height(p.Normalized(), feature)));
        ASTRO_CHECK(astro::Dot(nrm, p.Normalized()) > 0.5);
        ASTRO_CHECK_NEAR(nrm.Length(), 1.0, 1e-5);
    }
    ASTRO_CHECK(worst < 0.05);
    // Skirt vertices hang below their edge vertex.
    const astro::Vec3d skirt = astro::Vec3d(mesh.positions[mesh.surfaceVertexCount * 3], mesh.positions[mesh.surfaceVertexCount * 3 + 1],
                                            mesh.positions[mesh.surfaceVertexCount * 3 + 2]) + mesh.origin;
    const astro::Vec3d edge = astro::Vec3d(mesh.positions[0], mesh.positions[1], mesh.positions[2]) + mesh.origin;
    ASTRO_CHECK(skirt.Length() < edge.Length() - feature);
    // Triangles wind counter-clockwise seen from outside.
    const auto vertex = [&](uint32_t i) { return astro::Vec3d(mesh.positions[i * 3], mesh.positions[i * 3 + 1], mesh.positions[i * 3 + 2]); };
    const astro::Vec3d faceNormal = astro::Cross(vertex(mesh.indices[1]) - vertex(mesh.indices[0]), vertex(mesh.indices[2]) - vertex(mesh.indices[0]));
    ASTRO_CHECK(astro::Dot(faceNormal, mesh.origin) > 0.0);
}

ASTRO_TEST("Terrain/detail coordinates line up across chunk edges") {
    TerrainModel moon(MoonTerrainSettings(1737400.0), AnalyticMap(65));
    // Two neighbouring fine chunks: their shared edge must get the same texture phase.
    const ChunkKey left{0, 14, 5000, 7000};
    const ChunkKey right{0, 14, 5001, 7000};
    ChunkMesh a, b;
    BuildChunkMesh(moon, left, a);
    BuildChunkMesh(moon, right, b);
    const int n = kChunkQuads + 1;
    const astro::Vec3d originA = DetailOrigin(a.origin), originB = DetailOrigin(b.origin);
    // What the shader computes, in floats: position in the chunk plus the chunk's offset.
    const auto detail = [](const ChunkMesh& mesh, int vertex, int axis) {
        const astro::Vec3d offset = mesh.origin - DetailOrigin(mesh.origin);
        const double o = axis == 0 ? offset.x : axis == 1 ? offset.y : offset.z;
        return static_cast<double>(mesh.positions[vertex * 3 + axis] + static_cast<float>(o));
    };
    for (const double c : {originA.x, originA.y, originA.z}) {
        ASTRO_CHECK_NEAR(std::remainder(c, kDetailPeriod), 0.0, 1e-9);
    }
    double worstPhase = 0.0, largest = 0.0;
    for (int j = 0; j < n; ++j) {
        const int ia = j * n + kChunkQuads;  // right edge of the left chunk
        const int ib = j * n;                // left edge of the right chunk
        for (int c = 0; c < 3; ++c) {
            const double da = detail(a, ia, c), db = detail(b, ib, c);
            // The same point, so the coordinates differ by whole periods (here, by the origins' difference).
            const double offset = (c == 0 ? originB.x - originA.x : c == 1 ? originB.y - originA.y : originB.z - originA.z);
            worstPhase = std::max(worstPhase, std::fabs((da - db) - offset));
            largest = std::max(largest, std::fabs(da));
        }
    }
    ASTRO_CHECK(worstPhase < 0.01);                        // millimetres: no visible seam
    ASTRO_CHECK(largest < kDetailPeriod * 1.8 + 1000.0);   // small enough for float precision
    // Detail coordinates are the vertex position measured from the snapped origin.
    const astro::Vec3d p = astro::Vec3d(a.positions[0], a.positions[1], a.positions[2]) + a.origin;
    ASTRO_CHECK_NEAR(detail(a, 0, 0) + originA.x, p.x, 0.01);
    ASTRO_CHECK_NEAR(detail(a, 0, 2) + originA.z, p.z, 0.01);
}

ASTRO_TEST("Terrain/a fine chunk knows how the coarser one beside it shades their shared side") {
    TerrainModel moon(MoonTerrainSettings(1737400.0), AnalyticMap(65));
    // Fine on the left, half as fine on the right; the fine one is the upper half of the coarse one's side.
    const ChunkKey fine{0, 12, 1001, 1501};
    const ChunkKey coarse{0, 11, 501, 750};
    ChunkMesh a, b;
    BuildChunkMesh(moon, fine, a);
    BuildChunkMesh(moon, coarse, b);
    const int n = kChunkQuads + 1;
    const auto normal = [](const std::vector<float>& values, int v) { return astro::Vec3d(values[v * 3], values[v * 3 + 1], values[v * 3 + 2]); };
    double worst = 0.0, without = 0.0;
    int shade = 0;
    for (int j = 0; j <= kChunkQuads; j += 2) {
        const int ia = j * n + kChunkQuads, ib = (kChunkQuads / 2 + j / 2) * n;
        worst = std::max(worst, (normal(a.parentNormals, ia) - normal(b.normals, ib)).Length());
        without = std::max(without, (normal(a.normals, ia) - normal(b.normals, ib)).Length());
        shade = std::max(shade, std::abs(int(a.colors[ia * 4 + 1]) - int(b.colors[ib * 4 + 2])));
    }
    std::printf("  normals differ by up to %.2f degrees along the side, %.5f with the parent's\n", without * 180.0 / kPi, worst * 180.0 / kPi);
    ASTRO_CHECK(without > 0.01);   // there is something to hide
    ASTRO_CHECK(worst < 1e-4);
    ASTRO_CHECK(shade <= 1);
    ASTRO_CHECK_NEAR(a.parentNearWeight, b.nearWeight, 1e-12);
    for (int v = 0; v < static_cast<int>(a.positions.size() / 3); v += 7) {
        ASTRO_CHECK_NEAR(normal(a.parentNormals, v).Length(), 1.0, 1e-5);
    }
}

ASTRO_TEST("Terrain/chunks find their coarser neighbours, also round the cube's edges") {
    TerrainModel moon(MoonTerrainSettings(1737400.0), nullptr);
    LodSettings lod;
    lod.maxLevel = MaxUsefulLevel(1737400.0, 1.0);
    // Over the middle of a face, and close to a corner of the cube, where three faces meet.
    for (const astro::Vec3d& down : {astro::Vec3d(0.2, -0.95, 0.1).Normalized(), astro::Vec3d(0.5774, 0.5774, 0.5772).Normalized()}) {
        std::vector<ChunkKey> chunks;
        SelectChunks(moon, down * (1737400.0 + 3000.0), lod, chunks);
        std::unordered_set<uint64_t> shown;
        for (const ChunkKey& k : chunks) shown.insert(k.Packed());
        const auto displayed = [&](const ChunkKey& k) { return shown.count(k.Packed()) > 0; };
        // Which displayed chunk covers a direction.
        const auto cover = [&](const astro::Vec3d& d) {
            const FacePoint p = DirectionToFace(d);
            for (int level = 0;; ++level) {
                const int cells = 1 << level;
                const ChunkKey k{p.face, level, std::min(static_cast<int>((p.u + 1.0) * 0.5 * cells), cells - 1), std::min(static_cast<int>((p.v + 1.0) * 0.5 * cells), cells - 1)};
                if (displayed(k) || level > 24) return k;
            }
        };
        int flagged = 0, wrong = 0, jumps = 0;
        for (const ChunkKey& k : chunks) {
            const uint32_t bits = CoarserNeighbours(k, displayed);
            flagged += bits != 0;
            const double size = 2.0 / (1 << k.level), u0 = -1.0 + k.x * size, v0 = -1.0 + k.y * size, e = 0.02 * size;
            const double places[4][2] = {{u0 - e, v0 + 0.4 * size}, {u0 + size + e, v0 + 0.4 * size}, {u0 + 0.4 * size, v0 - e}, {u0 + 0.4 * size, v0 + size + e}};
            for (int side = 0; side < 4; ++side) {
                const int level = cover(FaceToDirection(k.face, places[side][0], places[side][1])).level;
                wrong += (level < k.level) != ((bits >> side & 1u) != 0);
                // Beyond the horizon (102 km off) chunks stay as coarse as they come.
                const ChunkBounds bounds = ComputeChunkBounds(k, 1737400.0, 0.0, 0.0);
                jumps += k.level - level > 1 && astro::Distance(bounds.centre, down * 1740400.0) - bounds.radius < 105.0e3;
            }
        }
        std::printf("  %zu chunks, %d beside coarser ones\n", chunks.size(), flagged);
        ASTRO_CHECK(flagged > 20);
        ASTRO_CHECK(wrong == 0);
        ASTRO_CHECK(jumps == 0);  // never two levels at once in view, so the parent's shading is enough
    }
}

ASTRO_TEST("Terrain/launch sites are flat and land") {
    TerrainSettings s = EarthTerrainSettings(6371000.0);
    const astro::Vec3d site = LatLonDirection(28.5729, -80.649);
    s.flatSites.push_back({site, 0.0, 1500.0, 4000.0});
    TerrainModel earth(s, AnalyticMap(65));
    const astro::Vec3d east = astro::Cross(astro::Vec3d(0, 0, 1), site).Normalized();
    for (double m = 0.0; m <= 1400.0; m += 100.0) {
        const astro::Vec3d d = (site + east * (m / 6371000.0)).Normalized();
        ASTRO_CHECK_NEAR(earth.Height(d), 0.0, 1e-9);
        ASTRO_CHECK(!earth.IsWater(d));
    }
}

ASTRO_TEST("Terrain/Moon data matches LOLA at known places") {
    const std::string dir = TerrainDataDir("Moon");
    TerrainInfo info;
    if (!std::filesystem::exists(dir + "/terrain.json")) {
        std::printf("  (no Moon terrain data, skipped)\n");
        return;
    }
    std::string error;
    ASTRO_CHECK(ReadTerrainInfo(dir + "/terrain.json", info, &error));
    ASTRO_CHECK(info.resolution > 1000 && info.probes.size() >= 4);
    auto map = std::make_shared<HeightMap>();
    ASTRO_CHECK(map->Load(dir + "/heights.r16", info, &error));
    ASTRO_CHECK(map->MinHeight() < -8000.0 && map->MaxHeight() > 10000.0);
    for (const TerrainProbe& probe : info.probes) {
        const double h = map->Sample(LatLonDirection(probe.latitude, probe.longitude));
        // Flat maria agree closely; rough highlands lose a little to resampling.
        const double tolerance = probe.name == "Apollo 11" ? 15.0 : 250.0;
        ASTRO_CHECK_NEAR(h, probe.height, tolerance);
    }
    // The Apollo 11 site is about 1.9 km below the reference sphere.
    ASTRO_CHECK_NEAR(map->Sample(LatLonDirection(0.67408, 23.47297)), -1920.0, 60.0);
}

ASTRO_TEST("Terrain/the home planet's data has oceans, mountains and lakes where its layout puts them") {
    const std::string dir = TerrainDataDir("Earth");
    TerrainInfo info;
    if (!std::filesystem::exists(dir + "/terrain.json")) {
        std::printf("  (no Earth terrain data, skipped)\n");
        return;
    }
    ASTRO_CHECK(ReadTerrainInfo(dir + "/terrain.json", info));
    auto map = std::make_shared<HeightMap>();
    ASTRO_CHECK(map->Load(dir + "/heights.r16", info));
    const double radius = astro::GetBody(astro::BodyId::Earth).meanRadius;
    ASTRO_CHECK(info.resolution > 4000);
    // Data/Planet/home.txt: what is where.
    TerrainModel earth(EarthTerrainSettings(radius), map);
    ASTRO_CHECK(earth.IsWater(LatLonDirection(0.0, -150.0)));       // the western ocean
    ASTRO_CHECK(earth.IsWater(LatLonDirection(-40.0, 30.0)));       // the southern ocean
    ASTRO_CHECK(!earth.IsWater(LatLonDirection(35.0, -100.0)));     // the home continent, east of the Ring Sea
    // Sunland's Spine: its crests within 20 km (rivers cut deep valleys between them).
    double spine = 0.0;
    for (int i = -10; i <= 10; ++i) {
        for (int j = -10; j <= 10; ++j) {
            spine = std::max(spine, earth.DataHeight(LatLonDirection(12.0 + 0.02 * i, 30.0 + 0.02 * j)));
        }
    }
    ASTRO_CHECK(spine > 3500.0);
    ASTRO_CHECK(earth.DataHeight(LatLonDirection(0.0, -150.0)) < -3000.0);  // the deep ocean floor
    ASTRO_CHECK(earth.SurfaceHeight(LatLonDirection(0.0, -150.0)) == 0.0);  // sea level over water
    // The launch site is low land by the sea, with the shore to the east.
    const double site = earth.DataHeight(LatLonDirection(28.5729, -80.649));
    ASTRO_CHECK(site > 0.0 && site < 30.0);
    ASTRO_CHECK(earth.IsWater(LatLonDirection(28.5729, -80.2)));
}

ASTRO_TEST("Terrain/coast map samples its tiles and clamps away from the coast") {
    // Two tiles per face side, two cells per tile; face 0 has one coast tile, the rest is land.
    std::vector<int32_t> directory(6 * 2 * 2, -1);
    directory[0] = 0;   // face 0, u < 0, v < 0
    directory[1] = -2;  // u > 0, v < 0
    CoastMap coast;
    ASTRO_CHECK(coast.Empty());
    coast.Assign(2, 2, 100.0, directory, {-100, 0, 100, -100, 0, 100, -100, 0, 100});
    ASTRO_CHECK_NEAR(coast.Limit(), 12700.0, 1e-9);
    ASTRO_CHECK_NEAR(coast.Sample(FaceToDirection(0, -1.0, -0.5)), -10000.0, 1.0);
    ASTRO_CHECK_NEAR(coast.Sample(FaceToDirection(0, -0.5, -0.5)), 0.0, 1.0);
    ASTRO_CHECK_NEAR(coast.Sample(FaceToDirection(0, -0.75, -0.3)), -5000.0, 1.0);
    ASTRO_CHECK_NEAR(coast.Sample(FaceToDirection(0, 0.5, -0.5)), -12700.0, 1e-9);
    ASTRO_CHECK_NEAR(coast.Sample(FaceToDirection(3, 0.2, 0.7)), 12700.0, 1e-9);
}

ASTRO_TEST("Terrain/gullies run down the slope, branch, stay bounded and repeat") {
    ErosionSettings e;
    e.wavelength = 1000.0;
    e.amplitude = 60.0;
    e.octaves = 6;
    e.seed = 3;
    double bound = 0.0;
    for (int k = 0; k < e.octaves; ++k) {
        bound += e.amplitude * std::pow(e.persistence, k);
    }
    std::mt19937 rng(9);
    const double radius = 1274200.0;
    double largest = 0.0, alongChange = 0.0, acrossChange = 0.0;
    bool repeat = true, smooth = true;
    for (int k = 0; k < 3000; ++k) {
        const astro::Vec3d up = RandomDirection(rng);
        const astro::Vec3d helper = std::fabs(up.z) < 0.9 ? astro::Vec3d(0, 0, 1) : astro::Vec3d(1, 0, 0);
        const astro::Vec3d east = astro::Cross(helper, up).Normalized(), north = astro::Cross(up, east);
        const astro::Vec3d slope = east * 0.4;  // rising to the east
        const astro::Vec3d p = up * radius;
        const double h = ErosionNoise(p, up, slope, e, 0.0);
        largest = std::max(largest, std::fabs(h));
        repeat = repeat && h == ErosionNoise(p, up, slope, e, 0.0);
        // Gullies run east-west (down the slope): heights change much more across them than along.
        const double step = 8.0;
        alongChange += std::fabs(ErosionNoise(p + east * step, up, slope, e, 0.0) - h);
        acrossChange += std::fabs(ErosionNoise(p + north * step, up, slope, e, 0.0) - h);
        smooth = smooth && std::fabs(ErosionNoise(p + north * 0.01, up, slope, e, 0.0) - h) < 0.05;
    }
    std::printf("  largest %.1f m of at most %.1f; mean change over 8 m along the slope %.2f m, across it %.2f m\n", largest, bound, alongChange / 3000,
                acrossChange / 3000);
    ASTRO_CHECK(repeat && smooth);
    ASTRO_CHECK(largest <= bound * 1.0001 && largest > 0.4 * bound);
    ASTRO_CHECK(alongChange < 0.6 * acrossChange);
    // Flat ground has none; octaves finer than the feature size are left out.
    const astro::Vec3d up = astro::Vec3d(0.3, -0.5, 0.8).Normalized();
    ASTRO_CHECK(ErosionNoise(up * radius, up, astro::Vec3d(0, 0, 0), e, 0.0) == 0.0);
    ASTRO_CHECK(ErosionNoise(up * radius, up, up * 0.5, e, 0.0) == 0.0);  // a "slope" straight up is no slope
    ErosionSettings first = e;
    first.octaves = 1;
    const astro::Vec3d slope = astro::Cross(up, astro::Vec3d(0, 0, 1)).Normalized() * 0.3;
    ASTRO_CHECK_NEAR(ErosionNoise(up * radius, up, slope, e, 250.0), ErosionNoise(up * radius, up, slope, first, 250.0), 1e-9);
    ASTRO_CHECK(ErosionNoise(up * radius, up, slope, e, 250.0) != 0.0);
}

namespace {

// The terrain shader's gullies (the GullyOctaves loop in TERRAIN_HLSL, Tools/Content/make_assets.py),
// written out again in floats as the shader has them: the octaves a chunk of this vertex spacing lacks,
// carried on from the slope its vertices left (ErosionState), with cells counted from the chunk's detail
// origin. The shader only needs the slope of this sum (for the normal); here the heights are summed, to
// compare with ErosionNoise.
double ShaderGullies(const astro::Vec3d& p, const astro::Vec3d& up, const astro::Vec3d& along, double spacing, const ErosionSettings& e) {
    const astro::Vec3d origin = DetailOrigin(p);
    const int period[3] = {static_cast<int>(std::lround(origin.x / kDetailPeriod)), static_cast<int>(std::lround(origin.y / kDetailPeriod)),
                           static_cast<int>(std::lround(origin.z / kDetailPeriod))};
    const float pa[3] = {static_cast<float>(p.x - origin.x), static_cast<float>(p.y - origin.y), static_cast<float>(p.z - origin.z)};
    const float u[3] = {static_cast<float>(up.x), static_cast<float>(up.y), static_cast<float>(up.z)};
    float a[3] = {static_cast<float>(along.x), static_cast<float>(along.y), static_cast<float>(along.z)};
    // From the first octave the vertices lack (no pixel footprint or faintness limit here).
    const int first = std::max(0, static_cast<int>(std::floor(std::log2(static_cast<float>(e.wavelength) / (4.0f * static_cast<float>(spacing))))) + 1);
    float sum = 0.0f, amplitude = static_cast<float>(e.amplitude * std::pow(e.persistence, first)),
          wavelength = static_cast<float>(e.wavelength) * std::exp2(-static_cast<float>(first));
    const float sharpness = static_cast<float>(e.sharpness), steer = static_cast<float>(e.steer);
    for (int octave = first; octave < e.octaves; ++octave) {
        const float weight = 1.0f - std::clamp(wavelength / (2.0f * static_cast<float>(spacing)) - 1.0f, 0.0f, 1.0f);
        const float length = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
        if (length < 1e-6f) {
            break;
        }
        if (weight > 0.0f) {
            const float across[3] = {(u[1] * a[2] - u[2] * a[1]) / length, (u[2] * a[0] - u[0] * a[2]) / length, (u[0] * a[1] - u[1] * a[0]) / length};
            const int cells = static_cast<int>(4096.0f / wavelength + 0.5f);
            int cell[3];
            float f[3], w[3];
            for (int i = 0; i < 3; ++i) {
                const float q = pa[i] / wavelength;
                const float floorQ = std::floor(q);
                f[i] = q - floorQ;
                w[i] = f[i] * f[i] * (3.0f - 2.0f * f[i]);
                cell[i] = period[i] * cells + static_cast<int>(floorQ);
            }
            const uint32_t salt = static_cast<uint32_t>(e.seed * 977u) + static_cast<uint32_t>(octave);
            float value = 0.0f, rate = 0.0f;
            for (int corner = 0; corner < 8; ++corner) {
                const int o[3] = {corner & 1, (corner >> 1) & 1, corner >> 2};
                const float wgt = (o[0] ? w[0] : 1.0f - w[0]) * (o[1] ? w[1] : 1.0f - w[1]) * (o[2] ? w[2] : 1.0f - w[2]);
                const uint32_t h = GullyHash(cell[0] + o[0], cell[1] + o[1], cell[2] + o[2], salt);
                const float t = (f[0] - o[0]) * across[0] + (f[1] - o[1]) * across[1] + (f[2] - o[2]) * across[2] +
                                static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
                const float x = 2.0f * (t - std::floor(t)) - 1.0f;
                value += wgt * (2.0f * x * x - 1.0f + sharpness * (2.0f * std::fabs(x) - 2.0f * x * x));
                rate += wgt * (8.0f * x + sharpness * ((x > 0.0f ? 4.0f : -4.0f) - 8.0f * x));
            }
            sum += value * amplitude * weight;
            for (int i = 0; i < 3; ++i) {
                a[i] += across[i] * (steer * rate / wavelength * amplitude * weight);
            }
        }
        amplitude *= static_cast<float>(e.persistence);
        wavelength *= 0.5f;
    }
    return sum;
}

}  // namespace

ASTRO_TEST("Terrain/gridded gullies carry on in the shader from where a chunk's vertices leave them") {
    // The shader computes the same hash: if it changes here, change it there (and these numbers).
    ASTRO_CHECK(GullyHash(0, 0, 0, 0) == 0u);
    ASTRO_CHECK(GullyHash(1, 2, 3, 12701) == 1205047604u);
    ASTRO_CHECK(GullyHash(-5, 311, -2, 12708) == 111694198u);
    ErosionSettings e;  // the home planet's
    e.wavelength = 2048.0;
    e.amplitude = 85.0;
    e.octaves = 8;
    e.persistence = 0.44;
    e.sharpness = 0.35;
    e.seed = 13;
    e.gridded = true;
    std::mt19937 rng(21);
    const double radius = 1274200.0;
    double worst = 0.0, largest = 0.0, alongChange = 0.0, acrossChange = 0.0;
    bool smooth = true;
    for (int k = 0; k < 2000; ++k) {
        const astro::Vec3d up = RandomDirection(rng);
        const astro::Vec3d helper = std::fabs(up.z) < 0.9 ? astro::Vec3d(0, 0, 1) : astro::Vec3d(1, 0, 0);
        const astro::Vec3d east = astro::Cross(helper, up).Normalized(), north = astro::Cross(up, east);
        const astro::Vec3d slope = east * 0.3;
        const astro::Vec3d p = up * radius;
        const double full = ErosionNoise(p, up, slope, e, 0.0);
        largest = std::max(largest, std::fabs(full));
        alongChange += std::fabs(ErosionNoise(p + east * 8.0, up, slope, e, 0.0) - full);
        acrossChange += std::fabs(ErosionNoise(p + north * 8.0, up, slope, e, 0.0) - full);
        smooth = smooth && std::fabs(ErosionNoise(p + north * 0.01, up, slope, e, 0.0) - full) < 0.05;
        // Vertices 128 m apart hold the octaves of 512 m and up; the shader adds 256 m and finer.
        ErosionState state;
        const double coarse = ErosionNoise(p, up, slope, e, 128.0, &state);
        worst = std::max(worst, std::fabs(coarse + ShaderGullies(p, up, state.along, 128.0, e) - full));
    }
    std::printf("  largest %.1f m; change over 8 m along the slope %.2f m, across %.2f m; chunk + shader within %.4f m of full detail\n", largest,
                alongChange / 2000, acrossChange / 2000, worst);
    ASTRO_CHECK(smooth);
    ASTRO_CHECK(largest > 50.0 && largest < 160.0);
    ASTRO_CHECK(alongChange < 0.6 * acrossChange);
    ASTRO_CHECK(worst < 0.02);
}

ASTRO_TEST("Terrain/height maps mapped from a file read what was written") {
    const int n = 33;
    const std::shared_ptr<HeightMap> made = AnalyticMap(n);
    std::vector<int16_t> samples(static_cast<size_t>(kFaceCount) * n * n);
    for (int face = 0; face < kFaceCount; ++face) {
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                const astro::Vec3d d = FaceToDirection(face, -1.0 + 2.0 * i / (n - 1), -1.0 + 2.0 * j / (n - 1));
                samples[(static_cast<size_t>(face) * n + j) * n + i] = static_cast<int16_t>(std::lround(Analytic(d) * 10.0));
            }
        }
    }
    const std::string path = (std::filesystem::temp_directory_path() / "planetsim_test_heights.r16").string();
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(samples.size() * sizeof(int16_t)));
    TerrainInfo info;
    info.resolution = n;
    info.heightScale = 0.1;
    {
        HeightMap mapped;
        std::string error;
        ASTRO_CHECK(mapped.Load(path, info, &error));
        ASTRO_CHECK(mapped.Resolution() == n);
        ASTRO_CHECK(mapped.MinHeight() == made->MinHeight() && mapped.MaxHeight() == made->MaxHeight());
        std::mt19937 rng(5);
        bool same = true;
        for (int k = 0; k < 2000; ++k) {
            const astro::Vec3d d = RandomDirection(rng);
            same = same && mapped.Sample(d) == made->Sample(d);
        }
        ASTRO_CHECK(same);
        const HeightMap shared = mapped;  // shares the mapping
        ASTRO_CHECK(shared.Sample(FaceToDirection(2, 0.3, -0.4)) == made->Sample(FaceToDirection(2, 0.3, -0.4)));
        info.resolution = n + 1;  // more than the file holds
        ASTRO_CHECK(!HeightMap().Load(path, info));
    }
    std::filesystem::remove(path);
}

ASTRO_TEST("Terrain/coast maps mapped from a file read what was written") {
    // Two tiles a face side, two cells a tile: three tile records (the second and third with
    // their levels at odd addresses), two lakes, and every kind of directory entry.
    const int tiles = 2, cells = 2, nodes = (cells + 1) * (cells + 1);
    std::vector<int32_t> directory(static_cast<size_t>(kFaceCount) * tiles * tiles, -1);
    directory[0] = 0;
    directory[1] = 1;
    directory[2] = -3;
    directory[3] = -2;
    directory[5] = 2;
    directory[6] = -4;
    const std::vector<float> lakes = {480.0f, 120.5f};
    const std::vector<int8_t> steps = {-100, 0, 100, -100, 0, 100, -100, 0, 100,  // record 0
                                       -5, -4, 3, 7, 9, -2, 0, 1, 2,              // record 1
                                       20, 10, 0, -10, -20, -30, 5, 5, 5};       // record 2
    const std::vector<float> palettes = {480.0f, 0.0f, 0.0f, 0.0f, 120.5f, 480.0f, 0.0f, 120.5f, 0.0f, -7.25f, 0.0f, 0.0f};
    std::vector<uint8_t> indices(3 * nodes);
    for (size_t k = 0; k < indices.size(); ++k) {
        indices[k] = static_cast<uint8_t>((k * 7 + k / 5) % 4);
    }
    const std::string path = (std::filesystem::temp_directory_path() / "planetsim_test_coast.bin").string();
    auto writeFile = [&](size_t cut) {
        std::string bytes(24, char{0});
        const uint32_t header[6] = {0, 2, static_cast<uint32_t>(tiles), static_cast<uint32_t>(cells), 0, 3};
        std::memcpy(bytes.data(), header, sizeof(header));
        std::memcpy(bytes.data(), "PSCO", 4);
        const float unit = 50.0f;
        std::memcpy(bytes.data() + 16, &unit, sizeof(unit));
        bytes.append(reinterpret_cast<const char*>(directory.data()), directory.size() * sizeof(int32_t));
        const uint32_t lakeCount = static_cast<uint32_t>(lakes.size());
        bytes.append(reinterpret_cast<const char*>(&lakeCount), sizeof(lakeCount));
        bytes.append(reinterpret_cast<const char*>(lakes.data()), lakes.size() * sizeof(float));
        for (size_t t = 0; t < 3; ++t) {
            bytes.append(reinterpret_cast<const char*>(palettes.data() + 4 * t), 4 * sizeof(float));
            bytes.append(reinterpret_cast<const char*>(steps.data() + t * nodes), nodes);
            bytes.append(reinterpret_cast<const char*>(indices.data() + t * nodes), nodes);
        }
        bytes.resize(bytes.size() - cut);
        std::ofstream(path, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    };
    writeFile(0);
    CoastMap made;
    made.Assign(tiles, cells, 50.0, directory, steps);
    made.AssignLevels(lakes, palettes, indices);
    {
        CoastMap mapped;
        std::string error;
        ASTRO_CHECK(mapped.Load(path, &error));
        ASTRO_CHECK(mapped.HasLevels() && mapped.Limit() == made.Limit());
        std::mt19937 rng(6);
        bool same = true;
        int water = 0, lakeLevels = 0;
        for (int k = 0; k < 4000; ++k) {
            // Mostly on faces 0 and 1, where the records are.
            astro::Vec3d d = RandomDirection(rng);
            if (k % 2 == 0) {
                d = FaceToDirection(k % 4 == 0 ? 0 : 1, std::uniform_real_distribution<double>(-1.0, 1.0)(rng), std::uniform_real_distribution<double>(-1.0, 1.0)(rng));
            }
            double levelRead = -1.0, levelMade = -2.0;
            const double distance = mapped.Sample(d, &levelRead);
            same = same && distance == made.Sample(d, &levelMade) && levelRead == levelMade;
            water += distance < 0.0 ? 1 : 0;
            lakeLevels += levelRead == 480.0 || levelRead == 120.5 || levelRead == -7.25 ? 1 : 0;
        }
        ASTRO_CHECK(same);
        ASTRO_CHECK(water > 100 && lakeLevels > 100);
    }
    // A file cut short, or naming a lake it hasn't got, isn't taken. (A mapped file can't be
    // written: the map above is gone by now.)
    writeFile(1);
    ASTRO_CHECK(std::filesystem::file_size(path) == 24 + directory.size() * 4 + 4 + lakes.size() * 4 + 3 * (16 + 2 * nodes) - 1);
    ASTRO_CHECK(!CoastMap().Load(path));
    directory[7] = -5;
    writeFile(0);
    ASTRO_CHECK(!CoastMap().Load(path));
    std::filesystem::remove(path);
}

ASTRO_TEST("Terrain/surface map reads trees, warmth, moisture and sand, and refuses a short file") {
    // Two samples a face side. Face 2: tree cover rising with u, warmth with v; sand in one corner.
    const int size = 2;
    std::vector<uint8_t> samples(6 * size * size * 4, 0);
    auto at = [&](int face, int i, int j) { return &samples[((static_cast<size_t>(face) * size + j) * size + i) * 4]; };
    for (int j = 0; j < size; ++j) {
        for (int i = 0; i < size; ++i) {
            uint8_t* s = at(2, i, j);
            s[0] = static_cast<uint8_t>(i * 255);
            s[1] = static_cast<uint8_t>(j == 0 ? 102 : 204);  // 0 C, 20 C
            s[2] = 255;                                      // moisture 2
            s[3] = i == 1 && j == 1 ? 255 : 0;
        }
    }
    SurfaceMap made;
    ASTRO_CHECK(made.Empty() && made.Sample(FaceToDirection(2, 0.0, 0.0)).trees == 0.0);
    made.Assign(size, samples);
    // Sample centres at u, v = -0.5 and 0.5; halfway between them, and clamped beyond.
    const Surface middle = made.Sample(FaceToDirection(2, 0.0, 0.0));
    ASTRO_CHECK_NEAR(middle.trees, 0.5, 1e-9);
    ASTRO_CHECK_NEAR(middle.warmth, 10.0, 1e-9);
    ASTRO_CHECK_NEAR(middle.moist, 2.0, 1e-9);
    ASTRO_CHECK_NEAR(middle.sand, 0.25, 1e-9);
    ASTRO_CHECK_NEAR(made.Sample(FaceToDirection(2, -0.9, -0.9)).trees, 0.0, 1e-9);
    ASTRO_CHECK_NEAR(made.Sample(FaceToDirection(2, 0.9, 0.9)).sand, 1.0, 1e-9);
    ASTRO_CHECK_NEAR(made.Sample(FaceToDirection(2, 0.9, 0.9)).warmth, 20.0, 1e-9);
    ASTRO_CHECK_NEAR(made.Sample(FaceToDirection(4, 0.3, 0.1)).warmth, -20.0, 1e-9);

    const std::string path = (std::filesystem::temp_directory_path() / "planetsim_test_surface.bin").string();
    auto writeFile = [&](size_t cut) {
        std::string bytes("PSSU", 4);
        const uint32_t version = 1, side = size;
        bytes.append(reinterpret_cast<const char*>(&version), 4).append(reinterpret_cast<const char*>(&side), 4);
        bytes.append(reinterpret_cast<const char*>(samples.data()), samples.size() - cut);
        std::ofstream(path, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    };
    writeFile(0);
    {
        SurfaceMap mapped;
        std::string error;
        ASTRO_CHECK(mapped.Load(path, &error) && mapped.Size() == size);
        std::mt19937 rng(8);
        bool same = true;
        for (int k = 0; k < 500; ++k) {
            const astro::Vec3d d = RandomDirection(rng);
            const Surface a = mapped.Sample(d), b = made.Sample(d);
            same = same && a.trees == b.trees && a.warmth == b.warmth && a.moist == b.moist && a.sand == b.sand;
        }
        ASTRO_CHECK(same);
    }
    writeFile(1);
    ASTRO_CHECK(!SurfaceMap().Load(path));
    std::filesystem::remove(path);
}

ASTRO_TEST("Terrain/lakes have levels of their own") {
    // Flat ground 500 m up. Face 0: a tile whose left half is a lake at 480 m (palette entry 0)
    // and, beside it, a tile all inside that lake (table entry 0). The rest is land.
    std::vector<int32_t> directory(6 * 2 * 2, -1);
    directory[0] = 0;
    directory[1] = -3;
    CoastMap coast;
    coast.Assign(2, 2, 100.0, directory, {-10, 0, 10, -10, 0, 10, -10, 0, 10});
    ASTRO_CHECK(!coast.HasLevels());
    coast.AssignLevels({480.0f}, {480.0f, 0.0f, 0.0f, 0.0f}, std::vector<uint8_t>(9, 0));
    ASTRO_CHECK(coast.HasLevels());
    double level = -1.0;
    ASTRO_CHECK_NEAR(coast.Sample(FaceToDirection(0, -1.0, -0.5), &level), -1000.0, 1.0);
    ASTRO_CHECK_NEAR(level, 480.0, 1e-6);
    ASTRO_CHECK_NEAR(coast.Sample(FaceToDirection(0, 0.5, -0.5), &level), -12700.0, 1e-9);
    ASTRO_CHECK_NEAR(level, 480.0, 1e-6);
    ASTRO_CHECK_NEAR(coast.Sample(FaceToDirection(3, 0.2, 0.7), &level), 12700.0, 1e-9);
    ASTRO_CHECK_NEAR(level, 0.0, 1e-9);

    std::vector<int16_t> flat(static_cast<size_t>(kFaceCount) * 9 * 9, 5000);
    auto map = std::make_shared<HeightMap>();
    map->Assign(std::move(flat), 9, 0.1, 0.0);
    TerrainSettings s;
    s.radius = 1.0e6;
    s.hasOcean = true;
    s.easeCoast = false;
    TerrainModel world(s, map, std::make_shared<CoastMap>(coast));
    ASTRO_CHECK(world.HasLakes());
    const astro::Vec3d lake = FaceToDirection(0, -0.9, -0.5), inner = FaceToDirection(0, 0.5, -0.5);
    const astro::Vec3d shore = FaceToDirection(0, -0.2, -0.5), far = FaceToDirection(3, 0.2, 0.7);
    ASTRO_CHECK(world.IsWater(lake) && world.IsWater(inner));
    ASTRO_CHECK(world.Height(lake) < 480.0);
    ASTRO_CHECK_NEAR(world.SurfaceHeight(lake), 480.0, 1e-9);
    ASTRO_CHECK_NEAR(world.SurfaceHeight(inner), 480.0, 1e-9);
    ASTRO_CHECK(!world.IsWater(shore) && !world.IsWater(far));
    ASTRO_CHECK_NEAR(world.SurfaceHeight(shore), 500.0, 1e-6);
    ASTRO_CHECK_NEAR(world.SurfaceHeight(far), 500.0, 1e-6);
    double distance = 0.0;
    world.HeightAndShore(lake, 0.0, distance, &level);
    ASTRO_CHECK(distance < 0.0);
    ASTRO_CHECK_NEAR(level, 480.0, 1e-6);
    // Meshes put the water's surface at the lake's level.
    ChunkMesh mesh;
    BuildChunkMesh(world, {0, 2, 0, 1}, mesh);
    const astro::Vec3d corner = astro::Vec3d(mesh.positions[0], mesh.positions[1], mesh.positions[2]) + mesh.origin;
    ASTRO_CHECK_NEAR(corner.Length() - s.radius, 480.0, 0.1);  // float positions, 300 km from the chunk centre
}

ASTRO_TEST("Terrain/Earth's coast map puts shores in the right places") {
    const std::string dir = TerrainDataDir("Earth");
    TerrainInfo info;
    if (!std::filesystem::exists(dir + "/coast.bin")) {
        std::printf("  (no Earth coast map, skipped)\n");
        return;
    }
    ASTRO_CHECK(ReadTerrainInfo(dir + "/terrain.json", info));
    auto map = std::make_shared<HeightMap>();
    ASTRO_CHECK(map->Load(dir + "/heights.r16", info));
    auto coast = std::make_shared<CoastMap>();
    std::string error;
    ASTRO_CHECK(coast->Load(dir + "/coast.bin", &error));
    const double radius = astro::GetBody(astro::BodyId::Earth).meanRadius;
    TerrainModel earth(EarthTerrainSettings(radius), map, coast);
    ASTRO_CHECK(earth.HasLakes());
    struct Place {
        const char* name;
        double latitude, longitude;
        bool water;
        double low, high;  // where the water's surface is
    };
    const Place places[] = {
        {"western ocean", 0.0, -150.0, true, 0.0, 0.0}, {"Ring Sea", 38.0, -111.0, true, 0.0, 0.0}, {"Middle Sea", 38.0, 42.0, true, 0.0, 0.0},
        {"off the launch site", 28.5729, -80.2, true, 0.0, 0.0},
        {"Lakeland's lake", 53.183, -122.032, true, 62.0, 80.0}, {"the lake in crater Astrum", 53.123, -103.205, true, 378.0, 395.0},
        {"the high lake by the Twins", 69.58, 42.20, true, 505.0, 525.0}, {"Broad, a lake below the sea", 1.602, 39.54, true, -35.0, -16.0},
        {"launch site", 28.5729, -80.649, false, 0.0, 0.0}, {"Sunland's Spine", 12.0, 30.0, false, 0.0, 0.0}, {"Ring Isle", 37.0, -110.0, false, 0.0, 0.0},
        {"the foot of HighPlain, under its lakes", 24.4, 40.0, false, 0.0, 0.0},
    };
    for (const Place& place : places) {
        const astro::Vec3d d = LatLonDirection(place.latitude, place.longitude);
        const bool water = earth.IsWater(d);
        double level = 0.0;
        const double distance = coast->Sample(d, &level);
        if (water != place.water) {
            std::printf("  %s: %s, shore %.0f m, level %.1f m\n", place.name, water ? "water" : "land", distance, level);
        }
        ASTRO_CHECK(water == place.water);
        if (place.water) {
            const double surface = earth.SurfaceHeight(d);
            if (surface < place.low || surface > place.high) {
                std::printf("  %s: the water's surface is at %.1f m\n", place.name, surface);
            }
            ASTRO_CHECK(surface >= place.low && surface <= place.high);
        }
    }
    // Heights and the drawn waterline agree, and nothing steps at the shore: across the coast
    // east of the launch site, and across the crater lake.
    for (const auto& [lat0, lon0, dLat, dLon] : {std::array<double, 4>{28.4, -81.2, 0.00005, 0.0005}, std::array<double, 4>{52.983, -105.5, 0.0, 0.00128}}) {
        double steepest = 0.0;
        int waterline = 0;
        bool before = false;
        for (int i = 0; i < 4000; ++i) {
            const astro::Vec3d d = LatLonDirection(lat0 + dLat * i, lon0 + dLon * i);
            double shore = 0.0, level = 0.0;
            const double h = earth.HeightAndShore(d, 0.0, shore, &level);
            const bool wet = shore <= 0.0;
            ASTRO_CHECK(wet == (h < level));
            waterline += i > 0 && wet != before ? 1 : 0;
            before = wet;
            const double metres = 2.0 / (radius * kPi / 180.0);  // 2 m on, northwards
            const astro::Vec3d next = LatLonDirection(lat0 + dLat * i + metres, lon0 + dLon * i);
            steepest = std::max(steepest, std::fabs(earth.SurfaceHeight(next) - earth.SurfaceHeight(d)));
        }
        std::printf("  largest rise over 2 m from %.1f, %.1f: %.2f m (%d shores crossed)\n", lat0, lon0, steepest, waterline);
        ASTRO_CHECK(waterline > 0);
        ASTRO_CHECK(steepest < 6.0);
    }
    // The foot of a plateau lies far below the lakes on top: it is low land, not water up there.
    ASTRO_CHECK(earth.SurfaceHeight(LatLonDirection(24.4, 40.0)) < 300.0);
}

ASTRO_TEST("Terrain/dunes face the wind, stay in bounds, have no seam and only stand on sand") {
    constexpr double kRadius = 1274200.0;
    DuneSettings dunes;
    dunes.height = 45.0;
    dunes.spacing = 900.0;
    dunes.seed = 19;
    const astro::Vec3d place = LatLonDirection(20.0, 30.0);
    ASTRO_CHECK(DuneHeight(place, kRadius, 0.0, dunes, 0.0) == 0.0);
    ASTRO_CHECK(DuneHeight(place, kRadius, 0.05, dunes, 0.0) == 0.0);
    // Bounded, and the same every time.
    std::mt19937 rng(5);
    double highest = 0.0, lowest = 1e9;
    for (int i = 0; i < 3000; ++i) {
        astro::Vec3d d = RandomDirection(rng);
        d = astro::Vec3d(d.x, d.y, d.z * 0.7).Normalized();
        const double h = DuneHeight(d, kRadius, 1.0, dunes, 0.0);
        ASTRO_CHECK(h == DuneHeight(d, kRadius, 1.0, dunes, 0.0));
        highest = std::max(highest, h);
        lowest = std::min(lowest, h);
    }
    std::printf("  dunes on deep sand: %.1f to %.1f m\n", lowest, highest);
    ASTRO_CHECK(lowest >= 0.0 && highest <= 1.6 * dunes.height && highest > 0.8 * dunes.height);
    // The trades carry the sand west, the westerlies east.
    ASTRO_CHECK(astro::Dot(DuneWind(place), astro::Vec3d(-std::sin(30.0 * kPi / 180.0), std::cos(30.0 * kPi / 180.0), 0.0)) < -0.8);
    ASTRO_CHECK(astro::Dot(DuneWind(LatLonDirection(-42.0, 30.0)), astro::Vec3d(-std::sin(30.0 * kPi / 180.0), std::cos(30.0 * kPi / 180.0), 0.0)) > 0.8);
    // Walking downwind: long gentle climbs and short steep drops (the slip faces, at about 32 degrees).
    for (const double latitude : {20.0, -42.0}) {
        const astro::Vec3d start = LatLonDirection(latitude, 30.0);
        const astro::Vec3d wind = DuneWind(start);
        double up = 0.0, down = 0.0, sumFine = 0.0, sumCoarse = 0.0, fineLow = 1e9, fineHigh = -1e9, coarseLow = 1e9, coarseHigh = -1e9;
        double last = DuneHeight(start, kRadius, 1.0, dunes, 0.0);
        constexpr int kSteps = 3000;
        for (int k = 1; k <= kSteps; ++k) {
            const astro::Vec3d d = (start + wind * (2.0 * k / kRadius)).Normalized();
            const double h = DuneHeight(d, kRadius, 1.0, dunes, 0.0);
            up = std::max(up, (h - last) / 2.0);
            down = std::max(down, (last - h) / 2.0);
            last = h;
            const double coarse = DuneHeight(d, kRadius, 1.0, dunes, 900.0);
            sumFine += h;
            sumCoarse += coarse;
            fineLow = std::min(fineLow, h);
            fineHigh = std::max(fineHigh, h);
            coarseLow = std::min(coarseLow, coarse);
            coarseHigh = std::max(coarseHigh, coarse);
        }
        std::printf("  downwind at %.0f deg: steepest climb %.2f, steepest drop %.2f; fine %.1f-%.1f m (mean %.1f), coarse %.1f-%.1f m (mean %.1f)\n",
            latitude, up, down, fineLow, fineHigh, sumFine / kSteps, coarseLow, coarseHigh, sumCoarse / kSteps);
        ASTRO_CHECK(down > 0.4 && down < 0.85 && up < 0.4 && down > 1.8 * up);
        // Seen coarser than a dune, the dunes are their mean: no bumps, about as high on average.
        ASTRO_CHECK(coarseHigh - coarseLow < 0.3 * (fineHigh - fineLow));
        ASTRO_CHECK(std::fabs(sumCoarse - sumFine) < 0.25 * sumFine);
    }
    // Nothing steps where the longitude wraps.
    double jump = 0.0, previous = DuneHeight(LatLonDirection(25.0, 179.98), kRadius, 1.0, dunes, 0.0);
    for (int k = 1; k <= 400; ++k) {
        const double h = DuneHeight(LatLonDirection(25.0, 179.98 + 0.0001 * k), kRadius, 1.0, dunes, 0.0);
        jump = std::max(jump, std::fabs(h - previous));
        previous = h;
    }
    ASTRO_CHECK(jump < 2.5);  // 0.0001 degree is about 2 m here
    // In a terrain model: dunes where the surface map has sand, none where it hasn't.
    TerrainSettings settings;
    settings.radius = kRadius;
    settings.dunes = dunes;
    for (const uint8_t sand : {uint8_t(0), uint8_t(255)}) {
        std::vector<uint8_t> samples(6 * 2 * 2 * 4, 0);
        for (size_t i = 3; i < samples.size(); i += 4) {
            samples[i] = sand;
        }
        auto map = std::make_shared<SurfaceMap>();
        map->Assign(2, samples);
        const TerrainModel model(settings, nullptr, nullptr, map);
        double most = 0.0;
        for (int k = 0; k < 500; ++k) {
            most = std::max(most, model.Height((place + astro::Vec3d(1.0, 0.0, 0.0) * (3.0 * k / kRadius)).Normalized()));
        }
        ASTRO_CHECK(sand == 0 ? most == 0.0 : most > 10.0);
        ASTRO_CHECK(model.MaxSurfaceHeight() >= (sand == 0 ? 0.0 : most));
    }
}

ASTRO_TEST("Terrain/no trenches run along the home planet's cube edges") {
    // The generator once started each finer grid from strips that were flat across the cube's edges,
    // and rivers cut straight trenches down all twelve of them. Along each edge, how far the ground
    // lies below the ground two cells to either side, against lines 32 cells inside (the same country):
    // a trench is lower than its sides far more often than higher.
    const std::string dir = TerrainDataDir("Earth");
    TerrainInfo info;
    if (!std::filesystem::exists(dir + "/terrain.json")) {
        std::printf("  (no Earth heights, skipped)\n");
        return;
    }
    ASTRO_CHECK(ReadTerrainInfo(dir + "/terrain.json", info));
    auto map = std::make_shared<HeightMap>();
    ASTRO_CHECK(map->Load(dir + "/heights.r16", info));
    const TerrainModel earth(EarthTerrainSettings(astro::GetBody(astro::BodyId::Earth).meanRadius), map);
    const double step = 2.0 * earth.DataSpacing() / earth.Radius();
    struct Tally {
        int points = 0, deep = 0, high = 0;
        double sum = 0.0;
    };
    auto measure = [&](int face, bool alongU, double fixed, Tally& tally) {
        for (int k = 0; k < 4000; ++k) {
            const double t = -0.98 + 1.96 * (k + 0.5) / 4000.0;
            const double u = alongU ? t : fixed, v = alongU ? fixed : t;
            const astro::Vec3d d = FaceToDirection(face, u, v);
            const astro::Vec3d next = FaceToDirection(face, alongU ? u + 1e-4 : u, alongU ? v : v + 1e-4);
            const astro::Vec3d across = astro::Cross(d, (next - d).Normalized()).Normalized();
            const double here = earth.DataHeight(d);
            if (here <= 5.0) {
                continue;  // the sea and the shore
            }
            const double sides = 0.5 * (earth.DataHeight((d + across * step).Normalized()) + earth.DataHeight((d - across * step).Normalized()));
            const double below = sides - here;
            ++tally.points;
            tally.sum += below;
            tally.deep += below > 15.0 ? 1 : 0;
            tally.high += below < -15.0 ? 1 : 0;
        }
    };
    Tally edges, inside;
    const double in = 32.0 * 2.0 / (map->Resolution() - 1);
    for (int face = 0; face < kFaceCount; ++face) {
        for (const double side : {-1.0, 1.0}) {
            measure(face, true, side, edges);
            measure(face, false, side, edges);
            measure(face, true, side * (1.0 - in), inside);
            measure(face, false, side * (1.0 - in), inside);
        }
    }
    auto share = [](int count, const Tally& tally) { return static_cast<double>(count) / std::max(tally.points, 1); };
    const double edgeMean = edges.sum / std::max(edges.points, 1), insideMean = inside.sum / std::max(inside.points, 1);
    std::printf("  on land, below their sides: edges %d points, %.1f m on average, %.1f%% lower by 15 m, %.1f%% higher; "
                "32 cells in %.1f m, %.1f%% lower, %.1f%% higher\n",
        edges.points, edgeMean, 100.0 * share(edges.deep, edges), 100.0 * share(edges.high, edges), insideMean,
        100.0 * share(inside.deep, inside), 100.0 * share(inside.high, inside));
    ASTRO_CHECK(edges.points > 5000 && inside.points > 5000);
    ASTRO_CHECK(edgeMean < insideMean + 2.0);
    ASTRO_CHECK(share(edges.deep, edges) < 1.3 * share(edges.high, edges) + 0.01);
    ASTRO_CHECK(share(edges.deep, edges) < 1.5 * share(inside.deep, inside) + 0.01);
}

ASTRO_TEST("Terrain/no land of the home planet lies under the water of another basin") {
    // Over the whole planet: land keeps the height of the data (give or take the fine detail), and
    // no lake stands deeper than the deepest one in the layout. Water put where only the level of
    // the nearest water says so (a plateau's lakes over the country at its foot) breaks both.
    const std::string dir = TerrainDataDir("Earth");
    TerrainInfo info;
    if (!std::filesystem::exists(dir + "/coast.bin")) {
        std::printf("  (no Earth coast map, skipped)\n");
        return;
    }
    ASTRO_CHECK(ReadTerrainInfo(dir + "/terrain.json", info));
    auto map = std::make_shared<HeightMap>();
    ASTRO_CHECK(map->Load(dir + "/heights.r16", info));
    auto coast = std::make_shared<CoastMap>();
    ASTRO_CHECK(coast->Load(dir + "/coast.bin"));
    const TerrainModel earth(EarthTerrainSettings(astro::GetBody(astro::BodyId::Earth).meanRadius), map, coast);
    constexpr int kPoints = 1000000;
    int land = 0, lakes = 0, lifted = 0, deep = 0, onLevel = 0;
    double worstLift = 0.0, worstDepth = 0.0;
    for (int i = 0; i < kPoints; ++i) {
        // A Fibonacci sphere: evenly spread, the same points every run.
        const double z = 1.0 - (2.0 * i + 1.0) / kPoints, r = std::sqrt(1.0 - z * z), a = i * 2.39996322972865332;
        const astro::Vec3d d(r * std::cos(a), r * std::sin(a), z);
        double shore = 0.0, level = 0.0;
        const double height = earth.HeightAndShore(d, 500.0, shore, &level);
        const double data = earth.DataHeight(d);
        if (shore > 0.0) {
            ++land;
            const double lift = height - data;
            worstLift = std::max(worstLift, lift);
            lifted += lift > 800.0 ? 1 : 0;  // the fine detail adds up to about 450 m on the highest peaks
            // Land held just over a lake's level although the data lies far below it, away from the
            // shore (along it the land is kept above the water on purpose): a flat table at the level
            // of a lake it does not touch, with cliffs round it.
            if (level != 0.0 && shore > 600.0 && height - level < 5.5 && data < level - 100.0) {
                if (onLevel++ < 5) {
                    const astro::LatLonAlt at = astro::BodyFixedToLatLonAlt(d, 1.0);
                    std::printf("  lifted onto a lake's level (%.0f m, data %.0f m) at %.3f, %.3f\n", level, data,
                                at.latitude * 180.0 / kPi, at.longitude * 180.0 / kPi);
                }
            }
        } else if (level != 0.0) {
            ++lakes;
            worstDepth = std::max(worstDepth, level - data);
            deep += level - data > 1500.0 ? 1 : 0;
        }
    }
    std::printf("  %d points on land, %d on lakes: land at most %.0f m over the data, lakes at most %.0f m deep\n", land, lakes, worstLift, worstDepth);
    ASTRO_CHECK(land > kPoints / 4 && lakes > 100);
    ASTRO_CHECK(lifted == 0);
    ASTRO_CHECK(deep == 0);
    std::printf("  %d land points held at a lake's level far above the data\n", onLevel);
    ASTRO_CHECK(onLevel == 0);
    // The table that stood 770 m over the foothills of the southern Fjord Alps, at the level of a lake 1417 m up.
    const astro::Vec3d table = LatLonDirection(-41.979, -148.860);
    ASTRO_CHECK(std::fabs(earth.SurfaceHeight(table, 30.0) - earth.DataHeight(table)) < 200.0);
}
