#include "Weather/AirFlow.h"

#include "Terrain/Noise.h"
#include "Weather/WeatherModel.h"
#include "WeatherMath.h"

#include <algorithm>
#include <cmath>

namespace weather {

namespace {

constexpr double kEarthRadius = 6371000.0;  // m
constexpr double kPatternWindow = 12.0 * 3600.0;
constexpr double kYoungest = 16.0 * 3600.0;  // a pattern shows from this age on: by then the wind has drawn it out
constexpr double kPolewardOver = 33.0 * 3600.0;
constexpr double kEddyWindow = 4.0 * 86400.0;
constexpr double kEddyDrift = 8.5 * kDegToRad / 86400.0;  // rad/s, eastward
constexpr double kEddyStrength = 1.5e7;                   // m2/s

// The winds' grid, and that of the paths.
constexpr int kWindW = 256, kWindH = 128;
constexpr int kPathW = 512, kPathH = 256;

// Bilinear places in a grid of directions: rows from the north pole, columns from 180 W.
struct Place {
    int r0, r1, c0, c1;
    double fr, fc;
};
Place PlaceOf(const astro::Vec3d& d, int width, int height) {
    const double v = (0.5 - std::asin(std::clamp(d.z, -1.0, 1.0)) / kPi) * height - 0.5;
    const double u = (std::atan2(d.y, d.x) / (2.0 * kPi) + 0.5) * width - 0.5;
    const double row = std::clamp(std::floor(v), 0.0, height - 2.0), col = std::floor(u);
    Place p;
    p.r0 = static_cast<int>(row);
    p.r1 = p.r0 + 1;
    p.fr = std::clamp(v - row, 0.0, 1.0);
    p.fc = u - col;
    p.c0 = (static_cast<int>(col) + width) % width;
    p.c1 = (p.c0 + 1) % width;
    return p;
}

}  // namespace

astro::Vec3d AirFlow::WindAt(const std::vector<Wind>& grid, const astro::Vec3d& direction) {
    const Place p = PlaceOf(direction, kWindW, kWindH);
    const Wind& a = grid[static_cast<size_t>(p.r0) * kWindW + p.c0];
    const Wind& b = grid[static_cast<size_t>(p.r0) * kWindW + p.c1];
    const Wind& c = grid[static_cast<size_t>(p.r1) * kWindW + p.c0];
    const Wind& d = grid[static_cast<size_t>(p.r1) * kWindW + p.c1];
    const double wa = (1.0 - p.fr) * (1.0 - p.fc), wb = (1.0 - p.fr) * p.fc, wc = p.fr * (1.0 - p.fc), wd = p.fr * p.fc;
    return {a.x * wa + b.x * wb + c.x * wc + d.x * wd, a.y * wa + b.y * wb + c.y * wc + d.y * wd, a.z * wa + b.z * wb + c.z * wc + d.z * wd};
}

AirFlow::AirFlow(double ut, uint64_t seed, double declination, const std::vector<std::vector<Storm>>& storms) {
    // Directions, and east and north, at the winds' grid points.
    std::vector<double> sinLat(kWindH), cosLat(kWindH), latitude(kWindH), sinLon(kWindW), cosLon(kWindW);
    for (int r = 0; r < kWindH; ++r) {
        latitude[r] = 90.0 - (r + 0.5) * 180.0 / kWindH;
        sinLat[r] = std::sin(latitude[r] * kDegToRad);
        cosLat[r] = std::cos(latitude[r] * kDegToRad);
    }
    for (int c = 0; c < kWindW; ++c) {
        const double lon = (-180.0 + (c + 0.5) * 360.0 / kWindW) * kDegToRad;
        sinLon[c] = std::sin(lon);
        cosLon[c] = std::cos(lon);
    }

    // The eddies' stream function, in a frame that drifts east with them, one for each window of time.
    const double oldest = ut - (kLevels - 1) * kLevel;
    const int64_t firstWindow = static_cast<int64_t>(std::floor(oldest / kEddyWindow));
    const int64_t lastWindow = static_cast<int64_t>(std::floor(ut / kEddyWindow)) + 1;
    std::vector<std::vector<float>> eddies;
    for (int64_t k = firstWindow; k <= lastWindow; ++k) {
        std::vector<float> psi(static_cast<size_t>(kWindW) * kWindH);
        const astro::Vec3d offset = NoiseOffset(Hash(seed, 301, static_cast<uint64_t>(k)));
        for (int r = 0; r < kWindH; ++r) {
            // Strongest in the storm tracks, weak in the tropics.
            const double a = std::fabs(latitude[r]);
            const double strength = 0.22 + 0.78 * SmoothStep(14.0, 40.0, a) * (1.0 - 0.6 * SmoothStep(60.0, 85.0, a));
            for (int c = 0; c < kWindW; ++c) {
                const astro::Vec3d p(cosLat[r] * cosLon[c], cosLat[r] * sinLon[c], sinLat[r]);
                psi[static_cast<size_t>(r) * kWindW + c] = static_cast<float>(strength * (terrain::SimplexNoise(p * 2.0 + offset) + 0.2 * terrain::SimplexNoise(p * 4.1 - offset)));
            }
        }
        eddies.push_back(std::move(psi));
    }

    // The winds, from now backwards.
    std::vector<std::vector<Wind>> winds(kLevels);
    std::vector<double> psi(static_cast<size_t>(kWindW) * kWindH);
    for (int level = 0; level < kLevels; ++level) {
        const double t = ut - level * kLevel;
        const double position = t / kEddyWindow, window = std::floor(position), f = position - window;
        const size_t index = static_cast<size_t>(static_cast<int64_t>(window) - firstWindow);
        const double norm = kEddyStrength / std::sqrt((1.0 - f) * (1.0 - f) + f * f);
        double shift = kEddyDrift * t / (2.0 * kPi);
        shift = (shift - std::floor(shift)) * kWindW;
        const int whole = static_cast<int>(shift);
        const double part = shift - whole;
        for (int r = 0; r < kWindH; ++r) {
            const size_t row = static_cast<size_t>(r) * kWindW;
            for (int c = 0; c < kWindW; ++c) {
                const size_t a = row + static_cast<size_t>((c - whole + 2 * kWindW) % kWindW), b = row + static_cast<size_t>((c - whole - 1 + 2 * kWindW) % kWindW);
                const double now = eddies[index][a] * (1.0 - part) + eddies[index][b] * part;
                const double next = eddies[index + 1][a] * (1.0 - part) + eddies[index + 1][b] * part;
                psi[row + c] = norm * ((1.0 - f) * now + f * next);
            }
        }
        std::vector<Wind>& grid = winds[static_cast<size_t>(level)];
        grid.resize(static_cast<size_t>(kWindW) * kWindH);
        const double dLat = kPi / kWindH, dLon = 2.0 * kPi / kWindW;
        for (int r = 0; r < kWindH; ++r) {
            const double zonal = 0.8 * SteeringWind(latitude[r], SummerFactor(latitude[r], declination));
            const int up = std::max(r - 1, 0), down = std::min(r + 1, kWindH - 1);
            for (int c = 0; c < kWindW; ++c) {
                const double south = psi[static_cast<size_t>(down) * kWindW + c], north = psi[static_cast<size_t>(up) * kWindW + c];
                const double west = psi[static_cast<size_t>(r) * kWindW + (c + kWindW - 1) % kWindW], east = psi[static_cast<size_t>(r) * kWindW + (c + 1) % kWindW];
                const double e = (zonal - (north - south) / ((down - up) * dLat * kEarthRadius)) / kEarthRadius;
                const double n = (east - west) / (2.0 * dLon * std::max(cosLat[r], 0.05) * kEarthRadius) / kEarthRadius;
                grid[static_cast<size_t>(r) * kWindW + c] = {static_cast<float>(-sinLon[c] * e - sinLat[r] * cosLon[c] * n),
                                                             static_cast<float>(cosLon[c] * e - sinLat[r] * sinLon[c] * n), static_cast<float>(cosLat[r] * n)};
            }
        }
        // The storms turn the air round themselves.
        for (const Storm& storm : storms[static_cast<size_t>(level)]) {
            const bool tropical = storm.kind == StormKind::Tropical;
            const double reach = (tropical ? 2.0 : 1.7) * storm.radius * 1000.0 / kEarthRadius;  // rad
            const double strongest = (tropical ? 0.25 : 0.38) * storm.radius * 1000.0 / kEarthRadius;
            const double speed = (storm.latitude >= 0.0 ? 1.0 : -1.0) * (tropical ? 40.0 : 17.0) * storm.intensity / kEarthRadius;
            const astro::Vec3d centre = Direction(storm.latitude, storm.longitude);
            for (int r = 0; r < kWindH; ++r) {
                if (std::fabs(latitude[r] - storm.latitude) * kDegToRad > reach) {
                    continue;
                }
                for (int c = 0; c < kWindW; ++c) {
                    const astro::Vec3d p(cosLat[r] * cosLon[c], cosLat[r] * sinLon[c], sinLat[r]);
                    const double distance = (p - centre).Length();
                    if (distance > reach || distance < 1e-6) {
                        continue;
                    }
                    const double q = distance / strongest;
                    const double v = speed * 2.0 * q / (1.0 + q * q) * (1.0 - SmoothStep(0.6 * reach, reach, distance));
                    const astro::Vec3d around = Cross(centre, p) / distance * v;
                    Wind& w = grid[static_cast<size_t>(r) * kWindW + c];
                    w.x += static_cast<float>(around.x);
                    w.y += static_cast<float>(around.y);
                    w.z += static_cast<float>(around.z);
                }
            }
        }
    }

    // Every cell's air, followed back.
    const double position = ut / kPatternWindow;
    pattern_ = static_cast<int64_t>(std::floor(position));
    weight_ = position - std::floor(position);
    const double ages[2] = {kYoungest + weight_ * kPatternWindow, kYoungest + (1.0 + weight_) * kPatternWindow};
    cells_.resize(static_cast<size_t>(kPathW) * kPathH);
    for (int r = 0; r < kPathH; ++r) {
        const double lat = 90.0 - (r + 0.5) * 180.0 / kPathH;
        for (int c = 0; c < kPathW; ++c) {
            Cell& cell = cells_[static_cast<size_t>(r) * kPathW + c];
            astro::Vec3d p = Direction(lat, -180.0 + (c + 0.5) * 360.0 / kPathW), before;
            for (double age = 0.0; age < ages[1]; age += kStep) {
                const double at = (age + 0.5 * kStep) / kLevel;
                const int level = std::min(static_cast<int>(at), kLevels - 2);
                const double f = std::min(at - level, 1.0);
                const astro::Vec3d v = WindAt(winds[static_cast<size_t>(level)], p) * (1.0 - f) + WindAt(winds[static_cast<size_t>(level) + 1], p) * f;
                // The wind in the middle of the step, from this one and the last.
                const astro::Vec3d middle = age > 0.0 ? v * 1.5 - before * 0.5 : v;
                before = v;
                const astro::Vec3d next = (p - middle * kStep).Normalized();
                for (int i = 0; i < 2; ++i) {
                    if (ages[i] > age && ages[i] <= age + kStep) {
                        const astro::Vec3d then = (p + (next - p) * ((ages[i] - age) / kStep)).Normalized();
                        cell.from[i][0] = static_cast<float>(then.x);
                        cell.from[i][1] = static_cast<float>(then.y);
                        cell.from[i][2] = static_cast<float>(then.z);
                    }
                }
                if (age < kPolewardOver && age + kStep >= kPolewardOver) {
                    // (Near the equator neither way is poleward.)
                    const double side = std::clamp(lat / 8.0, -1.0, 1.0);
                    cell.poleward = static_cast<float>(side * (lat - std::asin(std::clamp(next.z, -1.0, 1.0)) / kDegToRad));
                }
                p = next;
            }
        }
    }
    wind_ = std::move(winds[0]);
    for (int r = 0; r < kPathH; ++r) {
        const int up = std::max(r - 1, 0), down = std::min(r + 1, kPathH - 1);
        const double wide = std::max(std::cos((90.0 - (r + 0.5) * 180.0 / kPathH) * kDegToRad), 0.05) * 2.0 * 360.0 / kPathW, high = (down - up) * 180.0 / kPathH;
        for (int c = 0; c < kPathW; ++c) {
            const double across = cells_[static_cast<size_t>(r) * kPathW + (c + 1) % kPathW].poleward - cells_[static_cast<size_t>(r) * kPathW + (c + kPathW - 1) % kPathW].poleward;
            const double along = cells_[static_cast<size_t>(up) * kPathW + c].poleward - cells_[static_cast<size_t>(down) * kPathW + c].poleward;
            cells_[static_cast<size_t>(r) * kPathW + c].front = static_cast<float>(std::hypot(across / wide, along / high));
        }
    }
}

AirPath AirFlow::At(const astro::Vec3d& direction) const {
    const Place p = PlaceOf(direction, kPathW, kPathH);
    const Cell* corners[4] = {&cells_[static_cast<size_t>(p.r0) * kPathW + p.c0], &cells_[static_cast<size_t>(p.r0) * kPathW + p.c1],
                              &cells_[static_cast<size_t>(p.r1) * kPathW + p.c0], &cells_[static_cast<size_t>(p.r1) * kPathW + p.c1]};
    const double weights[4] = {(1.0 - p.fr) * (1.0 - p.fc), (1.0 - p.fr) * p.fc, p.fr * (1.0 - p.fc), p.fr * p.fc};
    AirPath path;
    path.weight[0] = weight_;
    path.weight[1] = 1.0 - weight_;
    path.pattern[0] = pattern_;
    path.pattern[1] = pattern_ - 1;
    for (int k = 0; k < 4; ++k) {
        for (int i = 0; i < 2; ++i) {
            path.from[i] += astro::Vec3d(corners[k]->from[i][0], corners[k]->from[i][1], corners[k]->from[i][2]) * weights[k];
        }
        path.poleward += corners[k]->poleward * weights[k];
        path.front += corners[k]->front * weights[k];
    }
    path.from[0] = path.from[0].Normalized();
    path.from[1] = path.from[1].Normalized();
    const astro::Vec3d wind = WindAt(wind_, direction) * kEarthRadius;
    const double across = std::max(std::hypot(direction.x, direction.y), 1e-6);
    path.windEast = (direction.x * wind.y - direction.y * wind.x) / across;
    path.windNorth = wind.z / across;
    return path;
}

}  // namespace weather
