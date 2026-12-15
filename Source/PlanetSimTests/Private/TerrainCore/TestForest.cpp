#include "TestFramework.h"

#include "Astro/SolarSystem.h"
#include "Terrain/CubeSphere.h"
#include "Terrain/Forest.h"
#include "Terrain/HeightMap.h"
#include "Terrain/SurfaceMap.h"
#include "Terrain/Terrain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <set>
#include <string>

using namespace terrain;

namespace {

constexpr double kForestPi = 3.14159265358979323846;

astro::Vec3d ForestDirection(double latDeg, double lonDeg) {
    return astro::LatLonAltToBodyFixed(latDeg * kForestPi / 180.0, lonDeg * kForestPi / 180.0, 0.0, 1.0);
}

ChunkKey TileAt(const astro::Vec3d& direction, const ForestSettings& settings) {
    const FacePoint p = DirectionToFace(direction);
    const int count = 1 << settings.tileLevel;
    ChunkKey key;
    key.face = p.face;
    key.level = settings.tileLevel;
    key.x = std::min(count - 1, static_cast<int>((p.u + 1.0) * 0.5 * count));
    key.y = std::min(count - 1, static_cast<int>((p.v + 1.0) * 0.5 * count));
    return key;
}

// The home planet as the game has it, or nothing (no data in this checkout).
std::shared_ptr<const TerrainModel> HomePlanet() {
    const std::filesystem::path root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path().parent_path();
    const std::string dir = (root / "Data" / "Terrain" / "Earth").string();
    if (!std::filesystem::exists(dir + "/surface.bin")) {
        return nullptr;
    }
    TerrainInfo info;
    auto map = std::make_shared<HeightMap>();
    auto coast = std::make_shared<CoastMap>();
    auto surface = std::make_shared<SurfaceMap>();
    if (!ReadTerrainInfo(dir + "/terrain.json", info) || !map->Load(dir + "/heights.r16", info) || !coast->Load(dir + "/coast.bin") ||
        !surface->Load(dir + "/surface.bin")) {
        return nullptr;
    }
    // The launch pad's flattened disc, as the game adds it (TerrainSubsystem).
    TerrainSettings settings = EarthTerrainSettings(astro::GetBody(astro::BodyId::Earth).meanRadius);
    FlatSite pad;
    pad.direction = ForestDirection(28.5729, -80.649);
    pad.radius = 900.0;
    pad.blendRadius = 2200.0;
    settings.flatSites.push_back(pad);
    return std::make_shared<TerrainModel>(settings, map, coast, surface);
}

}  // namespace

ASTRO_TEST("Forest/trees follow the surface map's cover and climate, the same every time") {
    // A planet with no relief and no water, whose surface map is one of four climates by quadrant.
    const double radius = 1274200.0;
    TerrainSettings settings = GenericTerrainSettings(radius, false);
    settings.detail.amplitude = 0.0;
    settings.ridges.amplitude = 0.0;
    const int size = 64;
    std::vector<uint8_t> samples(static_cast<size_t>(6 * size * size * 4));
    for (int f = 0; f < 6; ++f) {
        for (int j = 0; j < size; ++j) {
            for (int i = 0; i < size; ++i) {
                uint8_t* s = &samples[((static_cast<size_t>(f) * size + j) * size + i) * 4];
                const bool warm = i >= size / 2, wet = j >= size / 2;
                s[0] = f == 0 ? 255 : f == 1 ? 0 : 128;           // trees: full, none, half
                s[1] = static_cast<uint8_t>(warm ? 250 : 80);      // warmth: 29 C or -4 C
                s[2] = static_cast<uint8_t>(wet ? 200 : 40);       // moisture: 1.57 or 0.31
                s[3] = 0;
            }
        }
    }
    auto surface = std::make_shared<SurfaceMap>();
    surface->Assign(size, samples);
    const TerrainModel model(settings, nullptr, nullptr, surface);
    ForestSettings forest;

    auto scatter = [&](const astro::Vec3d& direction) {
        ForestTile tile;
        ScatterTrees(model, TileAt(direction, forest), forest, tile);
        return tile;
    };
    const astro::Vec3d fullCold = FaceToDirection(0, -0.5, 0.5), fullWarmWet = FaceToDirection(0, 0.5, 0.5), fullWarmDry = FaceToDirection(0, 0.5, -0.5);
    const ForestTile cold = scatter(fullCold), wet = scatter(fullWarmWet), dry = scatter(fullWarmDry);
    const ForestTile none = scatter(FaceToDirection(1, 0.3, 0.3)), half = scatter(FaceToDirection(2, -0.5, -0.5));
    std::printf("  trees in a tile: cold forest %zu, warm and wet %zu, warm and dry %zu, half cover %zu, none %zu\n",
                cold.trees.size(), wet.trees.size(), dry.trees.size(), half.trees.size(), none.trees.size());
    ASTRO_CHECK(none.trees.empty());
    ASTRO_CHECK(cold.trees.size() > 3000);
    ASTRO_CHECK(half.trees.size() > cold.trees.size() / 5 && half.trees.size() < cold.trees.size() * 3 / 4);

    // Shares among the trees (the undergrowth under them aside).
    auto share = [](const ForestTile& tile, std::initializer_list<TreeKind> kinds) {
        size_t n = 0, all = 0;
        for (const TreeInstance& t : tile.trees) {
            all += IsUndergrowth(t.kind) ? 0 : 1;
            for (TreeKind k : kinds) {
                n += t.kind == k ? 1 : 0;
            }
        }
        return all == 0 ? 0.0 : static_cast<double>(n) / static_cast<double>(all);
    };
    auto count = [](const ForestTile& tile, TreeKind kind) {
        size_t n = 0;
        for (const TreeInstance& t : tile.trees) {
            n += t.kind == kind ? 1 : 0;
        }
        return n;
    };
    ASTRO_CHECK(share(cold, {TreeKind::Spruce, TreeKind::Birch, TreeKind::Pine}) > 0.6);
    ASTRO_CHECK(share(wet, {TreeKind::Rainforest, TreeKind::Palm}) > 0.6);
    ASTRO_CHECK(share(dry, {TreeKind::Acacia, TreeKind::Bush, TreeKind::Rainforest, TreeKind::Palm, TreeKind::Oak}) > 0.9);
    ASTRO_CHECK(share(cold, {TreeKind::Rainforest, TreeKind::Palm, TreeKind::Acacia}) == 0.0);
    // Ferns thick under the wet tropical forest, none in the dry or the frost.
    std::printf("  ferns: warm and wet %zu, warm and dry %zu, cold %zu\n", count(wet, TreeKind::Fern), count(dry, TreeKind::Fern), count(cold, TreeKind::Fern));
    ASTRO_CHECK(count(wet, TreeKind::Fern) > 3000);
    ASTRO_CHECK(count(dry, TreeKind::Fern) == 0 && count(cold, TreeKind::Fern) == 0);
    // Young trees under the wet tropical canopy only.
    std::printf("  saplings: warm and wet %zu, warm and dry %zu, cold %zu\n", count(wet, TreeKind::Sapling), count(dry, TreeKind::Sapling),
                count(cold, TreeKind::Sapling));
    ASTRO_CHECK(count(wet, TreeKind::Sapling) > 2000);
    ASTRO_CHECK(count(dry, TreeKind::Sapling) == 0 && count(cold, TreeKind::Sapling) == 0);
    // Both models of a kind, about half each, and heights that differ.
    size_t second = 0;
    float shortest = 10.0f, tallest = 0.0f;
    for (const TreeInstance& t : wet.trees) {
        second += t.variant == 1 ? 1 : 0;
        shortest = std::min(shortest, t.stretch);
        tallest = std::max(tallest, t.stretch);
    }
    ASTRO_CHECK(second > wet.trees.size() * 2 / 5 && second < wet.trees.size() * 3 / 5);
    ASTRO_CHECK(shortest >= 0.85f && tallest <= 1.17f && tallest - shortest > 0.25f);
    // The fern layer on its own (as the game scatters it): finer tiles, ferns only, as thick.
    ForestSettings fernLayer = forest;
    fernLayer.trees = false;
    fernLayer.tileLevel = forest.tileLevel + 2;
    fernLayer.cellsPerTile = forest.cellsPerTile / 4;
    ForestTile ferns;
    ScatterTrees(model, TileAt(fullWarmWet, fernLayer), fernLayer, ferns);
    std::printf("  fern layer: %zu in a tile a sixteenth the size\n", ferns.trees.size());
    ASTRO_CHECK(count(ferns, TreeKind::Fern) + count(ferns, TreeKind::Sapling) == ferns.trees.size());
    ASTRO_CHECK(count(ferns, TreeKind::Fern) * 16 > count(wet, TreeKind::Fern) * 7 / 10 && count(ferns, TreeKind::Fern) * 16 < count(wet, TreeKind::Fern) * 13 / 10);

    // The same trees on every visit, all inside the tile, standing on the ground.
    const ForestTile again = scatter(fullCold);
    ASTRO_CHECK(again.trees.size() == cold.trees.size());
    bool same = again.trees.size() == cold.trees.size(), inside = true, grounded = true;
    const ChunkBounds bounds = ComputeChunkBounds(cold.key, radius, 0.0, 0.0);
    double cornerReach = 0.0;  // from the tile's middle to its furthest corner
    for (int c = 0; c < 4; ++c) {
        cornerReach = std::max(cornerReach, astro::Distance(cold.origin, FaceToDirection(cold.key.face, bounds.u0 + (c & 1) * bounds.size, bounds.v0 + (c >> 1) * bounds.size) * radius));
    }
    for (size_t k = 0; k < cold.trees.size() && same; ++k) {
        const TreeInstance& a = cold.trees[k];
        const TreeInstance& b = again.trees[k];
        same = a.x == b.x && a.y == b.y && a.z == b.z && a.kind == b.kind && a.yaw == b.yaw && a.scale == b.scale;
        const astro::Vec3d p = cold.origin + astro::Vec3d(a.x, a.y, a.z);
        inside = inside && astro::Distance(p, cold.origin) < cornerReach + 1.0;
        grounded = grounded && std::fabs(p.Length() - radius) < 0.5;
    }
    double farthest = 0.0;
    for (const TreeInstance& t : cold.trees) {
        farthest = std::max(farthest, astro::Vec3d(t.x, t.y, t.z).Length());
    }
    std::printf("  farthest tree %.0f m from the tile's middle (its corners %.0f m)\n", farthest, cornerReach);
    ASTRO_CHECK(same);
    ASTRO_CHECK(inside);
    ASTRO_CHECK(grounded);

    // The tiles round a point cover a disc of the reach, also over a cube edge.
    const astro::Vec3d corner = FaceToDirection(0, 0.999, 0.0) * radius;
    const std::vector<ChunkKey> keys = TilesNear(corner, radius, 2500.0, forest);
    std::set<int> faces;
    for (const ChunkKey& k : keys) {
        faces.insert(k.face);
        ASTRO_CHECK(k.level == forest.tileLevel);
    }
    std::printf("  %zu tiles within 2.5 km of a point by a cube edge, on %zu faces\n", keys.size(), faces.size());
    ASTRO_CHECK(faces.size() == 2);
    ASTRO_CHECK(keys.size() > 20 && keys.size() < 80);
}

ASTRO_TEST("Forest/the home planet's trees keep out of water, off the launch site and off cliffs") {
    const std::shared_ptr<const TerrainModel> home = HomePlanet();
    if (!home) {
        std::printf("  (no home planet data, skipped)\n");
        return;
    }
    ForestSettings forest;
    struct Place {
        const char* name;
        double latitude, longitude;
        size_t least, most;  // trees in the tile there
    };
    const Place places[] = {
        {"the hills at 2 S 23 E", -2.0, 23.0, 2000, 60000},
        {"the taiga at 47.6 S 75.6 W", -47.6, -75.6, 2000, 60000},
        {"the forest on the Table at 29.15 S 57 W", -29.15, -57.0, 2000, 60000},
        {"the launch site", 28.5729, -80.649, 0, 0},
        {"the dune sea", -23.1, -63.4, 0, 50},
        {"the sea", 0.0, -30.0, 0, 0},
    };
    std::array<size_t, static_cast<size_t>(TreeKind::Count)> kinds{};
    for (const Place& place : places) {
        ForestTile tile;
        ScatterTrees(*home, TileAt(ForestDirection(place.latitude, place.longitude), forest), forest, tile);
        size_t wet = 0, steep = 0;
        for (const TreeInstance& t : tile.trees) {
            kinds[static_cast<size_t>(t.kind)]++;
            const astro::Vec3d d = (tile.origin + astro::Vec3d(t.x, t.y, t.z)).Normalized();
            double shore = 0.0;
            home->HeightAndShore(d, 2.0, shore);
            wet += shore < 3.0 ? 1 : 0;
            const astro::Vec3d n = home->Normal(d, 4.0, 2.0);
            steep += astro::Dot(n, d) < 0.7 ? 1 : 0;  // about 45 degrees
        }
        double centreShore = 0.0;
        const double centreHeight = home->HeightAndShore(ForestDirection(place.latitude, place.longitude), 2.0, centreShore);
        std::printf("  %s: %zu trees, %zu by the water, %zu on slopes over 45 degrees (ground %.0f m, %.0f m from water)\n", place.name, tile.trees.size(), wet, steep, centreHeight, centreShore);
        ASTRO_CHECK(tile.trees.size() >= place.least && tile.trees.size() <= place.most);
        ASTRO_CHECK(wet == 0);
        ASTRO_CHECK(steep <= tile.trees.size() / 50);
    }
    std::printf("  kinds:");
    for (size_t k = 0; k < kinds.size(); ++k) {
        std::printf(" %s %zu", TreeKindName(static_cast<TreeKind>(k)), kinds[k]);
    }
    std::printf("\n");
}
