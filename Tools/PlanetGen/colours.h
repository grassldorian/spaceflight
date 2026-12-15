// planetgen: what the planet looks like from above: plants by warmth and water, bare ground, rock,
// snow, the shallows of the sea; and the lights of its towns.
#pragma once

#include "grid.h"

struct Colour {
    double r = 0, g = 0, b = 0;  // sRGB, 0..255
};
inline Colour Mix(const Colour& a, const Colour& b, double t) { return {Mix(a.r, b.r, t), Mix(a.g, b.g, t), Mix(a.b, b.b, t)}; }

// How much of a place is under ice all year, [0, 1].
inline double IceCover(const Climate& climate, const Vec3d& d, double height, uint32_t seed) {
    const Vec3d km = d * gRadiusKm;
    const double wander = 1.6 * Fbm(km, 160.0, 4, 0.5, seed + 91) + 0.8 * Fbm(km, 14.0, 4, 0.5, seed + 92);
    const double mean = climate.Mean(d, height) + wander;
    const double summer = mean + climate.Swing(d);
    return std::max(Smooth(-13.0, -15.0, mean), Smooth(1.5, -2.0, summer) * Smooth(200.0, 1200.0, height));
}

// Sea ice: thick near the poles, broken up towards its edge.
inline bool IsSeaIce(const Climate& climate, const Vec3d& d, uint32_t seed) {
    const Vec3d km = d * gRadiusKm;
    const double cold = -12.5 - climate.Mean(d, 0.0) + 2.0 * Fbm(km, 380.0, 5, 0.5, seed + 93);
    if (cold < -0.8) {
        return false;
    }
    return cold > 2.2 || cold + 2.6 * Fbm(km, 26.0, 6, 0.62, seed + 94) > 0.6;
}

struct Place {
    double height = 0.0;  // m; a lake's or the sea's bed
    double slope = 0.0;   // m per m
    double hollow = 0.0;  // m below (positive) or above its surroundings
    double water = -1.0;  // depth of the sea or a lake, m; negative: dry
    bool lake = false;
    double river = 0.0;   // km2 of catchment of the biggest river close by
    double onRiver = 0.0; // share of this cell its water covers
};

// What grows on a place and what it is made of, for the ground's textures, the trees and the dunes
// in the game (surface.rgba8, a byte each).
struct Cover {
    double trees = 0.0;   // share of the ground under trees, 0..1
    double warmth = 0.0;  // annual mean, C (which trees: conifers, broadleaf, tropical)
    double moist = 0.0;   // rain against what warmth takes up: under 0.25 desert, over 1 wet
    double sand = 0.0;    // share of loose sand (dune seas), 0..1
};

class Painter {
public:
    Painter(const Layout& layout, const Climate& climate) : layout_(layout), climate_(climate) {}

    Colour At(const Vec3d& d, const Place& p, Cover* cover = nullptr) const {
        const Vec3d km = d * gRadiusKm;
        const uint32_t s = layout_.seed;
        const double broad = Fbm(km, 70.0, 5, 0.55, s + 101), fine = Fbm(km, 7.0, 4, 0.6, s + 102);
        if (p.water >= 0.0) {
            if (cover) {
                *cover = Cover{0.0, climate_.Mean(d, 0.0), 2.0, 0.0};
            }
            return Water(d, km, p, broad);
        }
        const double mean = climate_.Mean(d, p.height) + 1.3 * broad + 0.9 * fine;
        const double swing = climate_.Swing(d), summer = mean + swing;
        double moist = climate_.Rain(d) * std::exp(0.5 * broad + 0.35 * fine) / std::max(140.0, 46.0 * (std::max(mean, -4.0) + 7.0));
        moist *= 1.0 + 0.25 * std::clamp(p.hollow / 40.0, -1.0, 1.0);  // valleys keep their water
        moist += (0.75 + 0.3 * fine) * Smooth(1500.0, 60000.0, p.river);

        // Bare ground.
        double red = Smooth(0.0, 0.45, Fbm(km, 900.0, 3, 0.5, s + 103));
        for (const Blob& plateau : layout_.plateaus) {
            red = std::max(red, Smooth(-0.35, 0.2, plateau.Inside(d) / plateau.radius + 0.2 * broad));
        }
        const Colour sand{206, 176, 128}, stony{146, 116, 82}, rust{140, 80, 49}, darkRock{104, 92, 80};
        Colour soil = Mix(stony, rust, red);
        // Dune seas in the driest basins, on gentle ground.
        const double dunes = Smooth(Option("dunewet", 0.30), 0.10, moist) * Smooth(0.06, 0.015, p.slope) * Smooth(-0.3, 0.15, Fbm(km, 240.0, 4, 0.5, s + 104));
        soil = Mix(soil, Mix(sand, Colour{186, 122, 76}, 0.7 * red), dunes);
        soil = Mix(soil, Colour{214, 200, 172}, 0.6 * Smooth(0.35, 0.1, moist) * Smooth(30.0, 90.0, p.hollow));  // pans
        // Layered rock on dry slopes.
        soil = Mix(soil, Mix(soil, Colour{176, 120, 84}, 0.8), 0.5 * red * (0.5 + 0.5 * std::sin(p.height / 46.0 + 2.0 * broad)) * Smooth(0.01, 0.06, p.slope));

        // Plants: grass, then trees, by warmth.
        const double hot = Smooth(15.0, 23.0, mean), cool = Smooth(8.0, 1.0, mean);
        const Colour steppe = Mix(Colour{104, 92, 56}, Colour{108, 88, 50}, hot);
        const Colour meadow = Mix(Mix(Colour{74, 80, 38}, Colour{66, 70, 32}, hot), Colour{88, 88, 52}, cool);
        Colour grass = Mix(steppe, meadow, Smooth(0.4, 0.85, moist));
        const Colour wood = Mix(Mix(Colour{44, 56, 24}, Colour{28, 43, 14}, hot), Colour{36, 47, 27}, cool);
        const double trees = Smooth(0.62, 1.05, moist + 0.22 * fine) * Smooth(8.0, 11.5, summer + fine) * Smooth(1.0, 0.45, p.slope);
        Colour ground = Mix(grass, wood, 0.94 * trees);
        ground = Mix(ground, Colour{102, 96, 70}, Smooth(11.0, 7.0, summer));                    // tundra, high meadows
        ground = Mix(soil, ground, Smooth(0.10, 0.42, moist));

        // Rock where it is steep or high, then snow.
        const double rock = std::max(Smooth(0.35, 0.75, p.slope + 0.1 * fine), Smooth(6.5, 2.5, summer));
        ground = Mix(ground, Mix(Mix(darkRock, Colour{128, 120, 110}, Smooth(-0.4, 0.4, broad)), soil, 0.35), 0.85 * rock);
        const double shade = 1.0 + 0.10 * fine - 0.12 * std::clamp(p.hollow / 60.0, -1.0, 1.0);
        ground = {ground.r * shade, ground.g * shade, ground.b * shade};
        ground = Mix(ground, Colour{30, 44, 44}, 0.75 * std::min(p.onRiver, 1.0));
        double snow = IceCover(climate_, d, p.height, s);
        snow = std::max(snow, 0.75 * Smooth(-8.0, -13.0, mean) * Smooth(0.7, 0.3, trees));
        snow *= 1.0 - 0.75 * Smooth(0.55, 1.0, p.slope + 0.1 * fine);
        const double old = 1.0 - 0.05 * Smooth(0.0, 0.4, broad) - 0.04 * std::fabs(fine);
        if (cover) {
            // The same shares as the colour above: plants where it is wet enough, under rock, river and snow.
            const double green = Smooth(0.10, 0.42, moist), open = (1.0 - 0.85 * rock) * (1.0 - snow);
            cover->trees = 0.94 * trees * green * (1.0 - Smooth(11.0, 7.0, summer)) * open * (1.0 - 0.75 * std::min(p.onRiver, 1.0));
            cover->warmth = mean;
            cover->moist = moist;
            cover->sand = dunes * (1.0 - green) * open;
        }
        return Mix(ground, Colour{238 * old, 242 * old, 246}, snow);
    }

    // 0..1: how many people live here: along mild coasts and rivers, on gentle ground.
    double Welcome(const Vec3d& d, const Place& p, double toWaterKm) const {
        if (p.water >= 0.0) {
            return 0.0;
        }
        const double mean = climate_.Mean(d, p.height);
        const double moist = climate_.Rain(d) / std::max(140.0, 46.0 * (std::max(mean, -4.0) + 7.0));
        double good = Smooth(-2.0, 8.0, mean) * Smooth(29.0, 24.0, mean) * Smooth(0.15, 0.5, moist + Smooth(3000.0, 60000.0, p.river));
        good *= Mix(1.0, 0.35, Smooth(1.2, 2.2, moist) * Smooth(18.0, 24.0, mean));  // jungle
        good *= Smooth(0.14, 0.02, p.slope) * Smooth(2600.0, 900.0, p.height);
        return good * (0.12 + 0.88 * std::max(std::exp(-toWaterKm / 14.0), Smooth(4000.0, 80000.0, p.river)));
    }

private:
    Colour Water(const Vec3d& d, const Vec3d& km, const Place& p, double broad) const {
        const double mean = climate_.Mean(d, 0.0);
        if (p.lake) {
            const double milky = Smooth(700.0, 1800.0, p.height) * Smooth(12.0, 4.0, mean - 6.2e-3 * p.height);  // glacier flour
            const Colour deep = Mix(Colour{6, 18, 30}, Colour{14, 52, 62}, milky);
            return Mix(Mix(Colour{30, 58, 48}, Colour{40, 96, 100}, milky), deep, 1.0 - std::exp(-p.water / 9.0));
        }
        // Clear warm water over white sand, murky near rivers and in the cold.
        const double warm = Smooth(17.0, 24.0, mean) * Smooth(0.15, -0.25, broad + 0.4 * Fbm(km, 300.0, 2, 0.5, layout_.seed + 105));
        const Colour shallow = Mix(Colour{20, 46, 50}, Colour{54, 132, 136}, warm);
        const Colour deep{2, 5, 20};
        const double seen = std::exp(-p.water / Mix(7.0, 16.0, warm));
        return Mix(Mix(deep, Colour{3, 14, 30}, std::exp(-p.water / 90.0)), shallow, seen);
    }

    const Layout& layout_;
    const Climate& climate_;
};

// Towns: the best places first, none too close to a bigger one.
struct Town {
    Vec3d at;
    double radius = 2.0;  // km
    double bright = 0.5;
};

inline std::vector<Town> FoundTowns(const Grid& g, const std::vector<float>& welcome, const Layout& layout) {
    std::vector<std::pair<float, int32_t>> best;
    const double cells = static_cast<double>(g.Count());
    for (int64_t c = 0; c < g.Count(); ++c) {
        const double luck = Unit(Hash(static_cast<uint64_t>(c) * 7 + layout.seed));
        const float w = welcome[static_cast<size_t>(c)];
        // As many towns at any resolution: one cell in so many gets to stand for one.
        if (w > 0.05f && luck < 60000.0 / cells) {
            best.push_back({static_cast<float>(w * (0.35 + 0.65 * Unit(Hash(static_cast<uint64_t>(c) * 13 + 5)))), static_cast<int32_t>(c)});
        }
    }
    std::sort(best.begin(), best.end(), std::greater<>());
    std::vector<Town> towns;
    if (layout.hasSite) {
        const Vec3d port = (layout.site * gRadiusKm - layout.siteEast * 9.0 + layout.siteNorth * 34.0).Normalized();
        towns.push_back({port, 4.2, 0.95});
    }
    for (const auto& [value, cell] : best) {
        const Vec3d d = g.Dir(cell);
        const double size = 0.8 + 6.5 * std::pow(Unit(Hash(static_cast<uint64_t>(cell) * 17 + 3)), 5.0) * value + 1.0 * value;
        bool room = true;
        for (const Town& other : towns) {
            if (KmBetween(d, other.at) < 4.0 * (size + other.radius)) {
                room = false;
                break;
            }
        }
        if (room) {
            towns.push_back({d, size, std::clamp(0.25 + 0.5 * value + 0.06 * size, 0.0, 1.0)});
            if (towns.size() >= 2600) {
                break;
            }
        }
    }
    return towns;
}
