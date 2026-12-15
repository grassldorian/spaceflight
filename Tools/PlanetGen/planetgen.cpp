// planetgen: shapes the home planet from its layout (Data/Planet/home.txt).
//
//     planetgen <layout.txt> <output folder> <cells per face side> [key=value ...]
//
// 1. Where the land is: blobs from the layout, bent and frayed by noise (layout.h).
// 2. What rises and how hard the rock is: ranges, plateaus, shields and rifts from the layout.
// 3. Climate (grid.h), because rain feeds the rivers.
// 4. Rivers cut the rising land on grids from coarse to fine (rivers.h), until valleys and ridges
//    stand where water would leave them.
// 5. Valley floors, coasts sunk by ice, craters, the sea floor, and lakes with their own levels.
//
// Writes float32 cube faces (cell centres, rows of increasing v, the faces of Terrain/CubeSphere.h):
// height (m above the sea; the beds of lakes), lake (the level of the water there, -10000 without),
// flow (km2 of catchment, weighted by rain), and on a quarter of the resolution temperature (annual
// mean at sea level, C), season (half of summer minus winter, C) and rain (mm a year). Also, as bytes,
// colour (sRGB), lights (what the towns shine at night) and sea (1 for the sea; ground below zero
// that isn't, such as the floor of a dry basin round a shrunken lake, is land).
#include "colours.h"
#include "rivers.h"

#include "Terrain/MappedFile.h"

#include <cstdio>
#include <map>
#include <memory>
#include <queue>

namespace {

constexpr float kNoLake = -1.0e4f;

template <typename Value>
void Write(const std::string& path, const std::vector<Value>& data) {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size() * sizeof(Value)));
}

// Big scratch fields in files (mapped): the system keeps them in memory while it can, and they are
// gone when closed (kept with keep=1, to look at).
template <typename Value>
Value* MapScratch(terrain::MappedFile& file, const std::string& path, size_t count) {
    std::string error;
    const bool keep = Option("keep", 0.0) > 0.0;
    if (!(keep ? file.Create(path, count * sizeof(Value), &error) : file.CreateTemporary(path, count * sizeof(Value), &error))) {
        Say(error);
        std::exit(1);
    }
    return static_cast<Value*>(file.MutableData());
}

template <typename Value>
const Value* MapOld(terrain::MappedFile& file, const std::string& path, size_t count) {
    std::string error;
    if (!file.Open(path, &error) || file.Size() < count * sizeof(Value)) {
        Say(error.empty() ? path + " is too short" : error);
        std::exit(1);
    }
    return static_cast<const Value*>(file.Data());
}

// Timing of the stages within a step, with detail=1.
void Detail(const char* what) {
    if (Option("detail", 0.0) > 0.0) {
        Say(std::string("    (") + what + ")");
    }
}

template <typename... Values>
void SayF(const char* format, Values... values) {
    char text[300];
    std::snprintf(text, sizeof(text), format, values...);
    Say(text);
}

// The coarser grid's height at a place, read a little to one side, by a smooth bend that changes from
// place to place. The coarser grid's rivers ran along its rows and diagonals; bent, their valleys come
// out curved, and the finer grid's rivers follow the curves.
float SampleBent(const std::vector<float>& from, const Grid& before, const Vec3d& d, uint32_t seed) {
    const double cell = before.CellKm(), size = Option("bendsize", 6.0) * cell, reach = Option("bend", 1.0) * cell / gRadiusKm;
    if (reach <= 0.0) {
        const terrain::FacePoint p = terrain::DirectionToFace(d);
        return SampleFace(from, before, p.face, p.u, p.v);
    }
    const Vec3d km = d * gRadiusKm;
    const uint32_t s = seed + static_cast<uint32_t>(before.m);
    const Vec3d w(Fbm(km, size, 3, 0.5, s + 71), Fbm(km, size, 3, 0.5, s + 72), Fbm(km, size, 3, 0.5, s + 73));
    const terrain::FacePoint p = terrain::DirectionToFace((d + w * reach).Normalized());
    return SampleFace(from, before, p.face, p.u, p.v);
}

// The land at one resolution, starting from the coarser one before it (or from the layout).
void SetUpLand(Rivers& rivers, const Planner& planner, const std::vector<float>& shore, const Grid* before, const std::vector<float>& old, uint32_t seed) {
    const Grid& g = rivers.g;
    rivers.number.assign(shore.size(), -1);
    for (size_t c = 0; c < shore.size(); ++c) {
        if (shore[c] > 0.0f) {
            rivers.number[c] = static_cast<int32_t>(rivers.cell.size());
            rivers.cell.push_back(static_cast<int32_t>(c));
        }
    }
    const size_t lands = rivers.cell.size();
    for (std::vector<float>* field : {&rivers.height, &rivers.uplift, &rivers.erodible, &rivers.rain, &rivers.slopeLimit}) {
        field->assign(lands, 1.0f);
    }
    Parallel(static_cast<int64_t>(lands), [&](int64_t from, int64_t to, int) {
        for (int64_t n = from; n < to; ++n) {
            const size_t s = static_cast<size_t>(n);
            int f, i, j;
            g.Split(rivers.cell[s], f, i, j);
            const Vec3d d = g.Dir(f, i, j), km = d * gRadiusKm;
            const double inland = shore[static_cast<size_t>(rivers.cell[s])];
            const Ground ground = planner.At(d, inland);
            rivers.uplift[s] = static_cast<float>(ground.uplift);
            rivers.erodible[s] = static_cast<float>(ground.erodible);
            rivers.slopeLimit[s] = static_cast<float>(1000.0 * std::tan(kDeg * (33.0 + 9.0 * Fbm(km, 30.0, 3, 0.5, seed + 61))));
            if (before) {
                const double h = SampleBent(old, *before, d, seed);
                rivers.height[s] = static_cast<float>(std::max(h + 4.0 * Fbm(km, 6.0, 4, 0.6, seed + 63) * std::clamp(h / 60.0, 0.0, 1.0), 0.5 + 0.2 * std::min(inland, 5.0)));
            } else {
                rivers.height[s] = static_cast<float>(std::max(1.0, ground.start * (1.0 + 0.12 * Fbm(km, 40.0, 5, 0.6, seed + 62))));
            }
        }
    });
}

// Near a river the ground comes down to a little above it; ice made the valleys of cold high country wider.
void WidenValleys(const Rivers& rivers, const Climate& climate, std::vector<float>& height) {
    const size_t lands = rivers.cell.size();
    std::vector<float> above(lands, 0.0f), away(lands, 0.0f), river(lands, 0.0f);
    for (const int32_t n : rivers.order) {
        const size_t s = static_cast<size_t>(n), r = static_cast<size_t>(rivers.receiver[s]);
        if (rivers.flow[s] > 25.0f) {
            river[s] = rivers.flow[s];
        } else if (r != s) {
            above[s] = above[r] + rivers.height[s] - rivers.height[r];
            away[s] = away[r] + rivers.reach[s];
            river[s] = river[r];
        }
    }
    Parallel(static_cast<int64_t>(lands), [&](int64_t from, int64_t to, int) {
        for (int64_t n = from; n < to; ++n) {
            const size_t s = static_cast<size_t>(n);
            const Vec3d d = rivers.g.Dir(rivers.cell[s]);
            const double ice = Smooth(9.0, 2.0, climate.Mean(d, rivers.height[s]) + climate.Swing(d));
            const double wide = (0.45 + Option("icewide", 1.2) * ice) * std::pow(std::max(river[s], 1.0f) / 100.0, 0.36) + 0.45 * ice;
            // Rivers cut V-shaped valleys with gentle sides; ice left troughs with flat floors and steep walls.
            const double trough = Option("trough", 1.0) * ice;
            const double near = Mix(0.5, 0.8, trough), far = Mix(2.2, 1.7, trough);
            const double lower = river[s] > 0.0f ? Mix(0.92, 0.97, trough) * (1.0 - Smooth(near * wide, far * wide, away[s])) : 0.0;
            height[static_cast<size_t>(rivers.cell[s])] = static_cast<float>(std::max(0.5, rivers.height[s] - above[s] * lower));
        }
    });
}

// Rivers keep running downhill through what was done to the ground since (not through craters and the like).
struct Drainage {
    std::vector<int32_t> order, receiver, cell;  // donors after their receivers; receiver and cell by land number
};
void CutChannels(const Grid& g, const Drainage& rivers, const float* flow, std::vector<float>& height) {
    for (size_t k = rivers.order.size(); k-- > 0;) {
        const size_t n = static_cast<size_t>(rivers.order[k]);
        const size_t here = static_cast<size_t>(rivers.cell[n]), below = static_cast<size_t>(rivers.cell[static_cast<size_t>(rivers.receiver[n])]);
        if (here == below || flow[here] <= 40.0f || height[here] <= 0.0f) {
            continue;
        }
        if (height[below] > height[here] && height[below] < height[here] + 60.0f) {
            height[below] = std::max(height[here] - 0.02f, 0.3f);
        }
        // A step corner to corner: the lower of the two cells beside it comes down too, or the channel,
        // smoothed between the cells, shows as a row of beads.
        int f, i, j, fb, ib, jb;
        g.Split(static_cast<int64_t>(here), f, i, j);
        g.Split(static_cast<int64_t>(below), fb, ib, jb);
        if (f == fb && std::abs(i - ib) == 1 && std::abs(j - jb) == 1) {
            const size_t a = static_cast<size_t>(g.Index(f, ib, j)), b = static_cast<size_t>(g.Index(f, i, jb));
            const size_t side = height[a] < height[b] ? a : b;
            const float level = std::max(height[here], height[below]);
            if (height[side] > level && height[side] < level + 60.0f) {
                height[side] = level;
            }
        }
    }
}

// One pass of a little of each neighbour; less of it high up, where crests stay sharp.
void Soften(const Grid& g, std::vector<float>& field, const std::vector<int8_t>& number, double share) {
    const double low = Option("softlow", 600.0), high = Option("softhigh", 2200.0), keep = Option("softkeep", 0.5);
    std::vector<float> next = field;
    Parallel(g.Count(), [&](int64_t from, int64_t to, int) {
        for (int64_t c = from; c < to; ++c) {
            if (number[static_cast<size_t>(c)] < 0) {
                continue;
            }
            int f, i, j;
            g.Split(c, f, i, j);
            double sum = 0.0;
            for (int k = 0; k < 8; ++k) {
                sum += std::max(field[static_cast<size_t>(g.Next(f, i, j, k))], 0.0f) * (k % 2 == 0 ? 0.15 : 0.10);
            }
            const double here = field[static_cast<size_t>(c)];
            next[static_cast<size_t>(c)] = static_cast<float>(Mix(here, sum, share * (1.0 - keep * Smooth(low, high, here))));
        }
    });
    field.swap(next);
}

// The sea floor, coasts that ice pressed down (fjords, sounds, skerries), drowned river mouths, craters.
void FinishShape(const Grid& g, const Layout& layout, const Planner& planner, const float* shore, const std::vector<int8_t>& number,
                 std::vector<float>& height) {
    const uint32_t seed = layout.seed;
    Parallel(g.Count(), [&](int64_t from, int64_t to, int) {
        for (int64_t c = from; c < to; ++c) {
            const size_t s = static_cast<size_t>(c);
            const Vec3d d = g.Dir(c), km = d * gRadiusKm;
            if (number[s] < 0) {
                height[s] = static_cast<float>(planner.SeaFloor(d, shore[s]));
                continue;
            }
            double h = height[s];
            const double polar = std::fabs(LatitudeDeg(d));
            h -= 170.0 * Smooth(43.0, 56.0, polar) * Smooth(-0.12, 0.23, Fbm(km, 420.0, 3, 0.5, seed + 71)) * Smooth(140.0, 30.0, shore[s]);
            h -= 14.0 * Smooth(30.0, 5.0, shore[s]) * Smooth(-0.1, 0.4, Fbm(km, 160.0, 3, 0.5, seed + 72));
            for (const Blob& crater : layout.craters) {
                const double r = 1.0 - crater.Inside(d) / crater.radius;  // 1 at the rim
                if (r < 2.4) {
                    const double wall = r + 0.05 * Fbm(km, 0.35 * crater.radius, 4, 0.5, seed + 73);
                    h += crater.value * (-1.0 + Smooth(0.72, 1.0, wall) + 0.42 * std::exp(-std::pow(wall / 0.14, 2.0)) +
                                         0.35 * std::exp(-std::pow((wall - 1.04) / (wall < 1.04 ? 0.08 : 0.28), 2.0)));
                }
            }
            for (const Blob& volcano : layout.volcanoes) {
                // A young cone: lava keeps its shape against the rain, which only cuts its lower slopes.
                const double inside = volcano.Inside(d) / volcano.radius;
                if (inside > 0.0) {
                    h = std::max(h, volcano.value * std::pow(inside, 1.5) * (1.0 - 0.08 * Smooth(0.5, 0.0, inside) * (1.0 + Fbm(km, 4.0, 4, 0.6, seed + 75))));
                }
                const double r = 1.0 - inside;
                if (r < 0.16) {
                    h -= 0.16 * volcano.value * Smooth(0.10, 0.07, r + 0.01 * Fbm(km, 3.0, 3, 0.5, seed + 74));
                }
            }
            if (layout.hasSite && KmBetween(d, layout.site) < 14.0) {
                h = std::max(h, 1.5);
            }
            height[s] = static_cast<float>(h);
        }
    });
}

// Ice sheets lie over the cold lands, domes with the highest peaks standing out; the coldest sea
// freezes over and counts as land from here on.
void Freeze(const Grid& g, const Layout& layout, const Climate& climate, float* shore, std::vector<int8_t>& number, std::vector<float>& height,
            std::vector<uint8_t>& frozen) {
    const uint32_t seed = layout.seed;
    frozen.assign(height.size(), 0);
    Parallel(g.Count(), [&](int64_t from, int64_t to, int) {
        for (int64_t c = from; c < to; ++c) {
            const size_t s = static_cast<size_t>(c);
            const Vec3d d = g.Dir(c), km = d * gRadiusKm;
            if (number[s] >= 0) {
                const double mean = climate.Mean(d, height[s]) + 1.6 * Fbm(km, 160.0, 4, 0.5, seed + 91);
                const double sheet = Smooth(-12.5, -16.0, mean);
                frozen[s] = sheet > 0.5 ? 1 : 0;
                if (sheet > 0.0) {
                    const double dome = 24.0 + 75.0 * std::sqrt(std::max<double>(shore[s], 0.0)) * (1.0 + 0.12 * Fbm(km, 120.0, 4, 0.5, seed + 95));
                    const double h = std::max<double>(height[s], -30.0);
                    height[s] = static_cast<float>(Mix(h, h + 60.0 * std::log1p(std::exp(std::clamp((dome - h) / 60.0, -30.0, 30.0))), sheet));
                }
            } else if (IsSeaIce(climate, d, seed)) {
                // Pressure ridges; by cold coasts the ice is a shelf that ends in a cliff.
                const double shelf = Smooth(-13.5, -16.0, climate.Mean(d, 0.0)) * Smooth(-45.0, -20.0, shore[s] + 25.0 * Fbm(km, 90.0, 5, 0.5, seed + 96));
                height[s] = static_cast<float>(1.2 + 1.6 * Ridged(km, 9.0, 4, 0.6, seed + 97) + (shelf > 0.35 ? 22.0 : 0.0));
                shore[s] = 0.1f;
                number[s] = 0;
                frozen[s] = 1;
            }
        }
    });
}

// Ground below zero that joins the sea (number -1) is sea too; the rest comes up to it.
void FindSea(const Grid& g, std::vector<int8_t>& number, std::vector<float>& height) {
    std::vector<int32_t> queue;
    for (size_t c = 0; c < number.size(); ++c) {
        if (number[c] < 0) {
            queue.push_back(static_cast<int32_t>(c));
        } else {
            number[c] = 0;
        }
    }
    while (!queue.empty()) {
        int f, i, j;
        g.Split(queue.back(), f, i, j);
        queue.pop_back();
        for (int k = 0; k < 8; k += 2) {
            const int64_t n = g.Next(f, i, j, k);
            if (number[static_cast<size_t>(n)] == 0 && height[static_cast<size_t>(n)] < 0.0f) {
                number[static_cast<size_t>(n)] = -1;
                queue.push_back(static_cast<int32_t>(n));
            }
        }
    }
    for (size_t c = 0; c < height.size(); ++c) {
        if (number[c] == 0) {
            height[c] = std::max(height[c], 1.0f);
        }
    }
}

// The layout's lakes, hollows that ice scoured in old cold lowlands, troughs in cold mountain valleys.
void DigLakes(const Grid& g, const Layout& layout, const Climate& climate, const float* flow, const std::vector<int8_t>& number, const std::vector<uint8_t>& frozen,
              std::vector<float>& height) {
    const uint32_t seed = layout.seed;
    Parallel(g.Count(), [&](int64_t from, int64_t to, int) {
        for (int64_t c = from; c < to; ++c) {
            const size_t s = static_cast<size_t>(c);
            if (number[s] < 0 || frozen[s]) {
                continue;
            }
            const Vec3d d = g.Dir(c), km = d * gRadiusKm;
            double h = height[s];
            const double polar = std::fabs(LatitudeDeg(d));
            const double scoured = Smooth(40.0, 52.0, polar) * Smooth(1500.0, 300.0, h) * Smooth(-0.15, 0.3, Fbm(km, 380.0, 3, 0.5, seed + 84));
            if (scoured > 0.0) {
                h -= scoured * 42.0 * Smooth(0.12, 0.75, Fbm(km, 22.0, 5, 0.55, seed + 85));
            }
            const double ice = Smooth(13.0, 5.0, climate.Mean(d, h) + climate.Swing(d)) * Smooth(250.0, 700.0, h) * Smooth(12.0, 120.0, flow[s]);
            if (ice > 0.0) {
                h -= ice * 130.0 * Smooth(0.05, 0.5, Fbm(km, 26.0, 2, 0.5, seed + 86));
            }
            for (const Blob& lake : layout.lakes) {
                if (KmBetween(d, lake.centre) > 2.5 * lake.radius * std::max(lake.stretch, 1.0 / lake.stretch)) {
                    continue;
                }
                const Vec3d bend(Fbm(km, 0.9 * lake.radius, 5, 0.55, seed + 81), Fbm(km, 0.9 * lake.radius, 5, 0.55, seed + 82), Fbm(km, 0.9 * lake.radius, 5, 0.55, seed + 83));
                h -= lake.value * Smooth(-0.02, 0.55, lake.Inside((km + bend * (0.45 * lake.radius)).Normalized()) / lake.radius);
            }
            height[s] = static_cast<float>(h);
        }
    });
}

// Water stands behind every sill (priority flood); puddles are filled in instead.
void FillLakes(const Grid& g, const Climate& climate, const std::vector<int8_t>& number, const std::vector<uint8_t>& frozen, std::vector<float>& height, std::vector<float>& lake) {
    const size_t count = height.size();
    struct Item {
        float level;
        int32_t cell;
        bool operator<(const Item& other) const { return level != other.level ? level > other.level : cell > other.cell; }
    };
    std::priority_queue<Item> queue;
    std::vector<uint8_t> done(count, 0);
    std::vector<float> level(count, 0.0f);
    int f, i, j;
    for (size_t c = 0; c < count; ++c) {
        if (number[c] < 0) {
            done[c] = 1;
            g.Split(static_cast<int64_t>(c), f, i, j);
            for (int k = 0; k < 8; ++k) {
                if (number[static_cast<size_t>(g.Next(f, i, j, k))] >= 0) {
                    queue.push({0.0f, static_cast<int32_t>(c)});
                    break;
                }
            }
        }
    }
    while (!queue.empty()) {
        const Item item = queue.top();
        queue.pop();
        g.Split(item.cell, f, i, j);
        for (int k = 0; k < 8; ++k) {
            const size_t n = static_cast<size_t>(g.Next(f, i, j, k));
            if (!done[n]) {
                done[n] = 1;
                level[n] = std::max(height[n], item.level);
                queue.push({level[n], static_cast<int32_t>(n)});
            }
        }
    }
    for (size_t c = 0; c < count; ++c) {
        if (frozen[c] && number[c] >= 0) {
            height[c] = std::max(height[c], level[c]);
        }
    }
    std::vector<uint8_t>().swap(done);
    std::vector<uint8_t> seen(count, 0);
    std::vector<int32_t> part;
    int lakes = 0;
    double total = 0.0, biggest = 0.0;
    const double least = Option("lakeKm2", 5.0 * g.CellKm() * g.CellKm());
    auto isWet = [&](size_t c) { return number[c] >= 0 && level[c] > height[c] + 0.05f; };
    for (size_t start = 0; start < count; ++start) {
        if (seen[start] || !isWet(start)) {
            continue;
        }
        part.assign(1, static_cast<int32_t>(start));
        seen[start] = 1;
        const float full = level[start];
        double area = 0.0, depth = 0.0;
        for (size_t k = 0; k < part.size(); ++k) {
            g.Split(part[k], f, i, j);
            area += g.Area(i, j);
            depth = std::max<double>(depth, full - height[static_cast<size_t>(part[k])]);
            for (int n = 0; n < 8; ++n) {
                const size_t c = static_cast<size_t>(g.Next(f, i, j, n));
                if (!seen[c] && isWet(c) && std::fabs(level[c] - full) < 0.01f) {
                    seen[c] = 1;
                    part.push_back(static_cast<int32_t>(c));
                }
            }
        }
        // Dry country evaporates its lakes: the water stands lower, or there is only a pan.
        const Vec3d d = g.Dir(part[part.size() / 2]);
        const double wet = climate.Rain(d) / std::max(250.0, 60.0 * (climate.Mean(d, full) + 6.0));
        const float stands = static_cast<float>(full - 0.9 * depth * Smooth(0.75, 0.15, wet));
        const bool keep = area > least && depth > 4.0;
        double water = 0.0;
        for (const int32_t c : part) {
            const size_t s = static_cast<size_t>(c);
            if (!keep) {
                height[s] = full + 0.2f;
            } else if (height[s] < stands - 0.3f) {
                lake[s] = stands;
                g.Split(c, f, i, j);
                water += g.Area(i, j);
            }
        }
        lakes += water > 0.0 ? 1 : 0;
        total += water;
        biggest = std::max(biggest, water);
    }
    SayF("%d lakes, %.0f km2 in all, the biggest %.0f km2", lakes, total, biggest);
}

// From above, and at night; written a face at a time. The finished fields come from their files.
void Paint(const Grid& g, const Layout& layout, const Climate& climate, const uint8_t* sea, const float* height, const float* lake, const float* flow,
           const std::string& folder) {
    const Painter painter(layout, climate);
    std::vector<float> welcome(static_cast<size_t>(g.Count()));
    const int reach = std::max(1, static_cast<int>(std::lround(1.0 / g.CellKm())));
    const int64_t faceCells = static_cast<int64_t>(g.m) * g.m;
    std::vector<uint8_t> colour(static_cast<size_t>(faceCells) * 3), covers(static_cast<size_t>(faceCells) * 4);
    std::ofstream colourFile(folder + "/colour.rgb8", std::ios::binary), surfaceFile(folder + "/surface.rgba8", std::ios::binary);
    for (int face = 0; face < 6; ++face) {
        const int64_t first = face * faceCells;
        Parallel(faceCells, [&](int64_t from, int64_t to, int) {
            for (int64_t k = from; k < to; ++k) {
                const int64_t c = first + k;
                const size_t s = static_cast<size_t>(c);
                int f, i, j;
                g.Split(c, f, i, j);
                const Vec3d d = g.Dir(f, i, j);
                auto surface = [&](int64_t n) { return std::max(height[static_cast<size_t>(n)], sea[static_cast<size_t>(n)] ? 0.0f : lake[static_cast<size_t>(n)]); };
                Place p;
                p.height = surface(c);
                p.lake = lake[s] > kNoLake + 1.0f;
                p.water = sea[s] ? -height[s] : p.lake ? lake[s] - height[s] : -1.0;
                const double across = 2000.0 * g.CellKm();
                const double gx = (surface(g.Next(f, i, j, 0)) - surface(g.Next(f, i, j, 4))) / across, gy = (surface(g.Next(f, i, j, 2)) - surface(g.Next(f, i, j, 6))) / across;
                p.slope = std::sqrt(gx * gx + gy * gy);
                double around = 0.0, far = 0.0;
                int wet = 0;
                for (int y = -reach; y <= reach; ++y) {
                    for (int x = -reach; x <= reach; ++x) {
                        const int ii = std::clamp(i + x, 0, g.m - 1), jj = std::clamp(j + y, 0, g.m - 1);
                        const size_t n = static_cast<size_t>(g.Index(f, ii, jj));
                        around += surface(static_cast<int64_t>(n));
                        far = std::max<double>(far, flow[n] / (1.0 + 0.4 * (x * x + y * y)));
                        wet += sea[n] || lake[n] > kNoLake + 1.0f ? 1 : 0;
                    }
                }
                p.hollow = around / ((2 * reach + 1) * (2 * reach + 1)) - p.height;
                p.river = far;
                p.onRiver = p.water < 0.0 ? 0.0045 * std::sqrt(std::max<double>(flow[s] - 400.0, 0.0)) / g.CellKm() : 0.0;  // wide: 1 km at 50000 km2
                Cover cover;
                const Colour col = painter.At(d, p, &cover);
                // Trees, warmth from -20 to 30 C, moisture up to 2, sand.
                uint8_t* out = &covers[static_cast<size_t>(k) * 4];
                out[0] = static_cast<uint8_t>(std::lround(255.0 * std::clamp(cover.trees, 0.0, 1.0)));
                out[1] = static_cast<uint8_t>(std::lround(255.0 * std::clamp((cover.warmth + 20.0) / 50.0, 0.0, 1.0)));
                out[2] = static_cast<uint8_t>(std::lround(255.0 * std::clamp(cover.moist / 2.0, 0.0, 1.0)));
                out[3] = static_cast<uint8_t>(std::lround(255.0 * std::clamp(cover.sand, 0.0, 1.0)));
                for (int n = 0; n < 3; ++n) {
                    const double dither = Unit(Hash(static_cast<uint64_t>(c) * 3 + static_cast<uint64_t>(n))) - 0.5;
                    colour[static_cast<size_t>(k) * 3 + static_cast<size_t>(n)] = static_cast<uint8_t>(std::clamp((n == 0 ? col.r : n == 1 ? col.g : col.b) + dither + 0.5, 0.0, 255.0));
                }
                welcome[s] = static_cast<float>(painter.Welcome(d, p, wet > 0 ? 0.5 : 8.0));
            }
        });
        colourFile.write(reinterpret_cast<const char*>(colour.data()), static_cast<std::streamsize>(colour.size()));
        surfaceFile.write(reinterpret_cast<const char*>(covers.data()), static_cast<std::streamsize>(covers.size()));
        Detail("a face painted");
    }
    colourFile.close();
    surfaceFile.close();
    std::vector<uint8_t>().swap(colour);
    std::vector<uint8_t>().swap(covers);
    const std::vector<Town> towns = FoundTowns(g, welcome, layout);
    Detail("towns founded");
    std::vector<std::vector<size_t>> near(40 * 20);
    for (size_t t = 0; t < towns.size(); ++t) {
        for (int y = 0; y < 20; ++y) {
            for (int x = 0; x < 40; ++x) {
                if (KmBetween(towns[t].at, Direction(85.5 - 9.0 * y, -175.5 + 9.0 * x)) < 5.0 * towns[t].radius + 160.0) {
                    near[static_cast<size_t>(y * 40 + x)].push_back(t);
                }
            }
        }
    }
    std::vector<uint8_t> lights(static_cast<size_t>(faceCells));
    std::ofstream lightsFile(folder + "/lights.u8", std::ios::binary);
    for (int face = 0; face < 6; ++face) {
        const int64_t first = face * faceCells;
        std::fill(lights.begin(), lights.end(), uint8_t{0});
        Parallel(faceCells, [&](int64_t from, int64_t to, int) {
            for (int64_t k = from; k < to; ++k) {
                const int64_t c = first + k;
                const size_t s = static_cast<size_t>(c);
                if (sea[s] || lake[s] > kNoLake + 1.0f) {
                    continue;
                }
                const Vec3d d = g.Dir(c), km = d * gRadiusKm;
                const int y = std::clamp(static_cast<int>((90.0 - LatitudeDeg(d)) / 9.0), 0, 19);
                const int x = std::clamp(static_cast<int>((std::atan2(d.y, d.x) / kDeg + 180.0) / 9.0), 0, 39);
                double light = 0.0;
                const double streets = Fbm(km, 3.0, 4, 0.65, layout.seed + 111);
                for (const size_t t : near[static_cast<size_t>(y * 40 + x)]) {
                    const double away = KmBetween(d, towns[t].at) / towns[t].radius;
                    if (away < 5.0) {
                        const double edge = away * (1.0 + 0.9 * Fbm(km, 2.2 * towns[t].radius, 4, 0.55, layout.seed + 112));
                        light += towns[t].bright * (std::exp(-1.2 * edge * edge) + 0.10 * std::exp(-0.9 * edge)) * Smooth(-0.55, 0.45, streets);
                    }
                }
                // Villages, thinly.
                light += 0.35 * welcome[s] * Smooth(0.42, 0.75, Fbm(km, 5.0, 3, 0.6, layout.seed + 113)) * Smooth(-0.1, 0.4, Fbm(km, 120.0, 3, 0.5, layout.seed + 114));
                lights[static_cast<size_t>(k)] = static_cast<uint8_t>(std::clamp(255.0 * light, 0.0, 255.0));
            }
        });
        lightsFile.write(reinterpret_cast<const char*>(lights.data()), static_cast<std::streamsize>(lights.size()));
        Detail("a face lit");
    }
    SayF("Painted; %d towns", static_cast<int>(towns.size()));
}

// --- Levels: rivers cutting the land on grids from coarse to fine ---------------------------------

constexpr int kWhole = 1024;  // grids up to this take all the land at once: the climate is rebuilt as the land rises
constexpr int32_t kSea = -1, kUnseen = -2;
int32_t Label(int64_t id) { return static_cast<int32_t>(-3 - id); }  // land: the landmass or part it belongs to
int64_t LabelId(int32_t value) { return -3 - static_cast<int64_t>(value); }

float RainAt(const Climate& climate, const Grid& g, int32_t cell) {
    return static_cast<float>(std::clamp(climate.Rain(g.Dir(cell)) / 900.0, 0.06, 2.2));
}

// The highest ranges come down a little: the air up there is thin enough.
void Knee(std::vector<float>& heights) {
    const float knee = static_cast<float>(Option("knee", 3800.0)), above = static_cast<float>(Option("above", 0.55));
    for (float& h : heights) {
        h = h > knee ? knee + (h - knee) * above : h;
    }
}

// The cells whose label passes as the land of these rivers (in the order of the cells, as if all
// the land were there: what the rivers do comes out the same); number lends them its storage.
template <typename Belongs>
void TakePart(Rivers& rivers, std::vector<int32_t>& number, Belongs belongs) {
    rivers.number = std::move(number);
    std::vector<int32_t>& to = rivers.number;
    for (size_t c = 0; c < to.size(); ++c) {
        if (belongs(to[c])) {
            to[c] = static_cast<int32_t>(rivers.cell.size());
            rivers.cell.push_back(static_cast<int32_t>(c));
        }
    }
}

void ReturnPart(Rivers& rivers, std::vector<int32_t>& number, int32_t label) {
    for (const int32_t c : rivers.cell) {
        rivers.number[static_cast<size_t>(c)] = label;
    }
    number = std::move(rivers.number);
}

std::string DrainagePath(const std::string& folder, int part) {
    return folder + "/drainage" + std::to_string(part) + ".tmp";
}

void SaveDrainage(const std::string& folder, int part, const Rivers& rivers) {
    std::ofstream file(DrainagePath(folder, part), std::ios::binary);
    const uint64_t count = rivers.cell.size();
    file.write(reinterpret_cast<const char*>(&count), sizeof(count));
    for (const std::vector<int32_t>* field : {&rivers.order, &rivers.receiver, &rivers.cell}) {
        file.write(reinterpret_cast<const char*>(field->data()), static_cast<std::streamsize>(count * sizeof(int32_t)));
    }
}

Drainage LoadDrainage(const std::string& folder, int part) {
    std::ifstream file(DrainagePath(folder, part), std::ios::binary);
    uint64_t count = 0;
    file.read(reinterpret_cast<char*>(&count), sizeof(count));
    Drainage drainage;
    for (std::vector<int32_t>* field : {&drainage.order, &drainage.receiver, &drainage.cell}) {
        field->resize(static_cast<size_t>(count));
        file.read(reinterpret_cast<char*>(field->data()), static_cast<std::streamsize>(count * sizeof(int32_t)));
    }
    if (!file) {
        Say("Cannot read back " + DrainagePath(folder, part));
        std::exit(1);
    }
    return drainage;
}

// A level with all the land at once. On the last one, number keeps where the land is (one part).
void WholeLevel(const Grid& g, const Grid* before, const Planner& planner, const Layout& layout, Climate& climate, int level, int steps, double years, bool last,
                std::vector<float>& height, std::vector<int32_t>& number) {
    std::vector<float> shore(static_cast<size_t>(g.Count()), 0.0f);
    Parallel(g.Count(), [&](int64_t from, int64_t to, int) {
        for (int64_t c = from; c < to; ++c) {
            shore[static_cast<size_t>(c)] = static_cast<float>(planner.Shore(g.Dir(c)));
        }
    });
    Rivers rivers(g);
    SetUpLand(rivers, planner, shore, before, height, layout.seed);
    std::vector<float>().swap(shore);
    const size_t lands = rivers.cell.size();
    SayF("%d cells a side (%.2f km): land %.1f%%", g.m, g.CellKm(), 100.0 * lands / g.Count());
    auto expandHeights = [&] {
        height.assign(static_cast<size_t>(g.Count()), -1.0f);
        for (size_t n = 0; n < rivers.cell.size(); ++n) {
            height[static_cast<size_t>(rivers.cell[n])] = rivers.height[n];
        }
    };
    int pits = 0;
    for (int step = 0; step < steps; ++step) {
        if (step % 30 == 0) {
            expandHeights();
            climate.Build(g, height, layout.seed);
            Parallel(static_cast<int64_t>(lands), [&](int64_t from, int64_t to, int) {
                for (int64_t n = from; n < to; ++n) {
                    rivers.rain[static_cast<size_t>(n)] = RainAt(climate, g, rivers.cell[static_cast<size_t>(n)]);
                }
            });
        }
        pits = rivers.Step(years, Hash(static_cast<uint64_t>(level) * 1000 + static_cast<uint64_t>(step)), Option("strength", 2.5), Option("chance", 0.8));
    }
    SayF("  %d steps: highest %.0f m, mean %.0f m, %d pits joined in the last", steps, *std::max_element(rivers.height.begin(), rivers.height.end()),
         std::accumulate(rivers.height.begin(), rivers.height.end(), 0.0) / static_cast<double>(lands), pits);
    if (last) {
        Knee(rivers.height);
    }
    expandHeights();
    if (last) {
        number = std::move(rivers.number);
        for (int32_t& value : number) {
            value = value >= 0 ? Label(0) : kSea;
        }
    }
}

// A level with the land a part at a time: rivers never cross the sea, so a landmass can be cut on
// its own, and fine grids fit in memory. The parts come out as if all the land were cut at once.
// On the last level, number keeps each land cell's part: Label(base + part). The shore (km) of every
// cell is kept in shoreFile (in folder).
void PartedLevel(const Grid& g, const Grid& before, const Planner& planner, const Layout& layout, const Climate& climate, int level, int steps, double years,
                 bool last, std::vector<float>& height, std::vector<int32_t>& number, int& parts, int64_t& base, terrain::MappedFile& shoreFile,
                 const std::string& folder) {
    const uint32_t seed = layout.seed;
    const size_t count = static_cast<size_t>(g.Count());
    float* shoreOf = MapScratch<float>(shoreFile, folder + "/shore.f32", count);
    // Where the land is, and the heights it starts from (the coarser grid's, as SetUpLand has them).
    number.assign(count, kSea);
    std::vector<float> next(count, -1.0f);
    std::atomic<int64_t> lands{0};
    Parallel(g.Count(), [&](int64_t from, int64_t to, int) {
        int64_t found = 0;
        for (int64_t c = from; c < to; ++c) {
            int f, i, j;
            g.Split(c, f, i, j);
            const Vec3d d = g.Dir(f, i, j), km = d * gRadiusKm;
            const float shore = static_cast<float>(planner.Shore(d));
            shoreOf[static_cast<size_t>(c)] = shore;
            if (shore > 0.0f) {
                const double inland = shore;
                const double h = SampleBent(height, before, d, seed);
                next[static_cast<size_t>(c)] = static_cast<float>(std::max(h + 4.0 * Fbm(km, 6.0, 4, 0.6, seed + 63) * std::clamp(h / 60.0, 0.0, 1.0), 0.5 + 0.2 * std::min(inland, 5.0)));
                number[static_cast<size_t>(c)] = kUnseen;
                ++found;
            }
        }
        lands += found;
    });
    height.swap(next);
    std::vector<float>().swap(next);
    Detail("land set out");
    // The landmasses: cells that touch (the eight neighbours the rivers see, either way) are one.
    std::vector<int64_t> parent, size;
    auto root = [&](int64_t a) {
        while (parent[static_cast<size_t>(a)] != a) {
            a = parent[static_cast<size_t>(a)] = parent[static_cast<size_t>(parent[static_cast<size_t>(a)])];
        }
        return a;
    };
    std::vector<int32_t> stack;
    for (int64_t c = 0; c < g.Count(); ++c) {
        if (number[static_cast<size_t>(c)] != kUnseen) {
            continue;
        }
        const int64_t id = static_cast<int64_t>(parent.size());
        parent.push_back(id);
        size.push_back(0);
        number[static_cast<size_t>(c)] = Label(id);
        stack.push_back(static_cast<int32_t>(c));
        while (!stack.empty()) {
            const int32_t here = stack.back();
            stack.pop_back();
            ++size[static_cast<size_t>(id)];
            int f, i, j;
            g.Split(here, f, i, j);
            for (int k = 0; k < 8; ++k) {
                const size_t n = static_cast<size_t>(g.Next(f, i, j, k));
                const int32_t value = number[n];
                if (value == kUnseen) {
                    number[n] = Label(id);
                    stack.push_back(static_cast<int32_t>(n));
                } else if (value <= Label(0)) {
                    const int64_t a = root(LabelId(value)), b = root(id);
                    if (a != b) {
                        parent[static_cast<size_t>(std::max(a, b))] = std::min(a, b);
                    }
                }
            }
        }
    }
    std::vector<int32_t>().swap(stack);
    Detail("landmasses found");
    // Parts of about a third of the land each: the biggest landmass, the others packed in by size.
    const int64_t ids = static_cast<int64_t>(parent.size());
    std::vector<int64_t> total(static_cast<size_t>(ids), 0), masses;
    for (int64_t id = 0; id < ids; ++id) {
        total[static_cast<size_t>(root(id))] += size[static_cast<size_t>(id)];
    }
    for (int64_t id = 0; id < ids; ++id) {
        if (root(id) == id) {
            masses.push_back(id);
        }
    }
    std::sort(masses.begin(), masses.end(), [&](int64_t x, int64_t y) {
        return total[static_cast<size_t>(x)] != total[static_cast<size_t>(y)] ? total[static_cast<size_t>(x)] > total[static_cast<size_t>(y)] : x < y;
    });
    const int64_t land = lands.load();
    const int64_t biggest = masses.empty() ? 0 : total[static_cast<size_t>(masses[0])];
    const int64_t cap = std::max<int64_t>(biggest, (land + 2) / 3);
    std::vector<int64_t> load;
    std::vector<int32_t> partOfRoot(static_cast<size_t>(ids), -1);
    for (const int64_t mass : masses) {
        size_t p = 0;
        while (p < load.size() && load[p] + total[static_cast<size_t>(mass)] > cap) {
            ++p;
        }
        if (p == load.size()) {
            load.push_back(0);
        }
        load[p] += total[static_cast<size_t>(mass)];
        partOfRoot[static_cast<size_t>(mass)] = static_cast<int32_t>(p);
    }
    std::vector<int32_t> partOf(static_cast<size_t>(ids));
    for (int64_t id = 0; id < ids; ++id) {
        partOf[static_cast<size_t>(id)] = partOfRoot[static_cast<size_t>(root(id))];
    }
    parts = static_cast<int>(load.size());
    base = ids;
    SayF("%d cells a side (%.2f km): land %.1f%%; %d landmasses in %d parts, the biggest %.0f%% of the land", g.m, g.CellKm(), 100.0 * land / g.Count(),
         static_cast<int>(masses.size()), parts, land > 0 ? 100.0 * biggest / land : 0.0);
    // Each part: the rivers cut it, and its heights go back in place.
    float highest = -1.0e30f;
    double sum = 0.0;
    int pits = 0;
    for (int part = 0; part < parts; ++part) {
        Rivers rivers(g);
        TakePart(rivers, number, [&](int32_t value) { return value <= Label(0) && LabelId(value) < ids && partOf[static_cast<size_t>(LabelId(value))] == part; });
        const size_t n = rivers.cell.size();
        for (std::vector<float>* field : {&rivers.height, &rivers.uplift, &rivers.erodible, &rivers.rain, &rivers.slopeLimit}) {
            field->assign(n, 1.0f);
        }
        Parallel(static_cast<int64_t>(n), [&](int64_t from, int64_t to, int) {
            for (int64_t k = from; k < to; ++k) {
                const size_t s = static_cast<size_t>(k);
                int f, i, j;
                g.Split(rivers.cell[s], f, i, j);
                const Vec3d d = g.Dir(f, i, j), km = d * gRadiusKm;
                const double inland = shoreOf[static_cast<size_t>(rivers.cell[s])];
                const Ground ground = planner.At(d, inland);
                rivers.uplift[s] = static_cast<float>(ground.uplift);
                rivers.erodible[s] = static_cast<float>(ground.erodible);
                rivers.slopeLimit[s] = static_cast<float>(1000.0 * std::tan(kDeg * (33.0 + 9.0 * Fbm(km, 30.0, 3, 0.5, seed + 61))));
                rivers.height[s] = height[static_cast<size_t>(rivers.cell[s])];
            }
        });
        Detail("a part set up");
        for (int step = 0; step < steps; ++step) {
            if (step % 30 == 0) {
                Parallel(static_cast<int64_t>(n), [&](int64_t from, int64_t to, int) {
                    for (int64_t k = from; k < to; ++k) {
                        rivers.rain[static_cast<size_t>(k)] = RainAt(climate, g, rivers.cell[static_cast<size_t>(k)]);
                    }
                });
            }
            const int joined = rivers.Step(years, Hash(static_cast<uint64_t>(level) * 1000 + static_cast<uint64_t>(step)), Option("strength", 2.5), Option("chance", 0.8));
            if (step + 1 == steps) {
                pits += joined;
            }
        }
        if (n > 0) {
            highest = std::max(highest, *std::max_element(rivers.height.begin(), rivers.height.end()));
            sum += std::accumulate(rivers.height.begin(), rivers.height.end(), 0.0);
        }
        if (last) {
            Knee(rivers.height);
        }
        for (size_t k = 0; k < n; ++k) {
            height[static_cast<size_t>(rivers.cell[k])] = rivers.height[k];
        }
        ReturnPart(rivers, number, Label(base + part));
        Detail("a part cut");
    }
    SayF("  %d steps: highest %.0f m, mean %.0f m, %d pits joined in the last", steps, highest, land > 0 ? sum / static_cast<double>(land) : 0.0, pits);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::printf("planetgen <layout.txt> <output folder> <cells per face side> [key=value ...]\n");
        return 2;
    }
    for (int i = 4; i < argc; ++i) {
        const std::string text = argv[i];
        if (const size_t equals = text.find('='); equals != std::string::npos) {
            gOptions[text.substr(0, equals)] = std::atof(text.c_str() + equals + 1);
        }
    }
    Layout layout;
    if (!ReadLayout(argv[1], layout)) {
        return 1;
    }
    const std::string folder = argv[2];
    const int finest = std::atoi(argv[3]);
    const Planner planner(layout);
    Climate climate;

    if (Option("repaint", 0.0) > 0.0) {
        // Paint a finished planet again (made with keep=1, which leaves flow.f32): colours, surface, lights.
        const Grid g(finest);
        const size_t count = static_cast<size_t>(g.Count());
        terrain::MappedFile heightFile, lakeFile, seaFile, flowFile;
        const float* height = MapOld<float>(heightFile, folder + "/height.f32", count);
        climate.Build(g, std::vector<float>(height, height + count), layout.seed);
        Paint(g, layout, climate, MapOld<uint8_t>(seaFile, folder + "/sea.u8", count), height, MapOld<float>(lakeFile, folder + "/lake.f32", count),
              MapOld<float>(flowFile, folder + "/flow.f32", count), folder);
        Say("Painted again");
        return 0;
    }

    int m = finest;
    while (m > 256) {
        m /= 2;
    }
    std::unique_ptr<Grid> grid, before;
    std::vector<float> height;    // the last grid's heights (-1 on the sea)
    std::vector<int32_t> number;  // after the last grid: the part each land cell belongs to
    int parts = 1;
    int64_t base = 0;
    terrain::MappedFile shoreFile;  // a parted level's shore, km
    for (int level = 0;; ++level, m *= 2) {
        before = std::move(grid);
        grid = std::make_unique<Grid>(m);
        const Grid& g = *grid;
        const bool last = m >= finest;
        const int steps = static_cast<int>(level == 0 ? Option("steps0", 90) : m <= 512 ? Option("steps1", 40) : m <= 1024 ? Option("steps2", 22) : m <= 2048 ? Option("steps3", 12) : Option("steps4", 8));
        const double years = level == 0 ? 0.14 : m <= 512 ? 0.08 : m <= 1024 ? 0.04 : m <= 2048 ? 0.02 : 0.012;
        if (m <= kWhole || !before) {
            WholeLevel(g, before.get(), planner, layout, climate, level, steps, years, last, height, number);
            parts = 1;
            base = 0;
            shoreFile.Close();
        } else {
            PartedLevel(g, *before, planner, layout, climate, level, steps, years, last, height, number, parts, base, shoreFile, folder);
        }
        if (last) {
            break;
        }
    }
    before.reset();
    const Grid& g = *grid;
    const size_t count = static_cast<size_t>(g.Count());

    // The rivers as they run at the end (with the rain they had), and valleys widened by them and by ice.
    const Climate rainClimate = climate;
    climate.Build(g, height, layout.seed);
    Detail("climate built");
    terrain::MappedFile flowFile;
    float* flow = MapScratch<float>(flowFile, folder + "/flow.f32", count);
    for (int part = 0; part < parts; ++part) {
        Rivers rivers(g);
        const int32_t label = Label(base + part);
        TakePart(rivers, number, [label](int32_t value) { return value == label; });
        const size_t n = rivers.cell.size();
        rivers.height.resize(n);
        rivers.rain.resize(n);
        Parallel(static_cast<int64_t>(n), [&](int64_t from, int64_t to, int) {
            for (int64_t k = from; k < to; ++k) {
                const size_t s = static_cast<size_t>(k);
                rivers.height[s] = height[static_cast<size_t>(rivers.cell[s])];
                rivers.rain[s] = RainAt(rainClimate, g, rivers.cell[s]);
            }
        });
        rivers.Drain(1, 0.0);
        for (size_t k = 0; k < n; ++k) {
            flow[static_cast<size_t>(rivers.cell[k])] = rivers.flow[k];
        }
        std::vector<float>().swap(rivers.rain);
        WidenValleys(rivers, climate, height);
        SaveDrainage(folder, part, rivers);
        ReturnPart(rivers, number, label);
        Detail("a part drained and widened");
    }
    // From here on a byte tells land (0) from sea (-1).
    std::vector<int8_t> kind(count);
    for (size_t c = 0; c < count; ++c) {
        kind[c] = number[c] == kSea ? int8_t{-1} : int8_t{0};
    }
    std::vector<int32_t>().swap(number);
    Soften(g, height, kind, 0.45);
    Detail("softened");
    float* shore = static_cast<float*>(shoreFile.MutableData());
    if (!shore) {  // the last grid took all the land at once
        shore = MapScratch<float>(shoreFile, folder + "/shore.f32", count);
        Parallel(g.Count(), [&](int64_t from, int64_t to, int) {
            for (int64_t c = from; c < to; ++c) {
                shore[static_cast<size_t>(c)] = static_cast<float>(planner.Shore(g.Dir(c)));
            }
        });
        Detail("shore");
    }
    FinishShape(g, layout, planner, shore, kind, height);
    Detail("shape finished");
    std::vector<uint8_t> frozen;
    Freeze(g, layout, climate, shore, kind, height, frozen);
    shoreFile.Close();
    Detail("frozen");
    for (int part = 0; part < parts; ++part) {
        CutChannels(g, LoadDrainage(folder, part), flow, height);
        std::remove(DrainagePath(folder, part).c_str());
        Detail("channels cut");
    }
    FindSea(g, kind, height);
    Say("Valley floors, sea floor, sunken coasts, craters");
    DigLakes(g, layout, climate, flow, kind, frozen, height);
    Detail("lakes dug");
    std::vector<float> lake(count, kNoLake);
    FillLakes(g, climate, kind, frozen, height, lake);
    std::vector<uint8_t>().swap(frozen);

    Write(folder + "/height.f32", height);
    Write(folder + "/lake.f32", lake);
    {
        std::vector<uint8_t> sea(count);
        for (size_t c = 0; c < count; ++c) {
            sea[c] = kind[c] < 0 ? 1 : 0;
        }
        Write(folder + "/sea.u8", sea);
    }
    std::vector<float>().swap(height);
    std::vector<float>().swap(lake);
    std::vector<int8_t>().swap(kind);
    Detail("heights, lakes and sea written");
    {
        terrain::MappedFile heightFile, lakeFile, seaFile;
        Paint(g, layout, climate, MapOld<uint8_t>(seaFile, folder + "/sea.u8", count), MapOld<float>(heightFile, folder + "/height.f32", count),
              MapOld<float>(lakeFile, folder + "/lake.f32", count), flow, folder);
    }
    flowFile.Close();
    const Grid coarse(std::max(64, g.m / 4));
    std::vector<float> mean(static_cast<size_t>(coarse.Count())), season(mean.size()), rain(mean.size());
    Parallel(coarse.Count(), [&](int64_t from, int64_t to, int) {
        for (int64_t c = from; c < to; ++c) {
            const Vec3d d = coarse.Dir(c);
            mean[static_cast<size_t>(c)] = static_cast<float>(climate.Mean(d, 0.0));
            season[static_cast<size_t>(c)] = static_cast<float>(climate.Swing(d));
            rain[static_cast<size_t>(c)] = static_cast<float>(climate.Rain(d));
        }
    });
    Write(folder + "/temperature.f32", mean);
    Write(folder + "/season.f32", season);
    Write(folder + "/rain.f32", rain);
    Say("Written");
    return 0;
}
