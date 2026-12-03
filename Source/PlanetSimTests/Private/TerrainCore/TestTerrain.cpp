#include "TestFramework.h"

#include "Astro/SolarSystem.h"
#include "Terrain/CubeSphere.h"
#include "Terrain/HeightMap.h"
#include "Terrain/Noise.h"
#include "Terrain/Quadtree.h"
#include "Terrain/Terrain.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <random>
#include <string>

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

ASTRO_TEST("Terrain/Earth data has oceans and mountains in the right places") {
    const std::string dir = TerrainDataDir("Earth");
    TerrainInfo info;
    if (!std::filesystem::exists(dir + "/terrain.json")) {
        std::printf("  (no Earth terrain data, skipped)\n");
        return;
    }
    ASTRO_CHECK(ReadTerrainInfo(dir + "/terrain.json", info));
    auto map = std::make_shared<HeightMap>();
    ASTRO_CHECK(map->Load(dir + "/heights.r16", info));
    TerrainModel earth(EarthTerrainSettings(6371000.0), map);
    ASTRO_CHECK(earth.IsWater(LatLonDirection(0.0, -30.0)));        // mid-Atlantic
    ASTRO_CHECK(earth.IsWater(LatLonDirection(-30.0, 80.0)));       // Indian Ocean
    ASTRO_CHECK(!earth.IsWater(LatLonDirection(48.0, 10.0)));       // Bavaria
    ASTRO_CHECK(earth.DataHeight(LatLonDirection(27.9881, 86.925)) > 5000.0);  // the Himalaya
    ASTRO_CHECK(earth.DataHeight(LatLonDirection(11.35, 142.2)) < -8000.0);    // the Mariana Trench
    ASTRO_CHECK(earth.SurfaceHeight(LatLonDirection(0.0, -30.0)) == 0.0);      // sea level over water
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
    TerrainModel earth(EarthTerrainSettings(6371000.0), map, coast);
    struct Place {
        const char* name;
        double latitude, longitude;
        bool water;
    };
    const Place places[] = {
        {"mid-Atlantic", 0.0, -30.0, true}, {"Tongue of the Ocean, Bahamas", 24.5, -77.5, true}, {"Aegean", 38.5, 25.0, true},
        {"Adriatic", 43.0, 15.5, true}, {"Gulf of Mexico off Tampa", 27.5, -84.0, true}, {"off the Amazon", 3.0, -48.0, true},
        {"Bavaria", 48.0, 10.0, false}, {"Orlando", 28.5, -81.4, false}, {"Corsica", 42.1, 9.1, false}, {"Crete", 35.2, 24.9, false},
        // Below sea level, yet dry: the height data alone would flood these.
        {"Dutch polders", 52.4, 5.6, false}, {"Death Valley", 36.25, -116.85, false}, {"Danakil", 14.0, 40.4, false},
    };
    for (const Place& place : places) {
        const astro::Vec3d d = LatLonDirection(place.latitude, place.longitude);
        const bool water = earth.IsWater(d);
        if (water != place.water) {
            std::printf("  %s: %s, coast distance %.0f m\n", place.name, water ? "water" : "land", coast->Sample(d));
        }
        ASTRO_CHECK(water == place.water);
    }
    // Heights and the drawn waterline agree, and nothing steps at the shore.
    double steepest = 0.0;
    for (int i = 0; i < 4000; ++i) {
        const astro::Vec3d d = LatLonDirection(36.0 + 0.001 * i, 24.0 + 0.0007 * i);  // across the Aegean
        double shore = 0.0;
        const double h = earth.HeightAndShore(d, 0.0, shore);
        ASTRO_CHECK((shore <= 0.0) == (h < 0.0));
        const astro::Vec3d next = LatLonDirection(36.0 + 0.001 * i + 0.00002, 24.0 + 0.0007 * i);  // 2 m on
        steepest = std::max(steepest, std::fabs(earth.SurfaceHeight(next) - earth.SurfaceHeight(d)));
    }
    std::printf("  largest rise over 2 m across the Aegean: %.2f m\n", steepest);
    ASTRO_CHECK(steepest < 6.0);
}
