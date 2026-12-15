// planetgen: the cube-sphere grid (cell centres), threads, and the climate.
#pragma once

#include "layout.h"

#include "Terrain/CubeSphere.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <thread>

inline void Parallel(int64_t count, const std::function<void(int64_t, int64_t, int)>& body, int64_t grain = 4096) {
    const int threads = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
    std::atomic<int64_t> next{0};
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t) {
        pool.emplace_back([&, t] {
            for (int64_t from; (from = next.fetch_add(grain)) < count;) {
                body(from, std::min(count, from + grain), t);
            }
        });
    }
    for (std::thread& thread : pool) {
        thread.join();
    }
}

inline void Say(const std::string& what) {
    static const auto start = std::chrono::steady_clock::now();
    std::printf("%6.1f s  %s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), what.c_str());
    std::fflush(stdout);
}

struct Grid {
    int m = 0;
    std::vector<double> t;  // tan(pi/4 u) at cell centres

    explicit Grid(int cells) : m(cells), t(static_cast<size_t>(cells)) {
        for (int i = 0; i < m; ++i) {
            t[static_cast<size_t>(i)] = std::tan(0.25 * kPi * U(i));
        }
    }
    double U(int i) const { return -1.0 + (2.0 * i + 1.0) / m; }
    int64_t Count() const { return 6ll * m * m; }
    double CellKm() const { return gRadiusKm * 0.5 * kPi / m; }
    int64_t Index(int f, int i, int j) const { return (static_cast<int64_t>(f) * m + j) * m + i; }
    void Split(int64_t c, int& f, int& i, int& j) const {
        i = static_cast<int>(c % m);
        c /= m;
        j = static_cast<int>(c % m);
        f = static_cast<int>(c / m);
    }
    Vec3d Dir(int f, int i, int j) const {
        const terrain::FaceAxes& a = terrain::Face(f);
        return (a.normal + a.axisU * t[static_cast<size_t>(i)] + a.axisV * t[static_cast<size_t>(j)]).Normalized();
    }
    Vec3d Dir(int64_t c) const {
        int f, i, j;
        Split(c, f, i, j);
        return Dir(f, i, j);
    }
    int64_t CellOf(const Vec3d& d) const {
        const terrain::FacePoint p = terrain::DirectionToFace(d);
        const int i = std::clamp(static_cast<int>(0.5 * (p.u + 1.0) * m), 0, m - 1), j = std::clamp(static_cast<int>(0.5 * (p.v + 1.0) * m), 0, m - 1);
        return Index(p.face, i, j);
    }
    // Neighbour k (0-7, anticlockwise from +u).
    int64_t Next(int f, int i, int j, int k) const {
        static const int du[8] = {1, 1, 0, -1, -1, -1, 0, 1}, dv[8] = {0, 1, 1, 1, 0, -1, -1, -1};
        const int a = i + du[k], b = j + dv[k];
        if (a >= 0 && b >= 0 && a < m && b < m) {
            return Index(f, a, b);
        }
        return CellOf(terrain::FaceToDirection(f, U(a), U(b)));
    }
    // Distances (km) to the eight neighbours.
    void Steps(int i, int j, double out[8]) const {
        const double tu = t[static_cast<size_t>(i)], tv = t[static_cast<size_t>(j)];
        const double su = 1.0 + tu * tu, sv = 1.0 + tv * tv, s = su + sv - 1.0;
        const double cell = CellKm();
        const double hu = cell * su * std::sqrt(sv) / s, hv = cell * sv * std::sqrt(su) / s;
        const double skew = -tu * tv / std::sqrt(su * sv);
        out[0] = out[4] = hu;
        out[2] = out[6] = hv;
        out[1] = out[5] = std::sqrt(hu * hu + hv * hv + 2.0 * hu * hv * skew);
        out[3] = out[7] = std::sqrt(hu * hu + hv * hv - 2.0 * hu * hv * skew);
    }
    double Area(int i, int j) const {  // km2
        const double tu = t[static_cast<size_t>(i)], tv = t[static_cast<size_t>(j)];
        const double su = 1.0 + tu * tu, sv = 1.0 + tv * tv, s = su + sv - 1.0;
        return CellKm() * CellKm() * su * sv / (s * std::sqrt(s));
    }
};

// Catmull-Rom in a face's own coordinates, from another grid. Past the face's edges it reads the
// cells of the faces beyond: clamped there, each new grid started with a strip along every edge
// that was flat across it, and rivers ran down those strips, along the edges.
inline float SampleFace(const std::vector<float>& from, const Grid& g, int face, double u, double v) {
    const double x = 0.5 * (u + 1.0) * g.m - 0.5, y = 0.5 * (v + 1.0) * g.m - 0.5;
    const int i = static_cast<int>(std::floor(x)), j = static_cast<int>(std::floor(y));
    auto weights = [](double t, double w[4]) {
        w[0] = 0.5 * (-t + 2 * t * t - t * t * t);
        w[1] = 0.5 * (2 - 5 * t * t + 3 * t * t * t);
        w[2] = 0.5 * (t + 4 * t * t - 3 * t * t * t);
        w[3] = 0.5 * (-t * t + t * t * t);
    };
    double wx[4], wy[4];
    weights(x - i, wx);
    weights(y - j, wy);
    double sum = 0.0;
    for (int b = 0; b < 4; ++b) {
        const int jj = j + b - 1;
        for (int a = 0; a < 4; ++a) {
            const int ii = i + a - 1;
            const bool inside = ii >= 0 && jj >= 0 && ii < g.m && jj < g.m;
            const int64_t c = inside ? g.Index(face, ii, jj) : g.CellOf(terrain::FaceToDirection(face, g.U(ii), g.U(jj)));
            sum += wx[a] * wy[b] * from[static_cast<size_t>(c)];
        }
    }
    return static_cast<float>(sum);
}

// --- Climate -----------------------------------------------------------------------

// On a latitude-longitude grid: what the rivers and the plants need. The winds of two half years
// carry moisture from the seas and drop it where air rises and against mountains.
class Climate {
public:
    static constexpr int W = 720, H = 360;

    void Build(const Grid& g, const std::vector<float>& height, uint32_t seed) {
        std::vector<float> land(kCells, 0.0f), elevation(kCells, 0.0f), count(kCells, 0.0f);
        const int step = std::max(1, g.m / 512);
        for (int f = 0; f < 6; ++f) {
            for (int j = 0; j < g.m; j += step) {
                for (int i = 0; i < g.m; i += step) {
                    const size_t c = Cell(g.Dir(f, i, j));
                    const float h = height[static_cast<size_t>(g.Index(f, i, j))];
                    land[c] += h > 0.0f ? 1.0f : 0.0f;
                    elevation[c] += std::max(h, 0.0f);
                    count[c] += 1.0f;
                }
            }
        }
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const size_t c = At(x, y);
                if (count[c] <= 0.0f) {  // columns near the poles are narrower than cells
                    const float h = height[static_cast<size_t>(g.CellOf(Direction(Lat(y), Lon(x))))];
                    land[c] = h > 0.0f ? 1.0f : 0.0f;
                    elevation[c] = std::max(h, 0.0f);
                } else {
                    land[c] /= count[c];
                    elevation[c] /= count[c];
                }
            }
        }
        const std::vector<float> inland = Blur(land, 9), wide = Blur(land, 28), smooth = Blur(elevation, 1);
        rain_.assign(kCells, 0.0f);
        for (const double summer : {1.0, -1.0}) {
            HalfYear(land, inland, wide, smooth, summer, seed);
        }
        for (float& rain : rain_) {
            rain = static_cast<float>(1000.0 * std::pow(rain / 1000.0, 1.3));  // sharper: deserts and rain forests
        }
        rain_ = Blur(rain_, 1);
        mean_.assign(kCells, 0.0f);
        season_.assign(kCells, 0.0f);
        for (int y = 0; y < H; ++y) {
            const double s = std::fabs(std::sin(Lat(y) * kDeg));
            for (int x = 0; x < W; ++x) {
                const size_t c = At(x, y);
                // At sea level: hot as far as 25 degrees, then colder to the poles; the insides of continents swing more.
                mean_[c] = static_cast<float>(28.0 - 44.0 * std::pow(s, 2.6) - 3.0 * inland[c] * s);
                season_[c] = static_cast<float>(s * (4.5 + 21.0 * std::pow(static_cast<double>(inland[c]), 1.3)));
            }
        }
    }

    // Annual mean (C) at a height (m), half the difference between summer and winter (C), rain (mm a year).
    double Mean(const Vec3d& d, double height) const { return Sample(mean_, d) - 6.2e-3 * std::max(height, 0.0); }
    double Swing(const Vec3d& d) const { return Sample(season_, d); }
    double Rain(const Vec3d& d) const { return Sample(rain_, d); }

private:
    static constexpr size_t kCells = static_cast<size_t>(W) * H;
    static double Lat(int y) { return 90.0 - (y + 0.5) * 180.0 / H; }
    static double Lon(int x) { return (x + 0.5) * 360.0 / W - 180.0; }
    static size_t At(int x, int y) { return static_cast<size_t>(std::clamp(y, 0, H - 1)) * W + static_cast<size_t>((x + 4 * W) % W); }
    static size_t Cell(const Vec3d& d) {
        return At(static_cast<int>((std::atan2(d.y, d.x) / kDeg + 180.0) / 360.0 * W), static_cast<int>((90.0 - LatitudeDeg(d)) / 180.0 * H));
    }
    static double Bilinear(const std::vector<float>& field, double x, double y) {
        const int i = static_cast<int>(std::floor(x)), j = static_cast<int>(std::floor(y));
        const double fx = x - i, fy = y - j;
        return Mix(Mix(field[At(i, j)], field[At(i + 1, j)], fx), Mix(field[At(i, j + 1)], field[At(i + 1, j + 1)], fx), fy);
    }
    static double Sample(const std::vector<float>& field, const Vec3d& d) {
        return Bilinear(field, (std::atan2(d.y, d.x) / kDeg + 180.0) / 360.0 * W - 0.5, std::clamp((90.0 - LatitudeDeg(d)) / 180.0 * H - 0.5, 0.0, H - 1.0));
    }
    // Three box blurs, r rows each way (as far in km along the parallels).
    static std::vector<float> Blur(std::vector<float> a, int r) {
        std::vector<float> b(a.size());
        for (int pass = 0; pass < 3; ++pass) {
            for (int y = 0; y < H; ++y) {
                const int rx = std::min(static_cast<int>(r / std::max(std::cos(Lat(y) * kDeg), 0.06)), W / 2 - 1);
                double sum = 0.0;
                for (int x = -rx; x <= rx; ++x) {
                    sum += a[At(x, y)];
                }
                for (int x = 0; x < W; ++x) {
                    b[At(x, y)] = static_cast<float>(sum / (2 * rx + 1));
                    sum += a[At(x + rx + 1, y)] - a[At(x - rx, y)];
                }
            }
            for (int x = 0; x < W; ++x) {
                for (int y = 0; y < H; ++y) {
                    double sum = 0.0;
                    for (int k = -r; k <= r; ++k) {
                        sum += b[At(x, y + k)];
                    }
                    a[At(x, y)] = static_cast<float>(sum / (2 * r + 1));
                }
            }
        }
        return a;
    }

    void HalfYear(const std::vector<float>& land, const std::vector<float>& inland, const std::vector<float>& wide, const std::vector<float>& elevation,
                  double northSummer, uint32_t seed) {
        std::vector<float> east(kCells), north(kCells), q(kCells, 0.4f), next(kCells), drops(kCells, 0.0f), rise(kCells), holds(kCells), sinking(kCells);
        for (int y = 0; y < H; ++y) {
            const double lat = Lat(y), polar = std::fabs(lat), side = lat > 0 ? 1.0 : -1.0;
            for (int x = 0; x < W; ++x) {
                const size_t c = At(x, y);
                const Vec3d km = Direction(lat, Lon(x)) * gRadiusKm;
                // Where the trade winds meet and air rises: follows the sun, further over land.
                const double belt = northSummer * (7.0 + 11.0 * Smooth(0.2, 0.75, wide[c]));
                const double away = lat - belt, near = std::fabs(away);
                // Trades blow towards the belt from the east; what has crossed the equator turns and comes from the west (the monsoon).
                const bool crossed = lat * belt > 0.0 && polar < std::fabs(belt);
                double u = (crossed ? 3.5 : -5.5) * Smooth(0.0, 9.0, near) * Smooth(32.0, 20.0, near);
                double v = -(away > 0 ? 1.0 : -1.0) * 2.6 * Smooth(0.0, 6.0, near) * Smooth(30.0, 14.0, near);
                const double west = Smooth(26.0, 42.0, polar) * Smooth(70.0, 58.0, polar);
                u += 8.5 * west;
                v += side * 1.3 * west;
                const double cap = Smooth(62.0, 74.0, polar);
                u -= 4.0 * cap;
                v -= side * 1.2 * cap;
                east[c] = static_cast<float>(u + 2.2 * Fbm(km, 900.0, 3, 0.5, seed + 51));
                north[c] = static_cast<float>(v + 2.2 * Fbm(km, 900.0, 3, 0.5, seed + 52));
                const double summer = northSummer * side, s = std::fabs(std::sin(lat * kDeg));
                const double warmth = 27.5 - 44.0 * std::pow(s, 2.6) + summer * s * (4.0 + 18.0 * inland[c]);
                holds[c] = static_cast<float>(std::exp(0.045 * (warmth - 27.0)));
                double up = 1.35 * std::exp(-std::pow(away / 7.5, 2.0));
                up += 0.55 * std::exp(-std::pow((polar - 50.0) / 13.0, 2.0));
                up += 0.25 * inland[c] * std::max(summer, 0.0) * Smooth(0.0, 15.0, warmth);
                // The subtropical highs: sinking air, the great deserts.
                sinking[c] = static_cast<float>(std::exp(-std::pow((std::fabs(lat - 5.0 * northSummer) - 27.0) / Option("sinkwide", 10.0), 2.0)));
                up -= Option("sink", 1.0) * sinking[c];
                // Warm seas along the east coasts of continents feed them; the cold currents in the west don't.
                const double eastern = wide[At(x - 26, y)] - wide[At(x + 26, y)];
                up += 0.75 * eastern * std::exp(-std::pow((polar - 27.0) / 9.0, 2.0)) * (eastern > 0.0 ? 1.0 : 0.6);
                rise[c] = static_cast<float>(up);
            }
        }
        constexpr int kSteps = 620;
        for (int step = 0; step < kSteps; ++step) {
            Parallel(H, [&](int64_t from, int64_t to, int) {
                for (int y = static_cast<int>(from); y < to; ++y) {
                    const double across = 1.0 / std::max(std::cos(Lat(y) * kDeg), 0.12);
                    for (int x = 0; x < W; ++x) {
                        const size_t c = At(x, y);
                        // Where this air was a step ago, and a little of what is round it.
                        double here = Bilinear(q, x - 0.085 * east[c] * across, std::clamp(y + 0.085 * north[c], 0.0, H - 1.0));
                        here = Mix(here, 0.25 * (q[At(x - 1, y)] + q[At(x + 1, y)] + q[At(x, y - 1)] + q[At(x, y + 1)]), 0.05);
                        const double climb = std::max(0.0, (east[c] * across * (elevation[At(x + 1, y)] - elevation[At(x - 1, y)]) -
                                                            north[c] * (elevation[At(x, y + 1)] - elevation[At(x, y - 1)])) * 1e-3);
                        const double capacity = std::exp(-elevation[c] / 2600.0);
                        const double rate = 0.006 * std::max(Option("rainfloor", 0.0), 0.60 + 1.6 * rise[c]) + 0.016 * std::min(climb, 6.0) + 0.05 * std::max(0.0, here - capacity);
                        const double rain = here * std::min(rate, 0.3);
                        const double wet = holds[c] * Mix(1.0, 0.66, land[c]);
                        // Land gives back less water than the sea; under the subtropical highs, dry land, where
                        // little falls, much less still (elsewhere plants and lakes keep giving).
                        const double dryLand = Option("landgive", 0.4) * Mix(Option("drygive", 0.1), 1.0, Smooth(0.0, 0.0025, rain));
                        const double giving = Mix(1.0, Mix(Option("wetgive", 0.62), dryLand, sinking[c]), land[c]);
                        next[c] = static_cast<float>(here - rain + 0.013 * std::max(0.0, wet - here) * giving);
                        if (step >= kSteps / 2) {
                            drops[c] += static_cast<float>(rain);
                        }
                    }
                }
            }, 8);
            q.swap(next);
        }
        for (size_t c = 0; c < kCells; ++c) {
            rain_[c] += static_cast<float>(drops[c] / (0.5 * kSteps) * 1.7e5);
        }
    }

    std::vector<float> mean_, season_, rain_;
};
