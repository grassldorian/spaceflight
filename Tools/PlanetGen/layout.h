// planetgen: the layout file (Data/Planet/home.txt) and what it says about any place: how far the
// coast is, how fast the ground rises, how hard its rock is.
#pragma once

#include "Terrain/Noise.h"

#include "Astro/Vec3d.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using astro::Vec3d;

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;

inline double gRadiusKm = 1274.2;

// Settings given on the command line (name=value), for trying changes.
inline std::map<std::string, double> gOptions;
inline double Option(const std::string& name, double fallback) {
    const auto found = gOptions.find(name);
    return found == gOptions.end() ? fallback : found->second;
}

inline double Smooth(double a, double b, double x) {
    const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}
inline double Mix(double a, double b, double t) { return a + (b - a) * t; }

inline uint64_t Hash(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}
inline double Unit(uint64_t h) { return static_cast<double>(h >> 11) / 9007199254740992.0; }

// --- Noise -------------------------------------------------------------------------

// Sum of octaves in about [-1, 1], wavelength in km.
inline double Fbm(const Vec3d& km, double wavelength, int octaves, double persistence, uint32_t seed) {
    const uint64_t h = Hash(seed + 77u);
    Vec3d q = km / wavelength + Vec3d(Unit(h), Unit(Hash(h)), Unit(Hash(h + 1))) * 100.0;
    double sum = 0.0, amplitude = 1.0, total = 0.0;
    for (int i = 0; i < octaves; ++i) {
        sum += amplitude * terrain::SimplexNoise(q);
        total += amplitude;
        amplitude *= persistence;
        q = q * 2.03 + Vec3d(11.3, 7.1, 3.7);
    }
    return sum / total;
}

// Sharp crests, [0, 1].
inline double Ridged(const Vec3d& km, double wavelength, int octaves, double persistence, uint32_t seed) {
    const uint64_t h = Hash(seed + 991u);
    Vec3d q = km / wavelength + Vec3d(Unit(h), Unit(Hash(h)), Unit(Hash(h + 1))) * 100.0;
    double sum = 0.0, amplitude = 1.0, total = 0.0, weight = 1.0;
    for (int i = 0; i < octaves; ++i) {
        double r = 1.0 - std::fabs(terrain::SimplexNoise(q));
        r *= r;
        sum += amplitude * r * weight;
        total += amplitude;
        weight = std::clamp(r * 1.6, 0.0, 1.0);
        amplitude *= persistence;
        q = q * 2.07 + Vec3d(5.3, 1.7, 9.2);
    }
    return sum / total;
}

// --- Layout ------------------------------------------------------------------------

inline Vec3d Direction(double latDeg, double lonDeg) {
    const double la = latDeg * kDeg, lo = lonDeg * kDeg;
    return {std::cos(la) * std::cos(lo), std::cos(la) * std::sin(lo), std::sin(la)};
}

inline double LatitudeDeg(const Vec3d& d) { return std::asin(std::clamp(d.z, -1.0, 1.0)) / kDeg; }

inline double KmBetween(const Vec3d& a, const Vec3d& b) { return std::acos(std::clamp(astro::Dot(a, b), -1.0, 1.0)) * gRadiusKm; }

inline void EastNorth(const Vec3d& d, Vec3d& east, Vec3d& north) {
    east = astro::Cross(Vec3d(0, 0, 1), d).Normalized();
    north = astro::Cross(d, east);
}

// An ellipse: radius km, stretched along a bearing (and narrowed across it).
struct Blob {
    std::string name;
    Vec3d centre, east, north;
    double radius = 100.0, stretch = 1.0, cosB = 1.0, sinB = 0.0, value = 0.0;

    // km inside the edge (positive) or outside it.
    double Inside(const Vec3d& d) const {
        const double angle = KmBetween(d, centre);
        double x = astro::Dot(d, east), y = astro::Dot(d, north);
        const double flat = std::sqrt(x * x + y * y);
        if (flat > 1e-9) {
            x *= angle / flat;
            y *= angle / flat;
        }
        const double along = x * sinB + y * cosB, across = x * cosB - y * sinB;
        return radius - std::sqrt(along * along / (stretch * stretch) + across * across * stretch * stretch);
    }
};

struct Line {
    std::string name;
    std::vector<Vec3d> points;
    std::vector<double> at;  // km along
    double width = 100.0, value = 0.0, hardness = 1.0;

    double Distance(const Vec3d& d, double& along) const {
        double best = 1e9;
        for (size_t i = 0; i + 1 < points.size(); ++i) {
            const Vec3d a = points[i], ab = points[i + 1] - points[i];
            const double t = std::clamp(astro::Dot(d - a, ab) / std::max(astro::Dot(ab, ab), 1e-12), 0.0, 1.0);
            const double distance = KmBetween(d, (a + ab * t).Normalized());
            if (distance < best) {
                best = distance;
                along = Mix(at[i], at[i + 1], t);
            }
        }
        return best;
    }
};

struct Layout {
    uint32_t seed = 1;
    double grow = 0.0;  // km: every coast moves out
    std::vector<Blob> land, sea, isles, broken, plateaus, shields, lakes, craters, volcanoes;
    std::vector<Line> ranges, hills, ridges, trenches, islands, rifts;
    Vec3d site, siteEast, siteNorth;
    double siteCoastKm = 3.0;
    bool hasSite = false;
};

// One thing a line; # starts a comment.
//   land|sea|isle       name lat lon radius [stretch bearing]           (isles rise again inside seas)
//   broken              name lat lon radius value [stretch bearing]     (value: how much more frayed the coasts are there)
//   plateau|shield|lake|crater|volcano  name lat lon radius value [stretch bearing]
//   range|hills|ridge|trench|islands|rift  name width value hardness lat,lon lat,lon ...
//   site lat lon km-to-the-coast-in-the-east        seed n        radius km        grow km (every coast, outwards)
inline bool ReadLayout(const std::string& path, Layout& out) {
    std::ifstream file(path);
    if (!file) {
        std::printf("can't open %s\n", path.c_str());
        return false;
    }
    std::string text;
    int number = 0;
    while (std::getline(file, text)) {
        ++number;
        text = text.substr(0, text.find('#'));
        std::istringstream line(text);
        std::string kind;
        if (!(line >> kind)) {
            continue;
        }
        auto readBlob = [&](std::vector<Blob>& to, bool hasValue) {
            Blob b;
            double lat = 0, lon = 0, bearing = 0;
            if (!(line >> b.name >> lat >> lon >> b.radius) || (hasValue && !(line >> b.value))) {
                return false;
            }
            if (double stretch = 1.0; line >> stretch) {
                b.stretch = std::max(stretch, 0.1);
                line >> bearing;
            }
            b.centre = Direction(lat, lon);
            EastNorth(b.centre, b.east, b.north);
            b.cosB = std::cos(bearing * kDeg);
            b.sinB = std::sin(bearing * kDeg);
            to.push_back(b);
            return true;
        };
        auto readLine = [&](std::vector<Line>& to) {
            Line l;
            if (!(line >> l.name >> l.width >> l.value >> l.hardness)) {
                return false;
            }
            std::string point;
            while (line >> point) {
                double lat = 0, lon = 0;
                if (std::sscanf(point.c_str(), "%lf,%lf", &lat, &lon) != 2) {
                    return false;
                }
                l.points.push_back(Direction(lat, lon));
            }
            if (l.points.size() < 2) {
                return false;
            }
            l.at.push_back(0.0);
            for (size_t i = 1; i < l.points.size(); ++i) {
                l.at.push_back(l.at.back() + KmBetween(l.points[i - 1], l.points[i]));
            }
            to.push_back(l);
            return true;
        };
        bool ok = false;
        if (kind == "seed") ok = static_cast<bool>(line >> out.seed);
        else if (kind == "grow") ok = static_cast<bool>(line >> out.grow);
        else if (kind == "radius") ok = static_cast<bool>(line >> gRadiusKm);
        else if (kind == "land") ok = readBlob(out.land, false);
        else if (kind == "sea") ok = readBlob(out.sea, false);
        else if (kind == "isle") ok = readBlob(out.isles, false);
        else if (kind == "broken") ok = readBlob(out.broken, true);
        else if (kind == "plateau") ok = readBlob(out.plateaus, true);
        else if (kind == "shield") ok = readBlob(out.shields, true);
        else if (kind == "lake") ok = readBlob(out.lakes, true);
        else if (kind == "crater") ok = readBlob(out.craters, true);
        else if (kind == "volcano") ok = readBlob(out.volcanoes, true);
        else if (kind == "range") ok = readLine(out.ranges);
        else if (kind == "hills") ok = readLine(out.hills);
        else if (kind == "ridge") ok = readLine(out.ridges);
        else if (kind == "trench") ok = readLine(out.trenches);
        else if (kind == "islands") ok = readLine(out.islands);
        else if (kind == "rift") ok = readLine(out.rifts);
        else if (kind == "site") {
            double lat = 0, lon = 0;
            ok = static_cast<bool>(line >> lat >> lon >> out.siteCoastKm);
            out.site = Direction(lat, lon);
            EastNorth(out.site, out.siteEast, out.siteNorth);
            out.hasSite = true;
        }
        if (!ok) {
            std::printf("%s line %d: can't read '%s'\n", path.c_str(), number, text.c_str());
            return false;
        }
    }
    return true;
}

// --- What the layout says about a place --------------------------------------------

struct Ground {
    double uplift = 0.0;    // m per million years
    double erodible = 1.0;  // times the usual
    double start = 0.0;     // m: the land before the rivers work on it
};

class Planner {
public:
    explicit Planner(const Layout& layout) : layout_(layout) {
        // Islands: cones along their lines, each a little off it.
        for (const Line& line : layout.islands) {
            const double length = line.at.back();
            uint64_t h = layout.seed;
            for (const char c : line.name) {
                h = Hash(h * 131 + static_cast<unsigned char>(c));
            }
            auto random = [&h] { return Unit(h = Hash(h)); };
            for (double at = 0.0; at < length;) {
                size_t i = 1;
                while (i + 1 < line.at.size() && line.at[i] < at) {
                    ++i;
                }
                const double t = (at - line.at[i - 1]) / std::max(line.at[i] - line.at[i - 1], 1e-6);
                Vec3d d = (line.points[i - 1] * (1.0 - t) + line.points[i] * t).Normalized(), east, north;
                EastNorth(d, east, north);
                const double size = 0.35 + 1.1 * std::pow(random(), 1.8);
                const double a = random() * 2.0 * kPi;
                d = (d + (east * std::cos(a) + north * std::sin(a)) * (0.35 * line.width * random() / gRadiusKm)).Normalized();
                cones_.push_back({d, line.width * size, line.value * (0.4 + 0.75 * size)});
                at += line.width * line.hardness * (0.6 + 1.2 * random()) * (0.6 + 0.5 * size);
            }
        }
    }

    // km to the coast, positive on land.
    double Shore(const Vec3d& d) const {
        const Vec3d km = d * gRadiusKm;
        const uint32_t s = layout_.seed;
        // Big bends, then frayed edges: bays and headlands at every size.
        const Vec3d bend(Fbm(km, 950.0, 5, 0.5, s + 1), Fbm(km, 950.0, 5, 0.5, s + 2), Fbm(km, 950.0, 5, 0.5, s + 3));
        const Vec3d q = (km + bend * 210.0).Normalized();
        double land = -1e4;
        for (const Blob& blob : layout_.land) {
            land = SmoothMax(land, blob.Inside(q), 70.0);
        }
        for (const Blob& blob : layout_.sea) {
            land = -SmoothMax(-land, blob.Inside(q), 35.0);
        }
        for (const Blob& blob : layout_.isles) {
            land = SmoothMax(land, blob.Inside(q), 20.0);
        }
        double frayed = 1.0;
        for (const Blob& blob : layout_.broken) {
            frayed = std::max(frayed, Mix(1.0, blob.value, Smooth(-0.3 * blob.radius, 0.3 * blob.radius, blob.Inside(d))));
        }
        const double rough = 0.56 + 0.08 * Fbm(km, 700.0, 2, 0.5, s + 5) + 0.04 * Smooth(40.0, 60.0, std::fabs(LatitudeDeg(d)));
        land += layout_.grow + 360.0 * frayed * Fbm(km, 560.0, 10, rough, s + 4);
        // Gulfs and peninsulas, many on some coasts and hardly any on others.
        land += 210.0 * frayed * Smooth(-0.45, 0.45, Fbm(km, 800.0, 2, 0.5, s + 9)) * Fbm(km, 230.0, 8, 0.58, s + 10);
        for (const Cone& cone : cones_) {
            const double away = KmBetween(d, cone.at);
            if (away < 4.0 * cone.radius) {
                land = std::max(land, 0.55 * cone.radius - away + 0.5 * cone.radius * Fbm(km, 1.6 * cone.radius, 5, 0.55, s + 6));
            }
        }
        if (layout_.hasSite) {
            // The launch site keeps its place: a straight coast facing east.
            const double away = KmBetween(d, layout_.site);
            if (away < 160.0) {
                const double x = astro::Dot(d, layout_.siteEast) * gRadiusKm, y = std::fabs(astro::Dot(d, layout_.siteNorth) * gRadiusKm);
                const double wander = 14.0 * Smooth(5.0, 60.0, y) * Fbm(km, 45.0, 6, 0.5, s + 7) + 2.5 * Smooth(3.0, 12.0, y) * Fbm(km, 9.0, 5, 0.5, s + 8);
                land = Mix(land, layout_.siteCoastKm - x + wander, 1.0 - Smooth(45.0, 150.0, away));
            }
        }
        return land;
    }

    // The ground at a place on land.
    Ground At(const Vec3d& d, double shore) const {
        Ground g;
        const Vec3d km = d * gRadiusKm;
        const uint32_t s = layout_.seed;
        const Vec3d bend(Fbm(km, 340.0, 5, 0.55, s + 11), Fbm(km, 340.0, 5, 0.55, s + 12), Fbm(km, 340.0, 5, 0.55, s + 13));
        const Vec3d q = (km + bend * 80.0).Normalized();
        // Plains, rolling country and uplands; rock of every hardness.
        const double rolling = Fbm(km, 520.0, 4, 0.5, s + 14);
        g.uplift = Option("base", 70.0) + 380.0 * std::pow(Smooth(-0.15, 0.7, rolling), 1.6);
        // Hill country: more than half the land, in patches that rise faster than the plains round them, so the
        // rivers carve them into hills and valleys a few hundred metres deep.
        const double hills = Smooth(Option("hillfrom", -0.15), Option("hillto", 0.35), Fbm(km + bend * 40.0, Option("hillsize", 150.0), 3, 0.5, s + 24));
        g.uplift += Option("hills", 300.0) * hills * (0.55 + 0.45 * Smooth(-0.4, 0.4, Fbm(km, 45.0, 2, 0.5, s + 25)));
        g.start = 12.0 + 1.1 * std::min(shore, 120.0) * (1.0 + 0.6 * rolling);
        g.erodible = std::exp(0.75 * Fbm(km, 170.0, 5, 0.6, s + 15));
        // Lesser ranges that the layout doesn't name.
        const double chain = Smooth(0.55, 0.92, Ridged((km + bend * 60.0), 520.0, 3, 0.45, s + 21)) * Smooth(-0.1, 0.35, Fbm(km, 900.0, 2, 0.5, s + 22));
        double mountains = 950.0 * chain * (0.5 + 0.8 * Smooth(-0.5, 0.6, Fbm(km, 110.0, 3, 0.55, s + 23)));
        for (const Line& range : layout_.ranges) {
            double along = 0.0;
            const double away = range.Distance(q, along);
            if (away < 6.0 * range.width) {
                // The range, and the foothills and high valleys on both sides of it.
                const double part = std::exp(-std::pow(away / range.width, 2.0) * 1.5) + 0.11 * std::exp(-std::pow(away / (2.6 * range.width), 2.0));
                const double ends = Smooth(0.0, 0.9 * range.width, along) * Smooth(0.0, 0.9 * range.width, range.at.back() - along);
                const double blocks = 0.62 + 0.62 * Smooth(-0.55, 0.65, Fbm(km, 120.0 + 0.8 * range.width, 3, 0.55, s + 16));
                const double lift = range.value * part * (0.15 + 0.85 * ends) * blocks;
                mountains = std::max(mountains, lift) + 0.25 * std::min(mountains, lift);
                g.erodible = Mix(g.erodible, g.erodible * range.hardness, std::min(part * 1.4, 1.0));
            }
        }
        for (const Line& range : layout_.hills) {
            // Long folds side by side (old worn mountains).
            double along = 0.0;
            const double away = range.Distance(q, along);
            if (away < 2.5 * range.width) {
                const double part = std::exp(-std::pow(away / range.width, 2.0) * 1.5);
                const double folds = 0.5 + 0.5 * std::cos(away / 9.0 * 2.0 * kPi + 2.5 * Fbm(km, 110.0, 3, 0.5, s + 17));
                mountains = std::max(mountains, range.value * part * (0.3 + 0.9 * folds));
                g.erodible *= Mix(1.0, range.hardness * (1.5 - folds), part);
            }
        }
        g.uplift += mountains;
        for (const Blob& plateau : layout_.plateaus) {
            // A table of hard flat-lying rock, standing already and no longer rising. Rivers cut its
            // soft flanks into an escarpment and canyons; in the time there is they hardly get into
            // the cap rock, so the top stays a high plain (its hollows fill up flat).
            const double edge = 0.08 * plateau.radius;
            const double inside = plateau.Inside(q) + 0.18 * plateau.radius * Fbm(km, 0.7 * plateau.radius, 5, 0.5, s + 18);
            const double part = Smooth(-edge, edge, inside);
            if (part > 0.0) {
                const double top = plateau.value * (1.0 + 0.08 * Fbm(km, 90.0, 4, 0.5, s + 19) + 0.03 * Fbm(km, 20.0, 3, 0.5, s + 20));
                g.start = Mix(g.start, top, part);
                g.erodible *= Mix(1.0, 0.02, Smooth(0.0, 2.0 * edge, inside));
                g.uplift = Mix(g.uplift, 0.0, part);
            }
        }
        for (const Blob& shield : layout_.shields) {
            const double part = Smooth(0.0, 0.35 * shield.radius, shield.Inside(q));
            g.uplift *= Mix(1.0, shield.value, part);
            g.erodible *= Mix(1.0, 0.7, part);
        }
        for (const Blob& lake : layout_.lakes) {
            // A basin that stays behind while the country round it rises.
            g.uplift *= Mix(1.0, 0.04, Smooth(-0.45, 0.05, lake.Inside(d) / lake.radius));
        }
        for (const Line& rift : layout_.rifts) {
            double along = 0.0;
            const double away = rift.Distance(q, along);
            if (away < 4.0 * rift.width) {
                const double ends = Smooth(0.0, 60.0, along) * Smooth(0.0, 60.0, rift.at.back() - along);
                const double axis = ends * Smooth(1.15, 0.75, away / rift.width);
                g.uplift += rift.value * ends * std::exp(-std::pow((away - 1.7 * rift.width) / (0.8 * rift.width), 2.0));
                g.uplift *= 1.0 - 0.95 * axis;
                // The floor between the faults sank and broke up: rivers follow it and cut it easily,
                // a plateau's cap rock too.
                g.start *= 1.0 - 0.6 * axis;
                g.erodible = std::max(g.erodible, axis);
            }
        }
        for (const Cone& cone : cones_) {
            const double away = KmBetween(d, cone.at);
            if (away < 1.5 * cone.radius) {
                g.start = std::max(g.start, cone.height * std::pow(std::max(0.0, 1.0 - away / cone.radius), 1.3));
                g.uplift += 0.10 * cone.height * Smooth(1.0, 0.3, away / cone.radius);
            }
        }
        for (const Blob& volcano : layout_.volcanoes) {
            const double inside = volcano.Inside(d) / volcano.radius;
            if (inside > 0.0) {
                g.start = std::max(g.start, g.start * 0.5 + volcano.value * std::pow(inside, 1.5));
                g.erodible *= Mix(1.0, 0.25, std::min(inside * 3.0, 1.0));
                // Still building: its eruptions keep up with the rain, as the island cones' do.
                g.uplift += 0.06 * volcano.value * Smooth(0.0, 0.7, inside);
            }
        }
        // Coastal plains, wide in some places and missing in others.
        double plain = Mix(2.0, 45.0, Smooth(-0.25, 0.45, Fbm(km, 330.0, 3, 0.5, s + 20)));
        if (layout_.hasSite) {
            // Behind the launch site a narrow coastal plain, so that hills show from the pad.
            plain = Mix(Option("siteplain", 10.0), plain, Smooth(40.0, 90.0, KmBetween(d, layout_.site)));
        }
        g.uplift *= Mix(0.12, 1.0, Smooth(0.0, plain, shore));
        if (layout_.hasSite) {
            // Flat where the space center stands (the game flattens its footprints exactly), hills soon after.
            const double flat = 1.0 - Smooth(Option("siteflat", 6.0), Option("siteopen", 16.0), KmBetween(d, layout_.site));
            g.uplift *= 1.0 - 0.97 * flat;
            g.start = Mix(g.start, std::min(g.start, 3.0 + 0.5 * shore), flat);
        }
        return g;
    }

    // m, negative.
    double SeaFloor(const Vec3d& d, double shore) const {
        const Vec3d km = d * gRadiusKm;
        const uint32_t s = layout_.seed;
        const double out = std::max(-shore, 0.0);
        const double shelf = Mix(8.0, 85.0, Smooth(-0.5, 0.6, Fbm(km, 380.0, 3, 0.5, s + 31)));
        double depth = out < shelf ? 4.0 + 135.0 * std::pow(out / shelf, 1.4) : 139.0 + 3500.0 * Smooth(shelf, shelf + 75.0, out);
        depth += Smooth(shelf + 40.0, shelf + 160.0, out) * (420.0 * Fbm(km, 260.0, 7, 0.55, s + 32) + 350.0);
        const Vec3d q = layout_.ridges.empty() ? d : (km + Vec3d(Fbm(km, 300.0, 4, 0.5, s + 33), Fbm(km, 300.0, 4, 0.5, s + 34), Fbm(km, 300.0, 4, 0.5, s + 35)) * 55.0).Normalized();
        for (const Line& ridge : layout_.ridges) {
            double along = 0.0;
            const double away = ridge.Distance(q, along);
            if (away < 3.0 * ridge.width) {
                const double rise = ridge.value * std::exp(-away / (0.6 * ridge.width)) * (0.75 + 0.5 * Ridged(km, 60.0, 5, 0.55, s + 36));
                const double valley = 500.0 * std::exp(-std::pow(away / 9.0, 2.0));
                depth -= Smooth(shelf + 20.0, shelf + 90.0, out) * (rise - valley);
            }
        }
        for (const Line& trench : layout_.trenches) {
            double along = 0.0;
            const double away = trench.Distance(d, along);
            const double ends = Smooth(0.0, 140.0, along) * Smooth(0.0, 140.0, trench.at.back() - along);
            depth += Smooth(shelf, shelf + 30.0, out) * ends * trench.value * std::exp(-std::pow(away / trench.width, 2.0));
        }
        for (const Cone& cone : cones_) {
            // The noise is within about +-1, so beyond 30 radii the foot can't reach (4 radii at the most).
            const double straight = KmBetween(d, cone.at);
            if (straight > 30.0 * cone.radius) {
                continue;
            }
            const double away = straight * (1.0 + 0.8 * Fbm(km, 2.5 * cone.radius, 6, 0.6, s + 37)) + 0.5 * cone.radius * Fbm(km, 150.0, 2, 0.5, s + 38);
            if (away < 4.0 * cone.radius) {
                // The volcano's foot: steep at the top, flat far out.
                depth = std::min(depth, 4.0 + 3900.0 * std::pow(std::max(away / cone.radius - 0.45, 0.0) / 3.55, 0.45));
            }
        }
        return -std::max(depth, 2.0);
    }

private:
    struct Cone {
        Vec3d at;
        double radius = 10.0, height = 1000.0;
    };
    static double SmoothMax(double a, double b, double k) {
        const double h = std::clamp(0.5 + 0.5 * (a - b) / k, 0.0, 1.0);
        return Mix(b, a, h) + k * h * (1.0 - h);
    }
    const Layout& layout_;
    std::vector<Cone> cones_;
};
