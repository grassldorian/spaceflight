#include "Rocket/EngineMesh.h"

#include "Astro/Vec3d.h"

#include <algorithm>
#include <cmath>

namespace rocket {
namespace {

using astro::Vec3d;

constexpr double kTau = 6.28318530717958647692;
constexpr double kSmooth = 0.85;  // faces that meet at less than about 32 degrees share their normals

struct RZ {
    double r = 0.0, z = 0.0;
};

Vec3d Polar(double radius, double angle, double z) {
    return {radius * std::cos(angle), radius * std::sin(angle), z};
}

Vec3d AnyAcross(const Vec3d& axis) {
    const Vec3d other = std::fabs(axis.z) < 0.9 ? Vec3d(0.0, 0.0, 1.0) : Vec3d(1.0, 0.0, 0.0);
    return Cross(other, axis).Normalized();
}

// A profile with its corners cut.
std::vector<RZ> Chamfered(const std::vector<RZ>& points, double size) {
    std::vector<RZ> out;
    for (size_t i = 0; i < points.size(); ++i) {
        if (i == 0 || i + 1 == points.size()) {
            out.push_back(points[i]);
            continue;
        }
        const RZ &a = points[i - 1], &b = points[i], &c = points[i + 1];
        const double la = std::hypot(a.r - b.r, a.z - b.z), lc = std::hypot(c.r - b.r, c.z - b.z);
        const double da = std::min(size, 0.4 * la), dc = std::min(size, 0.4 * lc);
        if (la < 1e-9 || lc < 1e-9) {
            out.push_back(b);
            continue;
        }
        out.push_back({b.r + (a.r - b.r) * da / la, b.z + (a.z - b.z) * da / la});
        out.push_back({b.r + (c.r - b.r) * dc / lc, b.z + (c.z - b.z) * dc / lc});
    }
    return out;
}

// A path with its corners rounded.
std::vector<Vec3d> Fillet(const std::vector<Vec3d>& points, double bend, int steps) {
    std::vector<Vec3d> out;
    for (size_t i = 0; i < points.size(); ++i) {
        if (i == 0 || i + 1 == points.size()) {
            out.push_back(points[i]);
            continue;
        }
        const Vec3d a = points[i - 1] - points[i], c = points[i + 1] - points[i];
        const double la = a.Length(), lc = c.Length();
        const Vec3d da = a / std::max(la, 1e-9), dc = c / std::max(lc, 1e-9);
        const double turn = 0.5 * (3.14159265358979 - std::acos(std::clamp(Dot(da, dc), -1.0, 1.0)));
        if (turn < 0.05) {
            out.push_back(points[i]);
            continue;
        }
        const double cut = std::min(bend * std::tan(std::min(turn, 1.5)), 0.48 * std::min(la, lc));
        const Vec3d start = points[i] + da * cut, end = points[i] + dc * cut;
        for (int s = 0; s <= steps; ++s) {
            const double t = double(s) / steps;
            out.push_back(start * ((1.0 - t) * (1.0 - t)) + points[i] * (2.0 * t * (1.0 - t)) + end * (t * t));
        }
    }
    return out;
}

class Kit {
public:
    Kit(EngineMesh& mesh, double detail) : mesh_(mesh), detail_(detail) {}

    bool moving = true;
    double lowHeat = 0.0, highHeat = 0.0, lowZ = 0.0, highZ = 1.0;  // heat by height
    std::uint8_t leastOpen = 0;  // for hollows the light still reaches

    int Count(double full, int least) const { return std::max(least, int(std::lround(full * detail_))); }
    bool Fine(double size) const { return size > 0.012 / detail_ * 0.5; }  // worth modelling at this detail

    MeshSection& Section(Finish finish) {
        for (MeshSection& section : mesh_.sections) {
            if (section.finish == finish && section.moving == moving) {
                return section;
            }
        }
        MeshSection section;
        section.finish = finish;
        section.moving = moving;
        mesh_.sections.push_back(section);
        return mesh_.sections.back();
    }

    std::uint8_t Heat(double z) const {
        const double t = std::clamp((z - lowZ) / (highZ - lowZ), 0.0, 1.0);
        return static_cast<std::uint8_t>(255.0 * (lowHeat + (highHeat - lowHeat) * t));
    }

    std::uint32_t Add(MeshSection& section, const Vec3d& p, const Vec3d& n, const Vec3d& t, double u, double v, int heat = -1) {
        MeshVertex vertex;
        const double values[3][3] = {{p.x, p.y, p.z}, {n.x, n.y, n.z}, {t.x, t.y, t.z}};
        for (int i = 0; i < 3; ++i) {
            vertex.position[i] = float(values[0][i]);
            vertex.normal[i] = float(values[1][i]);
            vertex.tangent[i] = float(values[2][i]);
        }
        vertex.uv[0] = float(u);
        vertex.uv[1] = float(v);
        vertex.open = leastOpen;
        vertex.heat = heat >= 0 ? static_cast<std::uint8_t>(std::min(heat, 255)) : Heat(p.z);
        section.vertices.push_back(vertex);
        return std::uint32_t(section.vertices.size() - 1);
    }

    static void Quad(MeshSection& s, std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
        const std::uint32_t all[6] = {a, b, c, a, c, d};
        s.triangles.insert(s.triangles.end(), all, all + 6);
    }

    // A surface of revolution. The profile goes round the solid counter-clockwise (up its outside), or the
    // other way for a hollow's inside. Its axis starts at origin and points along axis.
    void Lathe(const std::vector<RZ>& profile, Finish finish, int segments, const Vec3d& origin = {}, const Vec3d& axis = {0.0, 0.0, 1.0}, int heat = -1, bool hard = false) {
        MeshSection& s = Section(finish);
        const Vec3d w = axis.Normalized(), e1 = std::fabs(w.z) > 0.9999 ? Vec3d(1.0, 0.0, 0.0) : AnyAcross(w), e2 = Cross(w, e1);
        double widest = 0.0;
        for (const RZ& p : profile) {
            widest = std::max(widest, p.r);
        }
        const double wrap = widest > 0.3 ? std::max(1.0, 2.0 * std::round(widest * kTau / 2.0)) : std::max(0.5, std::round(widest * kTau * 2.0) / 2.0);
        const int bands = int(profile.size()) - 1;
        std::vector<RZ> normals(size_t(std::max(bands, 0)));
        for (int i = 0; i < bands; ++i) {
            const double dr = profile[i + 1].r - profile[i].r, dz = profile[i + 1].z - profile[i].z, length = std::hypot(dr, dz);
            normals[i] = length > 1e-12 ? RZ{dz / length, -dr / length} : RZ{};
        }
        auto joined = [&](int a, int b) { return a >= 0 && b < bands && !hard && normals[a].r * normals[b].r + normals[a].z * normals[b].z > kSmooth; };
        auto row = [&](int point, int a, int b, double v) {  // of vertices, with the mean normal of bands a and b
            RZ n{normals[a].r + normals[b].r, normals[a].z + normals[b].z};
            const double size = std::max(std::hypot(n.r, n.z), 1e-12);
            const std::uint32_t first = std::uint32_t(s.vertices.size());
            for (int i = 0; i <= segments; ++i) {
                const double angle = kTau * i / segments;
                const Vec3d out = e1 * std::cos(angle) + e2 * std::sin(angle), along = e2 * std::cos(angle) - e1 * std::sin(angle);
                Add(s, origin + out * profile[point].r + w * profile[point].z, (out * n.r + w * n.z) / size, along, wrap * i / segments, v, heat);
            }
            return first;
        };
        double v = 0.0;
        std::uint32_t low = 0;
        for (int i = 0; i < bands; ++i) {
            const double length = std::hypot(profile[i + 1].r - profile[i].r, profile[i + 1].z - profile[i].z);
            if (length < 1e-12) {
                continue;
            }
            if (i == 0 || !joined(i - 1, i)) {
                low = row(i, i, i, v);
            }
            v += length;
            const std::uint32_t high = row(i + 1, i, joined(i, i + 1) ? i + 1 : i, v);
            for (int k = 0; k < segments; ++k) {
                const std::uint32_t a = low + k, b = low + k + 1, c = high + k + 1, d = high + k;
                if (profile[i].r < 1e-9) {
                    s.triangles.insert(s.triangles.end(), {a, c, d});
                } else if (profile[i + 1].r < 1e-9) {
                    s.triangles.insert(s.triangles.end(), {a, b, d});
                } else {
                    Quad(s, a, b, c, d);
                }
            }
            low = high;
        }
    }

    // A tube along a path; radii per point, or one for all.
    void Sweep(const std::vector<Vec3d>& path, const std::vector<double>& radii, Finish finish, int sides, bool caps = true, int heat = -1) {
        if (path.size() < 2) {
            return;
        }
        MeshSection& s = Section(finish);
        auto radius = [&](size_t i) { return radii.size() == 1 ? radii[0] : radii[i]; };
        auto direction = [&](size_t i) { return ((i + 1 < path.size() ? path[i + 1] : path[i]) - (i > 0 ? path[i - 1] : path[i])).Normalized(); };
        double widest = 0.0;
        for (const double r : radii) {
            widest = std::max(widest, r);
        }
        const double wrap = std::max(0.25, std::round(widest * kTau * 4.0) / 4.0);
        Vec3d across = AnyAcross(direction(0));
        double v = 0.0;
        std::uint32_t low = 0;
        std::vector<Vec3d> ring(size_t(sides) + 1);
        for (size_t i = 0; i < path.size(); ++i) {
            const Vec3d w = direction(i);
            across = (across - w * Dot(across, w)).Normalized();
            const Vec3d up = Cross(w, across);
            v += i > 0 ? (path[i] - path[i - 1]).Length() : 0.0;
            const std::uint32_t first = std::uint32_t(s.vertices.size());
            for (int k = 0; k <= sides; ++k) {
                const double angle = kTau * k / sides;
                const Vec3d out = across * std::cos(angle) + up * std::sin(angle);
                Vec3d p = path[i] + out * radius(i);
                if (i > 0 && Dot(p - ring[size_t(k)], path[i] - path[i - 1]) < 0.0) {
                    p = ring[size_t(k)];  // the inside of a tight bend stands still rather than folding back
                }
                ring[size_t(k)] = p;
                Add(s, p, out, up * std::cos(angle) - across * std::sin(angle), wrap * k / sides, v, heat);
            }
            if (i > 0) {
                for (int k = 0; k < sides; ++k) {
                    Quad(s, low + k, low + k + 1, first + k + 1, first + k);
                }
            }
            low = first;
            if (caps && (i == 0 || i + 1 == path.size())) {
                const Vec3d facing = i == 0 ? -w : w;
                const std::uint32_t middle = Add(s, path[i], facing, across, 0.0, 0.0, heat);
                const std::uint32_t rim = std::uint32_t(s.vertices.size());
                for (int k = 0; k <= sides; ++k) {
                    const double angle = kTau * k / sides;
                    Add(s, path[i] + (across * std::cos(angle) + up * std::sin(angle)) * radius(i), facing, across, radius(i) * std::cos(angle), radius(i) * std::sin(angle), heat);
                }
                for (int k = 0; k < sides; ++k) {
                    if (i == 0) {
                        s.triangles.insert(s.triangles.end(), {middle, rim + k + 1, rim + k});
                    } else {
                        s.triangles.insert(s.triangles.end(), {middle, rim + k, rim + k + 1});
                    }
                }
            }
        }
    }

    void Pipe(const std::vector<Vec3d>& points, double radius, Finish finish, double bend = 0.0, int heat = -1) {
        const int sides = Count(radius > 0.03 ? 20 : radius > 0.012 ? 12 : 8, radius > 0.02 ? 6 : 4);
        Sweep(Fillet(points, bend > 0.0 ? bend : 2.2 * radius, Count(7, 2)), {radius}, finish, sides, true, heat);
    }

    void Torus(double ring, double tubeR, double tubeZ, double z, Finish finish, const Vec3d& origin = {}, const Vec3d& axis = {0.0, 0.0, 1.0}, int heat = -1) {
        std::vector<RZ> profile;
        const int sides = Count(14, 6);
        for (int i = 0; i <= sides; ++i) {
            const double a = kTau * i / sides;
            profile.push_back({ring + tubeR * std::cos(a), z + tubeZ * std::sin(a)});
        }
        Lathe(profile, finish, Count(ring > 0.25 ? 88 : 40, 12), origin, axis, heat);
    }

    // A hexagon's head, or any prism.
    void Bolt(const Vec3d& at, const Vec3d& direction, double radius, double height, Finish finish = Finish::Metal) {
        Lathe({{radius, 0.0}, {radius, height}, {0.0, height}}, finish, 6, at, direction, -1, true);
    }

    void BoltRing(const Vec3d& centre, const Vec3d& direction, double ring, int count, double size, Finish finish = Finish::Metal) {
        if (detail_ < 0.45 || (detail_ < 0.9 && size < 0.012)) {
            return;
        }
        const Vec3d w = direction.Normalized(), e1 = AnyAcross(w), e2 = Cross(w, e1);
        for (int i = 0; i < count; ++i) {
            const double a = kTau * i / count;
            Bolt(centre + (e1 * std::cos(a) + e2 * std::sin(a)) * ring, w, size, 0.8 * size, finish);
        }
    }

    // Two discs bolted together, centred at centre.
    void Flange(const Vec3d& centre, const Vec3d& direction, double radius, double thickness, int bolts = 10, Finish finish = Finish::Metal) {
        const Vec3d w = direction.Normalized();
        const double t = 0.5 * thickness, gap = 0.06 * thickness;
        Lathe(Chamfered({{0.0, -t}, {radius, -t}, {radius, -gap}, {0.97 * radius, -gap}, {0.97 * radius, gap}, {radius, gap}, {radius, t}, {0.0, t}}, 0.12 * thickness), finish,
              Count(radius > 0.1 ? 40 : 24, 8), centre, w);
        const double size = 0.085 * radius + 0.0015;
        BoltRing(centre + w * t, w, 0.86 * radius, bolts, size, finish);
        BoltRing(centre - w * t, -w, 0.86 * radius, bolts, size, finish);
    }

    // A box with cut edges: its middle, its axes (unit), its full size.
    void Box(const Vec3d& centre, const Vec3d& x, const Vec3d& y, const Vec3d& z, const Vec3d& size, double cut, Finish finish) {
        MeshSection& s = Section(finish);
        const Vec3d axes[3] = {x, y, z};
        const double half[3] = {0.5 * size.x, 0.5 * size.y, 0.5 * size.z};
        cut = std::min({cut, 0.45 * half[0], 0.45 * half[1], 0.45 * half[2]});
        auto corner = [&](int face, int sx, int sy, int sz) {  // of the face along that axis
            const int signs[3] = {sx, sy, sz};
            Vec3d p = centre;
            for (int k = 0; k < 3; ++k) {
                p += axes[k] * (signs[k] * (half[k] - (k == face ? 0.0 : cut)));
            }
            return p;
        };
        auto flat = [&](const std::vector<Vec3d>& corners, const Vec3d& normal) {
            Vec3d u = (corners[1] - corners[0]).Normalized();
            const Vec3d v = Cross(normal, u);
            const std::uint32_t first = std::uint32_t(s.vertices.size());
            for (const Vec3d& p : corners) {
                Add(s, p, normal, u, Dot(p - corners[0], u), Dot(p - corners[0], v));
            }
            const bool flip = Dot(Cross(corners[1] - corners[0], corners[2] - corners[0]), normal) < 0.0;
            for (std::uint32_t k = 1; k + 1 < corners.size(); ++k) {
                if (flip) {
                    s.triangles.insert(s.triangles.end(), {first, first + k + 1, first + k});
                } else {
                    s.triangles.insert(s.triangles.end(), {first, first + k, first + k + 1});
                }
            }
        };
        for (int face = 0; face < 3; ++face) {
            const int a = (face + 1) % 3, b = (face + 2) % 3;
            for (const int side : {-1, 1}) {
                std::vector<Vec3d> corners;
                for (const auto& turn : {std::pair<int, int>{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}) {
                    int signs[3];
                    signs[face] = side;
                    signs[a] = turn.first;
                    signs[b] = turn.second;
                    corners.push_back(corner(face, signs[0], signs[1], signs[2]));
                }
                flat(corners, axes[face] * double(side));
                // The cut edge this face shares with the next axis' faces.
                for (const int other : {-1, 1}) {
                    int low[3], high[3];
                    low[face] = high[face] = side;
                    low[a] = high[a] = other;
                    low[b] = -1;
                    high[b] = 1;
                    flat({corner(face, low[0], low[1], low[2]), corner(face, high[0], high[1], high[2]), corner(a, high[0], high[1], high[2]), corner(a, low[0], low[1], low[2])},
                         (axes[face] * double(side) + axes[a] * double(other)).Normalized());
                }
            }
        }
        for (const int sx : {-1, 1}) {
            for (const int sy : {-1, 1}) {
                for (const int sz : {-1, 1}) {
                    flat({corner(0, sx, sy, sz), corner(1, sx, sy, sz), corner(2, sx, sy, sz)}, (x * double(sx) + y * double(sy) + z * double(sz)).Normalized());
                }
            }
        }
    }

    // Standing at an angle round the axis: its size is radial, across and up.
    void BoxAt(double radius, double angle, double z, const Vec3d& size, double cut, Finish finish) {
        Box(Polar(radius, angle, z), Polar(1.0, angle, 0.0), {-std::sin(angle), std::cos(angle), 0.0}, {0.0, 0.0, 1.0}, size, cut, finish);
    }

    void Sphere(const Vec3d& centre, double radius, Finish finish) {
        std::vector<RZ> profile;
        const int rings = Count(16, 6);
        for (int i = 0; i <= rings; ++i) {
            const double a = 0.5 * kTau * i / rings;
            profile.push_back({i == 0 || i == rings ? 0.0 : radius * std::sin(a), -radius * std::cos(a)});
        }
        Lathe(profile, finish, Count(28, 8), centre);
    }

    void Rod(const Vec3d& a, const Vec3d& b, double radius, Finish finish, double flat = 0.12) {
        const double length = (b - a).Length();
        Lathe(Chamfered({{0.0, 0.0}, {radius, 0.0}, {radius, length}, {0.0, length}}, flat * radius), finish, Count(radius > 0.02 ? 20 : 12, 6), a, b - a);
    }

    // A pipe's accordion.
    void Bellows(const Vec3d& a, const Vec3d& b, double radius) {
        const Vec3d w = (b - a).Normalized();
        const double length = (b - a).Length();
        const int folds = std::clamp(int(length / (0.28 * radius + 0.004)), 3, 9);
        if (detail_ < 0.45) {
            Rod(a, b, 1.08 * radius, Finish::Metal);
            return;
        }
        for (int i = 0; i < folds; ++i) {
            const double t = length * (i + 0.5) / folds;
            Torus(1.02 * radius, 0.13 * radius + 0.002, 0.36 * length / folds, 0.0, Finish::Metal, a + w * t, w);
        }
        Rod(a, b, radius, Finish::Metal);
    }

    // A ball valve with its motor.
    void Valve(const Vec3d& centre, const Vec3d& along, const Vec3d& motor, double radius) {
        const Vec3d w = along.Normalized();
        const Vec3d m = (motor - w * Dot(motor, w)).Normalized();
        const double r = radius;
        Lathe(Chamfered({{0.0, -1.5 * r}, {1.15 * r, -1.5 * r}, {1.35 * r, -0.7 * r}, {1.35 * r, 0.7 * r}, {1.15 * r, 1.5 * r}, {0.0, 1.5 * r}}, 0.12 * r), Finish::Metal, Count(24, 8), centre, w);
        Flange(centre - w * (1.5 * r), w, 1.55 * r, 0.35 * r, 10);
        Flange(centre + w * (1.5 * r), w, 1.55 * r, 0.35 * r, 10);
        Rod(centre, centre + m * (2.0 * r), 0.55 * r, Finish::Metal);
        Lathe(Chamfered({{0.0, 2.0 * r}, {0.85 * r, 2.0 * r}, {0.85 * r, 3.1 * r}, {0.6 * r, 3.2 * r}, {0.6 * r, 3.9 * r}, {0.0, 3.9 * r}}, 0.08 * r), Finish::Dark, Count(24, 8), centre, m);
        Bolt(centre + m * (3.9 * r), m, 0.25 * r, 0.2 * r);
    }

    void Harness(const std::vector<Vec3d>& points, double radius) {
        if (detail_ < 0.45) {
            return;
        }
        const std::vector<Vec3d> path = Fillet(points, 6.0 * radius, Count(6, 2));
        Sweep(path, {radius}, Finish::Rubber, Count(8, 4));
        double since = 0.0;
        for (size_t i = 1; i < path.size() && detail_ > 0.9; ++i) {
            const Vec3d step = path[i] - path[i - 1];
            const double length = step.Length();
            for (double at = 0.12 - since; at < length; at += 0.12) {
                const Vec3d p = path[i - 1] + step * (at / length);
                Rod(p - step * (0.003 / length), p + step * (0.003 / length), 1.25 * radius, Finish::White);
            }
            since = std::fmod(since + length, 0.12);
        }
    }

    // A pump's spiral: it grows round its axis and leaves along the tangent. Returns where it ends and points out the way.
    Vec3d Volute(const Vec3d& centre, const Vec3d& axis, double radius, double tube, double startAngle, bool clockwise, Finish finish, Vec3d& direction) {
        const Vec3d w = axis.Normalized(), e1 = std::fabs(w.z) > 0.9999 ? Vec3d(1.0, 0.0, 0.0) : AnyAcross(w), e2 = Cross(w, e1);
        std::vector<Vec3d> path;
        std::vector<double> radii;
        const int steps = Count(30, 10);
        const double sign = clockwise ? -1.0 : 1.0;
        for (int i = 0; i <= steps; ++i) {
            const double t = double(i) / steps, a = startAngle + sign * (t - 1.0) * 0.92 * kTau;
            const double r = tube * (0.35 + 0.65 * t);
            path.push_back(centre + (e1 * std::cos(a) + e2 * std::sin(a)) * (radius + 0.6 * r));
            radii.push_back(r);
        }
        direction = (e2 * std::cos(startAngle) - e1 * std::sin(startAngle)) * sign;
        for (int i = 1; i <= 3; ++i) {
            path.push_back(path[size_t(steps)] + direction * (radius * 0.3 * i));
            radii.push_back(tube);
        }
        Sweep(path, radii, finish, Count(16, 6));
        const Vec3d end = path.back();
        Flange(end, direction, 1.5 * tube, 0.4 * tube, 10);
        return end;
    }

private:
    EngineMesh& mesh_;
    double detail_;
};

// --- Ambient occlusion -------------------------------------------------------------------------

// Coarse but quick: the surface marks cells of a grid, and every vertex looks round in it.
void ShadeVertices(EngineMesh& mesh) {
    Vec3d low(1e9, 1e9, 1e9), high(-1e9, -1e9, -1e9);
    for (const MeshSection& section : mesh.sections) {
        for (const MeshVertex& v : section.vertices) {
            low = {std::min(low.x, double(v.position[0])), std::min(low.y, double(v.position[1])), std::min(low.z, double(v.position[2]))};
            high = {std::max(high.x, double(v.position[0])), std::max(high.y, double(v.position[1])), std::max(high.z, double(v.position[2]))};
        }
    }
    const Vec3d size = high - low;
    const double cell = std::max({size.x, size.y, size.z, 0.05}) / 120.0;
    const int nx = int(size.x / cell) + 1, ny = int(size.y / cell) + 1, nz = int(size.z / cell) + 1;
    std::vector<std::uint8_t> grid(size_t(nx) * ny * nz, 0);
    auto at = [&](double x, double y, double z) -> std::uint8_t* {
        const int i = int(std::floor((x - low.x) / cell)), j = int(std::floor((y - low.y) / cell)), k = int(std::floor((z - low.z) / cell));
        return i >= 0 && j >= 0 && k >= 0 && i < nx && j < ny && k < nz ? &grid[(size_t(k) * ny + j) * nx + i] : nullptr;
    };
    for (const MeshSection& section : mesh.sections) {
        for (size_t t = 0; t + 2 < section.triangles.size(); t += 3) {
            const float* p[3];
            for (int i = 0; i < 3; ++i) {
                p[i] = section.vertices[section.triangles[t + i]].position;
            }
            const Vec3d a(p[0][0], p[0][1], p[0][2]), ab = Vec3d(p[1][0], p[1][1], p[1][2]) - a, ac = Vec3d(p[2][0], p[2][1], p[2][2]) - a;
            const int steps = std::min(64, int(std::max({ab.Length(), ac.Length(), (ab - ac).Length()}) / (0.7 * cell)) + 1);
            for (int i = 0; i <= steps; ++i) {
                for (int j = 0; i + j <= steps; ++j) {
                    const Vec3d q = a + ab * (double(i) / steps) + ac * (double(j) / steps);
                    if (std::uint8_t* c = at(q.x, q.y, q.z)) {
                        *c = 1;
                    }
                }
            }
        }
    }
    static const std::vector<Vec3d> directions = [] {
        std::vector<Vec3d> out;
        for (int i = 0; i < 32; ++i) {
            const double z = 1.0 - (2.0 * i + 1.0) / 32.0, a = 2.39996323 * i, r = std::sqrt(1.0 - z * z);
            out.push_back({r * std::cos(a), r * std::sin(a), z});
        }
        return out;
    }();
    static const double reach[5] = {2.0, 3.2, 5.0, 8.0, 13.0};
    static const double dark[5] = {1.0, 0.9, 0.75, 0.5, 0.28};
    for (MeshSection& section : mesh.sections) {
        for (MeshVertex& v : section.vertices) {
            const Vec3d n(v.normal[0], v.normal[1], v.normal[2]), p(v.position[0], v.position[1], v.position[2]);
            const Vec3d from = p + n * (0.9 * cell);
            double all = 0.0, hidden = 0.0;
            for (const Vec3d& d : directions) {
                const double weight = Dot(d, n);
                if (weight < 0.2) {
                    continue;
                }
                all += weight;
                for (int i = 0; i < 5; ++i) {
                    const Vec3d q = from + d * (reach[i] * cell);
                    const std::uint8_t* c = at(q.x, q.y, q.z);
                    if (!c) {
                        break;
                    }
                    if (*c) {
                        hidden += weight * dark[i];
                        break;
                    }
                }
            }
            const double open = all > 0.0 ? 1.0 - hidden / all : 1.0;
            v.open = std::max(v.open, static_cast<std::uint8_t>(255.0 * (0.18 + 0.82 * std::pow(std::clamp(open, 0.0, 1.0), 0.9))));
        }
    }
}

// --- The engine --------------------------------------------------------------------------------

class EngineBuilder {
public:
    EngineBuilder(const EngineDesign& design, const EnginePerformance& performance, double detail, EngineMesh& mesh)
        : d(design), p(performance), k(mesh, detail), mesh_(mesh), detail_(detail) {}

    void Build() {
        half = 0.5 * p.Length();
        for (ContourPoint& point : contour = MakeContour(p, k.Count(30, 10))) {
            point.z -= half;
        }
        throatZ = p.bellLength - half;
        faceZ = throatZ + p.chamberLength;
        topZ = half;
        rt = p.throatRadius;
        rc = p.chamberRadius;
        re = p.exitRadius;
        regenerative = p.cooling == Cooling::Regenerative;
        tubes = regenerative && (d.propellants == Propellants::Hydrolox || d.chamberPressure < 8.0e6);
        wallThroat = 0.012 + 0.055 * rt;
        wallExit = 0.006 + 0.011 * re;
        glows = p.nozzleTemperature > 0.0;
        // The uncooled end of a bell is what glows and gets sooty; cooled walls only take a little.
        k.lowZ = -half;
        k.highZ = throatZ;
        k.lowHeat = d.propellants == Propellants::Hydrolox ? 0.2 : 0.55;
        k.highHeat = 0.12;
        chamberWall = 0.014 + 0.12 * rc * std::min(1.0, std::sqrt(d.chamberPressure / 1.2e7));
        flangeRadius = rc + chamberWall + 0.018 + 0.1 * rc;

        Bell();
        Chamber();
        Head();
        if (d.cycle == Cycle::PressureFed) {
            PressureFeed();
        } else {
            Pumps();
        }
        Actuators();
        Boxes();
        ShadeVertices(mesh_);
    }

private:
    double InnerRadius(double z) const {
        if (z <= contour.front().z) {
            return contour.front().radius;
        }
        for (size_t i = 1; i < contour.size(); ++i) {
            if (z <= contour[i].z) {
                const double t = (z - contour[i - 1].z) / (contour[i].z - contour[i - 1].z);
                return contour[i - 1].radius + t * (contour[i].radius - contour[i - 1].radius);
            }
        }
        return contour.back().radius;
    }
    double BellWall(double z) const {
        if (z < jointZ - 1e-6) {
            return 0.004 + 0.003 * re;
        }
        const double t = std::clamp((InnerRadius(z) - rt) / std::max(re - rt, 1e-6), 0.0, 1.0);
        return wallThroat + (wallExit - wallThroat) * t;
    }
    double OuterRadius(double z) const { return InnerRadius(z) + (z <= throatZ ? BellWall(z) : chamberWall); }

    void Bell() {
        const int round = k.Count(96, 20);
        // Where the cooled part ends.
        jointZ = -half;
        if (regenerative && p.cooledAreaRatio < p.AreaRatio() * 0.98) {
            const double r = rt * std::sqrt(p.cooledAreaRatio);
            for (double z = throatZ; z > -half; z -= 0.004 * p.bellLength) {
                if (InnerRadius(z) >= r) {
                    jointZ = z;
                    break;
                }
            }
        } else if (!regenerative) {
            jointZ = throatZ - 0.22 * p.bellLength;
        }
        const bool extension = jointZ > -half + 0.02;

        // Inside: copper near the throat, then the tubes' (or the skin's) metal.
        std::vector<RZ> hot, warm;
        const double copperEnd = std::max(throatZ - 0.16 * p.bellLength, jointZ);
        for (size_t i = contour.size(); i-- > 0;) {
            const RZ at{contour[i].radius, contour[i].z};
            if (at.z <= throatZ + 1e-9 && at.z >= copperEnd) {
                hot.push_back(at);
            }
            if (at.z <= copperEnd) {
                if (warm.empty()) {
                    hot.push_back({InnerRadius(copperEnd), copperEnd});
                    warm.push_back({InnerRadius(copperEnd), copperEnd});
                }
                if (at.z < copperEnd - 1e-6) {
                    warm.push_back(at);
                }
            }
        }
        const double soot = d.propellants == Propellants::Hydrolox ? 0.25 : 0.85;
        k.leastOpen = 150;
        k.Lathe(hot, regenerative ? Finish::Copper : Finish::Dark, round, {}, {0.0, 0.0, 1.0}, int(255 * soot * 0.4));
        k.leastOpen = 175;
        k.Lathe(warm, Finish::Nozzle, round, {}, {0.0, 0.0, 1.0}, int(255 * (glows ? 0.95 : soot)));
        k.leastOpen = 0;

        // Outside, the cooled part.
        std::vector<RZ> outer;
        for (const ContourPoint& point : contour) {
            if (point.z > throatZ + 1e-9) {
                break;
            }
            if (point.z >= jointZ) {
                if (outer.empty() && point.z > jointZ + 1e-6) {
                    outer.push_back({InnerRadius(jointZ) + BellWall(jointZ), jointZ});
                }
                outer.push_back({point.radius + BellWall(point.z), point.z});
            }
        }
        if (outer.size() >= 2) {
            if (tubes && detail_ > 0.4) {
                Tubes(outer);
            } else {
                k.Lathe(outer, regenerative ? Finish::Nozzle : Finish::White, round);
            }
        }
        // Outside, the thin end.
        if (extension) {
            std::vector<RZ> skin;
            for (const ContourPoint& point : contour) {
                if (point.z < jointZ) {
                    skin.push_back({point.radius + BellWall(point.z), point.z});
                }
            }
            skin.push_back({InnerRadius(jointZ) + 0.004 + 0.003 * re, jointZ});
            k.Lathe(skin, Finish::Nozzle, round, {}, {0.0, 0.0, 1.0}, 245);
            // The joint: a ring of bolts between two lips.
            const double r = InnerRadius(jointZ);
            const double lip = 0.025 + 0.02 * r;
            k.Lathe(Chamfered({{r + 0.002, jointZ - 0.4 * lip}, {r + lip, jointZ - 0.4 * lip}, {r + lip, jointZ + 0.4 * lip}, {r + 0.002, jointZ + 0.4 * lip}}, 0.08 * lip), Finish::Metal, round);
            k.BoltRing({0.0, 0.0, jointZ + 0.4 * lip}, {0.0, 0.0, 1.0}, r + 0.72 * lip, int(kTau * r / 0.055), 0.008);
            // Stiffeners.
            const int rings = re > 0.9 ? 3 : 2;
            for (int i = 1; i <= rings; ++i) {
                const double z = jointZ + (-half - jointZ) * (i - 0.15) / rings;
                Band(z, 0.008 + 0.006 * re, 235);
            }
        } else if (regenerative) {
            // Hat bands hold a cooled bell in shape, closer together where it is wide.
            const int bands = std::clamp(int(p.bellLength / 0.28), 3, 9);
            for (int i = 1; i <= bands; ++i) {
                const double t = std::pow(double(i) / (bands + 0.6), 0.85);
                Band(throatZ - t * p.bellLength, 0.008 + 0.009 * re, -1);
            }
        }
        // The lip at the exit.
        const double wall = BellWall(-half);
        const double lip = extension || !regenerative ? 0.006 + 0.004 * re : 0.012 + 0.012 * re;
        k.Lathe({{re, -half}, {re + wall + lip, -half}, {re + wall + lip, -half + lip}, {re + wall, -half + 1.4 * lip}}, Finish::Nozzle, round);

        // The fuel's ring line: at the bell's end, or where the cooled part stops.
        if (regenerative) {
            manifoldTube = std::clamp(0.35 * std::sqrt(p.fuelFlow / Density() / 18.0), 0.012, 0.16);
            manifoldZ = extension ? jointZ + 1.6 * manifoldTube + 0.03 : tubes ? -half + 1.3 * manifoldTube + 0.02 : throatZ - 0.45 * p.bellLength;
            manifoldRing = InnerRadius(manifoldZ) + BellWall(manifoldZ) + 0.75 * manifoldTube;
            k.Torus(manifoldRing, manifoldTube, manifoldTube, manifoldZ, Finish::Nozzle);
        }
    }

    double Density() const { return std::max(vessel::GetResource(FuelOf(d.propellants)).density, 50.0); }

    void Band(double z, double size, int heat) {
        const double r0 = OuterRadius(z - size), r1 = OuterRadius(z + size), r = 0.5 * (r0 + r1);
        k.Lathe({{r0, z - size}, {r + 0.9 * size, z - 0.55 * size}, {r + 0.9 * size, z + 0.55 * size}, {r1, z + size}}, Finish::Nozzle, k.Count(96, 20), {}, {0.0, 0.0, 1.0}, heat);
    }

    // The bell's wall as it is made: tubes side by side, narrow at the throat and wide below.
    void Tubes(const std::vector<RZ>& outer) {
        MeshSection& s = k.Section(Finish::Nozzle);
        const int count = std::clamp(int(kTau * rt / 0.011), 60, detail_ > 0.8 ? 190 : 90);
        const int corners = detail_ > 0.8 ? 4 : 3;
        double v = 0.0;
        std::vector<std::uint32_t> last;
        for (size_t i = 0; i < outer.size(); ++i) {
            const RZ a = outer[i > 0 ? i - 1 : 0], b = outer[std::min(i + 1, outer.size() - 1)];
            const double length = std::max(std::hypot(b.r - a.r, b.z - a.z), 1e-9);
            const double nr = (b.z - a.z) / length, nz = -(b.r - a.r) / length;
            v += i > 0 ? std::hypot(outer[i].r - outer[i - 1].r, outer[i].z - outer[i - 1].z) : 0.0;
            const double width = kTau * outer[i].r / count, depth = 0.32 * width;
            std::vector<std::uint32_t> row;
            for (int t = 0; t < count; ++t) {
                for (int c = 0; c < corners; ++c) {
                    const double across = -1.0 + 2.0 * c / (corners - 1);  // -1..1 over the tube
                    const double angle = kTau * (t + 0.5 * across + 0.5) / count;
                    const double lift = depth * (std::cos(1.25 * across) - std::cos(1.25)) / (1.0 - std::cos(1.25)) - depth;
                    const double tilt = std::sin(1.1 * across), flat = std::cos(1.1 * across);
                    const Vec3d out(std::cos(angle), std::sin(angle), 0.0), along(-std::sin(angle), std::cos(angle), 0.0);
                    const Vec3d normal = ((out * nr + Vec3d(0.0, 0.0, nz)) * flat + along * tilt).Normalized();
                    const double r = outer[i].r + lift * nr, z = outer[i].z + lift * nz;
                    row.push_back(k.Add(s, out * r + Vec3d(0.0, 0.0, z), normal, along, 0.02 * (t * 3 + 0.5 * across), v));
                }
            }
            if (i > 0) {
                for (int t = 0; t < count; ++t) {
                    for (int c = 0; c + 1 < corners; ++c) {
                        const size_t q = size_t(t) * corners + c;
                        Kit::Quad(s, last[q], last[q + 1], row[q + 1], row[q]);
                    }
                }
            }
            last = row;
        }
    }

    void Chamber() {
        const int round = k.Count(64, 16);
        // Inside, up to the injector's face.
        std::vector<RZ> inside;
        for (size_t i = contour.size(); i-- > 0;) {
            if (contour[i].z >= throatZ - 1e-9) {
                inside.push_back({contour[i].radius, contour[i].z});
            }
        }
        const Finish liner = regenerative ? Finish::Copper : Finish::Dark;
        k.leastOpen = 110;
        k.Lathe(inside, liner, round, {}, {0.0, 0.0, 1.0}, 90);
        // The injector's face, with its rings of holes.
        std::vector<RZ> face;
        const int rings = k.Count(8, 1);
        for (int i = 0; i < rings; ++i) {
            const double a = rc * i / rings, b = rc * (i + 1) / rings;
            face.push_back({a + 0.15 * (b - a), faceZ});
            face.push_back({a + 0.5 * (b - a), faceZ - 0.006});
            face.push_back({a + 0.85 * (b - a), faceZ});
        }
        face.insert(face.begin(), {0.0, faceZ});
        face.push_back({rc, faceZ});
        k.Lathe(face, liner, round, {}, {0.0, 0.0, 1.0}, 60);
        k.leastOpen = 0;

        // Outside.
        std::vector<RZ> outside;
        const double blend = 0.5 * (faceZ - throatZ);
        for (const ContourPoint& point : contour) {
            if (point.z < throatZ - 1e-9) {
                continue;
            }
            const double t = std::clamp((point.z - throatZ) / std::max(blend, 1e-6), 0.0, 1.0);
            outside.push_back({point.radius + wallThroat + (chamberWall - wallThroat) * t, point.z});
        }
        k.Lathe(outside, regenerative ? Finish::Nozzle : Finish::White, round);
        if (regenerative) {
            const int ribs = std::clamp(int((faceZ - throatZ) / 0.07), 2, 7);
            for (int i = 0; i < ribs; ++i) {
                const double z = throatZ + (faceZ - throatZ) * (0.12 + 0.62 * i / std::max(ribs - 1, 1));
                const double size = 0.006 + 0.03 * rc;
                const double r = OuterAt(outside, z);
                k.Lathe(Chamfered({{r - 0.004, z - 0.5 * size}, {r + 0.8 * size, z - 0.5 * size}, {r + 0.8 * size, z + 0.5 * size}, {r - 0.004, z + 0.5 * size}}, 0.12 * size), Finish::Metal, round);
            }
            // Warm fuel comes out of the walls here.
            const double tube = 0.012 + 0.1 * rc;
            k.Torus(rc + chamberWall + 0.7 * tube, tube, tube, faceZ - 0.035 - 1.4 * tube, Finish::Nozzle);
            outletRing = rc + chamberWall + 0.7 * tube;
            outletZ = faceZ - 0.035 - 1.4 * tube;
            outletTube = tube;
        } else {
            // A wound casing, with straps.
            for (const double t : {0.3, 0.62, 0.9}) {
                const double z = throatZ + (faceZ - throatZ) * t, r = OuterAt(outside, z);
                k.Lathe({{r - 0.002, z - 0.012}, {r + 0.006, z - 0.012}, {r + 0.006, z + 0.012}, {r - 0.002, z + 0.012}}, Finish::Metal, round);
            }
        }
        k.Flange({0.0, 0.0, faceZ + 0.004}, {0.0, 0.0, 1.0}, flangeRadius, 0.03 + 0.12 * rc, std::clamp(int(kTau * flangeRadius / 0.05), 12, 56));
    }

    static double OuterAt(const std::vector<RZ>& profile, double z) {
        for (size_t i = 1; i < profile.size(); ++i) {
            if (z <= profile[i].z) {
                const double t = (z - profile[i - 1].z) / std::max(profile[i].z - profile[i - 1].z, 1e-9);
                return profile[i - 1].r + t * (profile[i].r - profile[i - 1].r);
            }
        }
        return profile.back().r;
    }

    void Head() {
        const double head = topZ - faceZ;
        const double base = faceZ + 0.02 + 0.06 * rc;
        domeZ = faceZ + 0.5 * head;
        const double domeR = rc + 0.6 * chamberWall;
        std::vector<RZ> dome{{domeR, base}};
        const int steps = k.Count(9, 3);
        for (int i = 1; i <= steps; ++i) {
            const double a = 0.25 * kTau * i / steps;
            dome.push_back({i == steps ? 0.0 : domeR * std::cos(a), base + (domeZ - base) * std::sin(a)});
        }
        k.Lathe(dome, Finish::Metal, k.Count(56, 14));
        // The fuel's ring under the dome.
        k.Torus(domeR + 0.01, 0.02 + 0.09 * rc, 0.025 + 0.11 * rc, base + 0.03 + 0.1 * rc, Finish::Metal);
        domeRing = domeR + 0.03 + 0.09 * rc;
        domeRingZ = base + 0.03 + 0.1 * rc;

        // Gimbal: a block on the dome, the cross, and a block under the mount.
        const double g = GimbalSize(p), plate = PivotDepth(d, p) - 0.75 * g;
        const double gimbalTop = topZ - plate;
        pivotZ = topZ - PivotDepth(d, p);
        mesh_.pivotZ = pivotZ;
        k.Lathe(Chamfered({{0.0, domeZ - 0.15 * (domeZ - base)}, {1.15 * g, domeZ - 0.15 * (domeZ - base)}, {0.9 * g, pivotZ - 0.35 * g}, {0.0, pivotZ - 0.35 * g}}, 0.06 * g), Finish::Metal, k.Count(36, 10));
        // Struts from the dome's edge carry the thrust.
        for (int i = 0; i < 6; ++i) {
            const double a = kTau * (i + 0.5) / 6.0;
            k.Rod(Polar(0.82 * domeR, a, base + 0.45 * (domeZ - base)), Polar(0.75 * g, a, pivotZ - 0.5 * g), 0.1 * g + 0.004, Finish::Metal);
        }
        for (const double a : {0.0, 0.25 * kTau}) {
            const Vec3d e = Polar(1.0, a, 0.0);
            k.Rod(Vec3d(0.0, 0.0, pivotZ) - e * (0.95 * g), Vec3d(0.0, 0.0, pivotZ) + e * (0.95 * g), 0.2 * g, Finish::Metal);
            for (const double side : {-1.0, 1.0}) {
                k.Flange(Vec3d(0.0, 0.0, pivotZ) + e * (side * 0.95 * g), e, 0.3 * g, 0.12 * g, 6);
            }
            // The fork's cheeks.
            k.Box(Vec3d(0.0, 0.0, pivotZ - 0.2 * g) + e * (0.72 * g), e, Cross(Vec3d(0.0, 0.0, 1.0), e), {0.0, 0.0, 1.0}, {0.18 * g, 0.5 * g, 0.6 * g}, 0.03 * g, Finish::Metal);
            k.Box(Vec3d(0.0, 0.0, pivotZ - 0.2 * g) - e * (0.72 * g), e, Cross(Vec3d(0.0, 0.0, 1.0), e), {0.0, 0.0, 1.0}, {0.18 * g, 0.5 * g, 0.6 * g}, 0.03 * g, Finish::Metal);
        }
        k.moving = false;
        k.Sphere({0.0, 0.0, pivotZ}, 0.42 * g, Finish::Metal);
        k.Lathe(Chamfered({{0.0, pivotZ + 0.1 * g}, {0.6 * g, pivotZ + 0.1 * g}, {0.95 * g, gimbalTop}, {0.0, gimbalTop}}, 0.06 * g), Finish::Metal, k.Count(36, 10));
        // The mount: a plate with ribs, as wide as the pumps stand.
        mountRadius = std::max(1.6 * rc, 2.6 * g);
        k.Lathe(Chamfered({{0.0, gimbalTop}, {mountRadius, gimbalTop}, {mountRadius, topZ}, {0.0, topZ}}, 0.15 * plate), Finish::Metal, k.Count(64, 16));
        for (int i = 0; i < 8; ++i) {
            const double a = kTau * (i + 0.5) / 8.0;
            k.BoxAt(0.5 * (0.9 * g + 0.94 * mountRadius), a, gimbalTop - 0.3 * g, {0.94 * mountRadius - 0.9 * g, 0.008 + 0.06 * g, 0.6 * g}, 0.004, Finish::Metal);
        }
        k.BoltRing({0.0, 0.0, gimbalTop}, {0.0, 0.0, -1.0}, 0.93 * mountRadius, 24, 0.007 + 0.03 * g);
        k.moving = true;
        gimbalSize = g;
        plateZ = gimbalTop;
    }

    // A line from the tank: a collar on the mount's level, bellows across the gimbal, then down.
    void Feed(const Vec3d& top, const std::vector<Vec3d>& rest, double radius, Finish finish = Finish::Metal) {
        k.moving = false;
        k.Flange(top - Vec3d(0.0, 0.0, 0.25 * radius), {0.0, 0.0, 1.0}, 1.55 * radius, 0.5 * radius, 12);
        // It hangs on the mount by an arm.
        const double reach = std::hypot(top.x, top.y);
        if (reach - 1.4 * radius > mountRadius) {
            const double a = std::atan2(top.y, top.x);
            k.BoxAt(0.5 * (mountRadius + reach - 1.4 * radius), a, plateZ + 0.5 * (topZ - plateZ), {reach - 1.4 * radius - mountRadius + 0.02, 1.4 * radius, topZ - plateZ}, 0.004, Finish::Metal);
        }
        k.moving = true;
        const double start = top.z - 0.5 * radius;
        const double low = std::min(pivotZ - 1.1 * radius, start - 1.2 * radius);
        const Vec3d a(top.x, top.y, start), b(top.x, top.y, std::max(low, rest.front().z + 0.02));
        if (a.z - b.z > 0.02) {
            k.Bellows(a, b, radius);
        }
        std::vector<Vec3d> path{b + Vec3d(0.0, 0.0, 0.01)};
        path.insert(path.end(), rest.begin(), rest.end());
        k.Pipe(path, radius, finish);
    }

    double LineRadius(double flow, double density, double speed) const { return std::max(0.008, std::sqrt(flow / density / (speed * 3.14159265))); }

    void PressureFeed() {
        const double fuelDensity = Density(), oxidiserDensity = std::max(vessel::GetResource(OxidiserOf(d.propellants)).density, 50.0);
        const double f = LineRadius(p.fuelFlow, fuelDensity, 6.0), o = LineRadius(p.oxidiserFlow, oxidiserDensity, 6.0);
        const double out = flangeRadius + 0.05;
        // Fuel to the ring, oxidiser into the dome, a valve in each.
        {
            const double r = std::max(out, domeRing + 4.0 * f);
            const double z = std::max(domeRingZ, pivotZ - 5.0 * f);
            k.Pipe({Polar(r, 0.0, z), Polar(r, 0.0, domeRingZ), Polar(domeRing - 0.01, 0.0, domeRingZ)}, f, Finish::Metal);
            Feed(Polar(r, 0.0, topZ), {Polar(r, 0.0, z)}, f);
            k.Valve(Polar(domeRing + 0.5 * (r - domeRing) + f, 0.0, domeRingZ), Polar(1.0, 0.0, 0.0), {0.0, 1.0, 0.4}, 1.2 * f);
        }
        {
            const double a = 0.5 * kTau, r = std::max(out, domeRing + 4.0 * o);
            const double z = faceZ + 0.36 * (topZ - faceZ);
            k.Pipe({Polar(r, a, z + 0.02), Polar(r, a, z), Polar(0.3 * rc, a, z)}, o, Finish::Metal);
            Feed(Polar(r, a, topZ), {Polar(r, a, z + 0.02)}, o);
            k.Valve(Polar(domeRing + 0.5 * (r - domeRing) + o, a, z), Polar(1.0, a, 0.0), {0.0, -1.0, 0.4}, 1.2 * o);
        }
    }

    struct PumpPorts {
        Vec3d axisLow, axisHigh;      // ends of the machine
        Vec3d fuelOut, fuelDirection;
        Vec3d oxidiserOut, oxidiserDirection;
        Vec3d fuelIn, oxidiserIn;     // where a feed line joins, and...
        Vec3d turbineIn, turbineOut;
        double radius = 0.0, length = 0.0;
    };

    static double PumpRadius(double watts) { return 0.018 + 0.078 * std::cbrt(watts / 1e6); }

    // A turbopump at an angle round the engine. hasFuel and hasOxidiser: which pumps sit on its shaft.
    // inverted: the turbine on top (under its preburner) and the pumps below.
    PumpPorts Turbopump(double angle, double watts, bool hasFuel, bool hasOxidiser, bool inverted) {
        PumpPorts ports;
        const double r = PumpRadius(watts);
        const double full = (hasFuel && hasOxidiser ? 5.0 : 3.9) * r;
        double away = std::max(flangeRadius, outletRing + outletTube) + 1.5 * r + 0.02 + 0.06 * rc;
        // As low as the bell lets it, but not above the gimbal.
        double low = std::min(faceZ - 0.55 * full, pivotZ - 0.15 * gimbalSize - full);
        if (inverted) {
            low = std::min(low, plateZ - full - 2.0 * r);  // room for its preburner
            low = std::max(low, -half + 0.3 * p.bellLength);
            away = std::max(away, OuterRadius(low) + 0.04 + 1.15 * r);
        }
        while (OuterRadius(low) + 0.04 + 1.15 * r > away + 1e-6 && low < faceZ) {
            low += 0.01;
        }
        const double length = std::clamp(plateZ - (inverted ? 1.7 * r : 0.0) - low, 2.4 * r, full);
        const Vec3d foot = Polar(away, angle, low);
        const Vec3d axis(0.0, 0.0, inverted ? -1.0 : 1.0);
        const Vec3d origin = inverted ? foot + Vec3d(0.0, 0.0, length) : foot;
        const double l = length / (hasFuel && hasOxidiser ? 5.0 : 3.9);
        auto at = [&](double t) { return origin + axis * (t * l); };
        // Turbine housing, then the pumps, then the inlet.
        std::vector<RZ> body{{0.0, 0.0}, {0.72 * r, 0.0}, {0.98 * r, 0.25 * l}, {0.98 * r, 0.85 * l}, {0.74 * r, 1.0 * l}, {0.74 * r, 1.3 * l}, {0.9 * r, 1.45 * l}, {0.9 * r, 2.2 * l}, {0.68 * r, 2.35 * l}};
        if (hasFuel && hasOxidiser) {
            body.insert(body.end(), {{0.68 * r, 2.7 * l}, {0.86 * r, 2.85 * l}, {0.86 * r, 3.6 * l}, {0.6 * r, 3.8 * l}, {0.6 * r, 4.6 * l}, {0.0, 4.6 * l}});
        } else {
            body.insert(body.end(), {{0.68 * r, 2.5 * l}, {0.62 * r, 2.7 * l}, {0.62 * r, 3.4 * l}, {0.0, 3.4 * l}});
        }
        k.Lathe(Chamfered(body, 0.05 * r), Finish::Metal, k.Count(44, 12), origin, axis);
        k.Flange(at(0.95), axis, 1.12 * r, 0.16 * l, 22);
        k.Flange(at(2.28), axis, 0.96 * r, 0.14 * l, 20);
        const double fuelTube = std::clamp(LineRadius(p.fuelFlow, Density(), d.propellants == Propellants::Hydrolox ? 70.0 : 18.0), 0.14 * r, 0.42 * r);
        const double oxidiserTube = std::clamp(LineRadius(p.oxidiserFlow, 1141.0, 16.0), 0.14 * r, 0.42 * r);
        // The spirals leave towards the engine's two sides.
        if (hasFuel) {
            ports.fuelOut = k.Volute(at(1.82), {0.0, 0.0, 1.0}, 0.82 * r, fuelTube, angle - 0.3, true, Finish::Metal, ports.fuelDirection);
        }
        if (hasOxidiser) {
            ports.oxidiserOut = k.Volute(at(hasFuel ? 3.2 : 1.82), {0.0, 0.0, 1.0}, 0.82 * r, oxidiserTube, angle + 0.3, false, Finish::Metal, ports.oxidiserDirection);
        }
        const double end = hasFuel && hasOxidiser ? 4.6 : 3.4;
        if (hasOxidiser) {
            ports.oxidiserIn = at(end);
        }
        if (hasFuel) {
            ports.fuelIn = hasOxidiser ? at(2.5) : at(end);
        }
        ports.turbineIn = at(0.5);
        ports.turbineOut = at(0.0);
        ports.radius = r;
        ports.length = length;
        ports.axisLow = foot;
        ports.axisHigh = foot + Vec3d(0.0, 0.0, length);
        // Feet to the chamber.
        for (const double t : {0.35, 0.75}) {
            const double z = low + t * length;
            const double inner = z > throatZ ? OuterRadius(std::min(z, faceZ)) : OuterRadius(z);
            if (z < faceZ + 0.5 * (domeZ - faceZ)) {
                k.Rod(Polar(inner - 0.01, angle + 0.35, std::min(z, faceZ)), Polar(away - 0.7 * r, angle + 0.05, z), 0.07 * r + 0.003, Finish::Metal);
                k.Rod(Polar(inner - 0.01, angle - 0.35, std::min(z, faceZ)), Polar(away - 0.7 * r, angle - 0.05, z), 0.07 * r + 0.003, Finish::Metal);
            }
        }
        return ports;
    }

    // From a pump's outlet down to the ring line on the bell.
    void FuelDown(const PumpPorts& pump, double radius) {
        const Vec3d from = pump.fuelOut;
        const Vec3d ahead = from + pump.fuelDirection * (2.5 * radius);
        const double a = std::atan2(ahead.y, ahead.x);
        const double reach = std::hypot(ahead.x, ahead.y);
        const double land = a - 0.25;
        std::vector<Vec3d> path{from, ahead, Polar(reach, a, ahead.z - 3.0 * radius)};
        // Down along the bell, at a distance that clears its bands.
        const double start = ahead.z - 3.0 * radius, stop = manifoldZ + 4.0 * radius;
        const int steps = std::clamp(int((start - stop) / (5.0 * radius)), 0, 6);
        std::vector<Vec3d> straps;
        for (int i = 1; i <= steps; ++i) {
            const double t = double(i) / (steps + 1), z = start + (stop - start) * t;
            const double close = OuterRadius(z) + 1.5 * radius + 0.02 + 0.014 * re;
            const double ease = std::min(1.0, 2.5 * t);
            path.push_back(Polar(std::max(close, reach + (close - reach) * ease), a - 0.25 * t, z));
            straps.push_back(path.back());
        }
        path.push_back(Polar(manifoldRing + 0.4 * manifoldTube + 2.0 * radius, land, manifoldZ + 1.5 * radius));
        path.push_back(Polar(manifoldRing, land, manifoldZ));
        k.Pipe(path, radius, Finish::Metal, 3.0 * radius);
        k.Valve((path[1] + path[2]) * 0.5 + Vec3d(0.0, 0.0, -0.6 * radius), path[2] - path[1], Polar(1.0, a, 0.2), 1.25 * radius);
        for (size_t i = 1; i + 1 < straps.size(); i += 2) {
            const Vec3d at = straps[i];
            const double turn = std::atan2(at.y, at.x), r = std::hypot(at.x, at.y), inner = OuterRadius(at.z);
            if (r - radius > inner + 0.005) {
                k.Torus(1.02 * radius, 0.005, 0.012, 0.0, Finish::Metal, at, straps[i + 1] - straps[i - 1]);
                k.BoxAt(0.5 * (inner + r - radius), turn, at.z, {r - radius - inner + 0.02, 0.5 * radius, 0.016}, 0.002, Finish::Metal);
            }
        }
    }

    // From a pump's outlet up into the dome.
    void OxidiserUp(const PumpPorts& pump, double radius) {
        const Vec3d from = pump.oxidiserOut;
        const Vec3d ahead = from + pump.oxidiserDirection * (2.2 * radius);
        const double a = std::atan2(ahead.y, ahead.x);
        const double z = faceZ + 0.4 * (topZ - faceZ) * 0.95;
        const double reach = std::max(std::hypot(ahead.x, ahead.y) * 0.9, domeRing + 5.0 * radius);
        std::vector<Vec3d> path{from, ahead};
        path.push_back(Polar(reach, a + 0.12, 0.5 * (ahead.z + z)));
        path.push_back(Polar(reach, a + 0.2, z));
        path.push_back(Polar(0.35 * rc, a + 0.2, z));
        k.Pipe(path, radius, Finish::Metal, 3.0 * radius);
        const double valveAt = 0.5 * (domeRing + 0.05 + reach - 1.5 * radius);
        k.Valve(Polar(valveAt, a + 0.2, z), Polar(1.0, a + 0.2, 0.0), {-std::sin(a + 0.2), std::cos(a + 0.2), 0.15}, 1.25 * radius);
    }

    void Pumps() {
        const double fuelDensity = Density(), oxidiserDensity = std::max(vessel::GetResource(OxidiserOf(d.propellants)).density, 50.0);
        const bool light = d.propellants == Propellants::Hydrolox;
        const double fuelLine = std::clamp(LineRadius(p.fuelFlow, fuelDensity, light ? 60.0 : 16.0), 0.01, 0.2);
        const double oxidiserLine = std::clamp(LineRadius(p.oxidiserFlow, oxidiserDensity, 15.0), 0.01, 0.2);
        const double fuelFeed = std::clamp(LineRadius(p.fuelFlow, fuelDensity, light ? 25.0 : 11.0), 0.016, 0.32);
        const double oxidiserFeed = std::clamp(LineRadius(p.oxidiserFlow, oxidiserDensity, 11.0), 0.016, 0.32);
        const bool staged = d.cycle == Cycle::StagedCombustion || d.cycle == Cycle::FullFlow;
        const bool two = light ? d.cycle != Cycle::Expander || d.thrustVacuum > 3e5 : d.cycle == Cycle::FullFlow;
        const double fuelWatts = p.fuelPump.power, oxidiserWatts = p.oxidiserPump.power;

        if (!two) {
            const PumpPorts pump = Turbopump(0.0, fuelWatts + oxidiserWatts, true, true, staged);
            const double r = pump.radius;
            FuelDown(pump, fuelLine);
            OxidiserUp(pump, oxidiserLine);
            // Feeds: oxidiser into the end, fuel from the side.
            const double away = std::hypot(pump.axisLow.x, pump.axisLow.y);
            if (staged) {
                const double beside = away + r + 1.6 * oxidiserFeed + 0.03;
                const double z = pump.oxidiserIn.z - 1.6 * oxidiserFeed;
                Feed(Polar(beside, 0.0, topZ), {Polar(beside, 0.0, pivotZ - 2.0 * oxidiserFeed), Polar(beside, 0.0, z), Polar(away, 0.0, z), pump.oxidiserIn + Vec3d(0.0, 0.0, 0.02)}, oxidiserFeed, Finish::White);
            } else {
                Feed({away, 0.0, topZ}, {pump.oxidiserIn - Vec3d(0.0, 0.0, 0.01)}, std::min(oxidiserFeed, 0.62 * r + 0.01), Finish::White);
            }
            {
                const double a = 0.42 + 0.6 * fuelFeed / away;
                const double beside = away + 0.8 * r + 1.2 * fuelFeed;
                Feed(Polar(beside, a, topZ), {Polar(beside, a, pump.fuelIn.z + 1.5 * fuelFeed), Polar(beside, a, pump.fuelIn.z), pump.fuelIn + Polar(0.4 * r, a, 0.0)}, fuelFeed);
            }
            if (d.cycle == Cycle::GasGenerator) {
                Generator(pump, 0.0);
            } else if (staged) {
                Preburner(pump, 0.0);
            } else {
                Expand(pump, 0.0);
            }
        } else {
            const PumpPorts fuel = Turbopump(0.0, fuelWatts, true, false, staged);
            const PumpPorts oxidiser = Turbopump(0.5 * kTau, oxidiserWatts, false, true, staged);
            FuelDown(fuel, fuelLine);
            OxidiserUp(oxidiser, oxidiserLine);
            for (const bool isFuel : {true, false}) {
                const PumpPorts& pump = isFuel ? fuel : oxidiser;
                const double a = isFuel ? 0.0 : 0.5 * kTau;
                const double line = std::min(isFuel ? fuelFeed : oxidiserFeed, isFuel ? 0.32 : 0.3);
                const double away = std::hypot(pump.axisLow.x, pump.axisLow.y);
                const Vec3d in = isFuel ? pump.fuelIn : pump.oxidiserIn;
                if (staged) {
                    const double beside = away + pump.radius + 1.6 * line + 0.03;
                    const double z = in.z - 1.6 * line;
                    Feed(Polar(beside, a, topZ), {Polar(beside, a, pivotZ - 2.0 * line), Polar(beside, a, z), Polar(away, a, z), in + Vec3d(0.0, 0.0, 0.02)}, line, Finish::White);
                } else {
                    Feed(Polar(away, a, topZ), {in - Vec3d(0.0, 0.0, 0.01)}, std::min(line, 0.62 * pump.radius + 0.01), Finish::White);
                }
                if (staged) {
                    Preburner(pump, a);
                } else if (d.cycle == Cycle::GasGenerator) {
                    if (isFuel) {
                        Generator(pump, a);
                    } else {
                        // Gas from the other turbine, in a pipe round the back.
                        const double g = 0.4 * fuel.radius;
                        const double ring = std::max(flangeRadius, outletRing + outletTube) + 1.4 * g;
                        std::vector<Vec3d> path{fuel.turbineOut + Vec3d(0.0, 0.0, 0.4 * fuel.radius)};
                        const double z = std::max(0.5 * (fuel.turbineIn.z + pump.turbineIn.z), throatZ + 0.1 * (faceZ - throatZ));
                        for (int i = 1; i <= 7; ++i) {
                            path.push_back(Polar(ring, -0.5 * kTau * i / 8.0, z));
                        }
                        path.push_back(pump.turbineIn);
                        k.Pipe(path, 0.7 * g, Finish::Nozzle, 4.0 * g);
                        Exhaust(pump, a, 0.6 * pump.radius);
                    }
                } else if (isFuel) {
                    Expand(pump, a);
                }
            }
        }
        // The warm fuel goes from the walls to the injector.
        if (regenerative && d.cycle != Cycle::Expander && !light) {
            for (int i = 0; i < 6; ++i) {
                const double a = kTau * (i + 0.5) / 6.0;
                const double r = 0.35 * outletTube + 0.006;
                k.Pipe({Polar(outletRing, a, outletZ), Polar(outletRing + outletTube + 2.0 * r, a, outletZ), Polar(outletRing + outletTube + 2.0 * r, a, domeRingZ), Polar(domeRing - 0.02, a, domeRingZ)}, r,
                       Finish::Nozzle);
            }
        } else if (light && d.cycle != Cycle::Expander) {
            for (const double a : {0.2 * kTau, 0.7 * kTau}) {
                const double r = 0.8 * outletTube;
                k.Pipe({Polar(outletRing, a, outletZ), Polar(outletRing + 2.4 * r, a, outletZ), Polar(outletRing + 2.4 * r, a, domeRingZ), Polar(domeRing - 0.02, a, domeRingZ)}, r, Finish::Metal);
            }
        }
    }

    // Burns a little propellant for the turbine.
    void Generator(const PumpPorts& pump, double angle) {
        const double r = 0.42 * pump.radius + 0.012, length = 3.2 * r;
        const double away = std::hypot(pump.axisLow.x, pump.axisLow.y);
        const double a = angle - (1.15 * pump.radius + 1.6 * r) / away;
        const Vec3d foot = Polar(away + 0.2 * pump.radius, a, pump.turbineIn.z + 0.6 * r);
        k.Lathe(Chamfered({{0.0, 0.0}, {0.75 * r, 0.0}, {r, 0.3 * r}, {r, length}, {1.35 * r, length}, {1.35 * r, length + 0.35 * r}, {0.9 * r, length + 0.4 * r}, {0.65 * r, length + 0.9 * r}, {0.0, length + 0.9 * r}}, 0.06 * r),
                Finish::Nozzle, k.Count(32, 10), foot);
        k.BoltRing(foot + Vec3d(0.0, 0.0, length + 0.35 * r), {0.0, 0.0, 1.0}, 1.18 * r, 14, 0.1 * r);
        k.Pipe({foot + Vec3d(0.0, 0.0, 0.1), foot - Vec3d(0.0, 0.0, 0.5 * r), pump.turbineIn - Vec3d(0.0, 0.0, 0.1 * pump.radius)}, 0.62 * r, Finish::Nozzle);
        // Its two feeds, tapped off the pumps.
        const Vec3d top = foot + Vec3d(0.0, 0.0, length + 0.8 * r);
        const double line = 0.2 * r + 0.004;
        if (pump.fuelOut.Length() > 0.0) {
            const Vec3d from = pump.fuelOut + pump.fuelDirection * 0.02;
            k.Pipe({from, Polar(std::hypot(from.x, from.y) + 0.1, std::atan2(from.y, from.x), from.z + 0.02), top + Polar(1.6 * r, a, 0.6 * r), top}, line, Finish::Metal, 0.08);
        }
        const Vec3d beside = Polar(away - 0.1, a - 0.2, top.z + 0.5 * r);
        k.Pipe({Polar(0.8 * rc, a - 0.25, domeRingZ + 0.06), Polar(0.8 * rc + 0.12, a - 0.25, domeRingZ + 0.1), beside, top - Vec3d(0.0, 0.0, 0.2 * r)}, line, Finish::Metal, 0.08);
        k.Valve(beside * 0.5 + (Polar(0.8 * rc + 0.12, a - 0.25, domeRingZ + 0.1)) * 0.5, beside - Polar(0.8 * rc + 0.12, a - 0.25, domeRingZ + 0.1), {0.0, 0.0, 1.0}, 1.5 * line);
        if (d.propellants != Propellants::Hydrolox) {
            Exhaust(pump, angle, 0.72 * pump.radius);
        }
    }

    // The turbine's exhaust: a pipe down beside the bell, or into a big bell's thin end to film it.
    void Exhaust(const PumpPorts& pump, double angle, double radius) {
        const Vec3d from = pump.turbineOut;
        const double away = std::hypot(from.x, from.y);
        const bool into = jointZ > -half + 0.02 && regenerative;
        const double end = into ? jointZ - 0.04 - 0.6 * radius : -half + 0.16 * p.bellLength;
        if (into) {
            const double wall = InnerRadius(end) + BellWall(end);
            // A ring that tapers as it goes round.
            std::vector<Vec3d> path;
            std::vector<double> radii;
            const int steps = k.Count(72, 18);
            const double start = angle + 0.45;
            for (int i = 0; i <= steps; ++i) {
                const double t = double(i) / steps, r = radius * (0.95 - 0.68 * t);
                path.push_back(Polar(wall + 0.75 * r, start + 0.95 * kTau * t, end));
                radii.push_back(r);
            }
            const Vec3d ahead = Polar(1.0, start - 0.25 * kTau, 0.0);
            const Vec3d mouth = path.front();
            k.Sweep(path, radii, Finish::Nozzle, k.Count(18, 6));
            const double z1 = std::min(from.z - 1.2 * radius, 0.5 * (from.z + end));
            k.Pipe({from + Vec3d(0.0, 0.0, 0.02), {from.x, from.y, z1}, mouth + ahead * (3.5 * radius) + Vec3d(0.0, 0.0, 0.6 * (z1 - end)), mouth + ahead * (1.5 * radius), mouth}, 0.94 * radius, Finish::Nozzle, 2.4 * radius);
        } else {
            std::vector<Vec3d> path{from + Vec3d(0.0, 0.0, 0.02)};
            const int steps = 7;
            for (int i = 1; i <= steps; ++i) {
                const double z = from.z + (end - from.z) * i / steps;
                path.push_back(Polar(std::max(away, OuterRadius(z) + 1.15 * radius + 0.035 + 0.012 * re), angle + 0.06 * i / steps, z));
            }
            k.Pipe(path, radius, Finish::Nozzle, 0.6 * p.bellLength / steps);
            // Its open end, and straps to the bell.
            const Vec3d last = path.back(), before = path[path.size() - 2];
            const Vec3d w = (last - before).Normalized();
            k.Lathe({{0.0, 0.0}, {0.86 * radius, 0.0}}, Finish::Dark, k.Count(24, 8), last + w * 0.002, -w, 255);
            k.Torus(radius, 0.05 * radius + 0.002, 0.12 * radius, 0.0, Finish::Nozzle, last, w);
            for (const int i : {3, 5}) {
                const Vec3d at = path[size_t(i)];
                const double a = std::atan2(at.y, at.x), r = std::hypot(at.x, at.y);
                k.Torus(1.02 * radius, 0.006, 0.014, 0.0, Finish::Metal, at, (path[size_t(i) + 1] - path[size_t(i) - 1]).Normalized());
                const double inner = OuterRadius(at.z);
                k.BoxAt(0.5 * (inner + r - radius), a, at.z, {std::max(r - radius - inner, 0.01) + 0.02, 0.5 * radius, 0.018}, 0.002, Finish::Metal);
            }
        }
        k.Flange(from - Vec3d(0.0, 0.0, 0.35 * radius), {0.0, 0.0, 1.0}, 1.3 * radius, 0.22 * radius, 14);
    }

    // On top of an inverted turbopump; the hot gas goes over into the dome.
    void Preburner(const PumpPorts& pump, double angle) {
        const double r = 0.78 * pump.radius;
        const Vec3d top = pump.axisHigh;
        const double length = std::clamp(plateZ - 0.02 - top.z, 1.2 * r, 2.2 * r);
        k.Lathe(Chamfered({{0.0, -0.1 * r}, {0.85 * r, -0.1 * r}, {0.92 * r, 0.1 * length}, {0.92 * r, 0.62 * length}, {1.25 * r, 0.64 * length}, {1.25 * r, 0.8 * length}, {0.9 * r, 0.82 * length}, {0.55 * r, length}, {0.0, length}}, 0.05 * r),
                Finish::Nozzle, k.Count(36, 10), top);
        k.BoltRing(top + Vec3d(0.0, 0.0, 0.8 * length), {0.0, 0.0, 1.0}, 1.1 * r, 18, 0.07 * r + 0.002);
        // The duct: short and thick, from the turbine's side into the dome.
        const double duct = std::min(0.62 * pump.radius, 0.6 * rc);
        const double z = faceZ + 0.42 * (topZ - faceZ);
        const double away = std::hypot(top.x, top.y);
        const Vec3d out = Polar(away - 0.4 * pump.radius, angle, pump.turbineIn.z);
        k.Pipe({out, Polar(0.5 * (away + domeRing), angle, 0.55 * pump.turbineIn.z + 0.45 * z), Polar(0.3 * rc, angle, z)}, duct, Finish::Nozzle, 1.5 * duct);
        k.Flange(Polar(0.55 * (away - 0.8 * pump.radius) + 0.45 * domeRing, angle, 0.5 * (pump.turbineIn.z + z)), out - Polar(0.3 * rc, angle, z), 1.28 * duct, 0.25 * duct, 18);
        // High-pressure lines up from the pumps.
        const double line = 0.2 * r + 0.004;
        for (const double side : {-1.0, 1.0}) {
            const double a = angle + side * (1.35 * pump.radius + line) / away;
            const double low = pump.axisLow.z + (side > 0.0 ? 0.35 : 0.55) * pump.length;
            k.Pipe({Polar(away + 0.7 * pump.radius, angle + side * 0.4 * pump.radius / away, low), Polar(away + 1.1 * pump.radius, a, low + 0.05), Polar(away + 0.6 * pump.radius, a, top.z + 0.7 * length),
                    top + Vec3d(0.0, 0.0, 0.72 * length)},
                   line, Finish::Metal, 0.1);
            k.Valve(Polar(away + 0.85 * pump.radius, a, 0.5 * (low + top.z + 0.7 * length)), {0.0, 0.0, 1.0}, Polar(1.0, a + side * 0.6, 0.0), 1.5 * line);
        }
    }

    // Warm fuel from the walls through the turbine, and on to the injector.
    void Expand(const PumpPorts& pump, double angle) {
        const double r = std::min(0.45 * pump.radius + 0.01, 0.12);
        const double away = std::hypot(pump.axisLow.x, pump.axisLow.y);
        const double a = angle - 0.55;
        k.Pipe({Polar(outletRing, a, outletZ), Polar(outletRing + 2.6 * r, a, outletZ), Polar(0.5 * (away + outletRing), a + 0.1, pump.turbineIn.z), pump.turbineIn}, r, Finish::Metal);
        const Vec3d out = pump.turbineOut;
        const double b = angle + 0.75;
        k.Pipe({out + Vec3d(0.0, 0.0, 0.01), out - Vec3d(0.0, 0.0, 1.8 * r), Polar(away, b, out.z - 1.8 * r), Polar(away, b, domeRingZ), Polar(domeRing - 0.02, b, domeRingZ)}, 1.1 * r, Finish::Metal, 2.4 * r);
    }

    void Actuators() {
        if (d.gimbalDeg < 0.1) {
            return;
        }
        const double radius = 0.014 + 0.018 * std::sqrt(d.thrustVacuum / 1e6) + 0.05 * rt;
        for (const double a : {0.14 * kTau, 0.39 * kTau}) {
            const double lowZ = throatZ + 0.15 * (faceZ - throatZ);
            const double inner = OuterRadius(lowZ);
            const Vec3d low = Polar(inner + 1.6 * radius + 0.02, a, lowZ);
            const Vec3d high = Polar(std::max(1.35 * mountRadius, flangeRadius + 3.0 * radius), a, plateZ - 1.2 * radius);
            const Vec3d w = (high - low).Normalized();
            const double length = (high - low).Length();
            k.Rod(low, low + w * (0.5 * length), 0.45 * radius, Finish::Metal);
            k.Rod(low + w * (0.42 * length), low + w * (0.9 * length), radius, Finish::White);
            k.Rod(low + w * (0.4 * length), low + w * (0.44 * length), 1.15 * radius, Finish::Metal);
            k.Rod(low + w * (0.88 * length), high, 0.7 * radius, Finish::Metal);
            const Vec3d side(-std::sin(a), std::cos(a), 0.0);
            k.Rod(low - side * (1.1 * radius), low + side * (1.1 * radius), 0.75 * radius, Finish::Metal);
            k.Rod(high - side * (1.1 * radius), high + side * (1.1 * radius), 0.75 * radius, Finish::Metal);
            // Its motor beside it.
            const Vec3d m = low + w * (0.62 * length) + Cross(w, side) * (-1.7 * radius);
            k.Rod(m - w * (0.14 * length), m + w * (0.14 * length), 0.7 * radius, Finish::Dark);
            k.BoxAt(inner + 0.6 * radius, a, lowZ, {1.6 * radius + 0.03, 1.6 * radius, 1.4 * radius}, 0.004, Finish::Metal);
            k.moving = false;
            const double out = std::hypot(high.x, high.y);
            k.BoxAt(0.5 * (0.8 * mountRadius + out), a, 0.5 * (plateZ + topZ), {out + 1.2 * radius - 0.8 * mountRadius, 2.0 * radius, topZ - plateZ}, 0.004, Finish::Metal);
            k.BoxAt(out, a, plateZ - 0.5 * radius, {1.5 * radius, 3.4 * radius, 1.1 * radius}, 0.004, Finish::Metal);
            k.moving = true;
        }
    }

    void Boxes() {
        // The engine's computer on the chamber's free side, its cables, and helium for restarts.
        const double size = 0.09 + 0.1 * std::min(rc, 0.3);
        const double a = -0.25 * kTau;
        const double r = std::max(flangeRadius, outletRing + outletTube) + 0.45 * size + 0.02;
        const double z = faceZ - 0.2 * size;
        k.BoxAt(r, a, z, {0.7 * size, 1.5 * size, 1.1 * size}, 0.006, Finish::White);
        k.BoxAt(r + 0.36 * size, a, z, {0.03, 1.15 * size, 0.75 * size}, 0.003, Finish::Dark);
        for (int i = 0; i < 4; ++i) {
            const Vec3d plug = Polar(r, a, z - 0.55 * size) + Vec3d(-std::sin(a), std::cos(a), 0.0) * ((i - 1.5) * 0.3 * size);
            k.Rod(plug, plug - Vec3d(0.0, 0.0, 0.03), 0.09 * size, Finish::Metal);
        }
        const double wire = 0.004 + 0.012 * std::min(rc, 0.3);
        const double low = z - 0.55 * size - 0.02;
        const double shell = OuterRadius(throatZ + 0.4 * (faceZ - throatZ)) + 2.0 * wire + 0.02;
        k.Harness({Polar(r, a + 0.1, low), Polar(r, a + 0.1, low - 0.05), Polar(shell + 0.03, a + 0.5, low - 0.08), Polar(shell + 0.03, a + 1.0, low - 0.06), Polar(shell + 0.05, a + 1.35, low)}, wire);
        k.Harness({Polar(r, a - 0.1, low), Polar(r, a - 0.1, low - 0.06), Polar(shell + 0.04, a - 0.5, low - 0.1), Polar(shell + 0.04, a - 1.1, low - 0.07), Polar(shell + 0.05, a - 1.35, low)}, 0.8 * wire);
        k.Harness({Polar(r, a, z + 0.5 * size), Polar(r, a, z + 0.8 * size), Polar(0.9 * domeRing + 0.1, a - 0.2, pivotZ - 0.05), Polar(0.7 * mountRadius + 0.05, a - 0.25, plateZ - 0.02)}, wire);
        // Sensor lines.
        for (int i = 0; i < 4; ++i) {
            const double b = a + 0.55 + 0.16 * i + (i > 1 ? 4.0 : 0.0);
            const double from = throatZ + (0.2 + 0.12 * i) * (faceZ - throatZ);
            k.Pipe({Polar(OuterRadius(from) - 0.005, b, from), Polar(OuterRadius(from) + 0.04, b, from), Polar(shell + 0.05, b + 0.2, faceZ - 0.05 - 0.03 * i), Polar(r - 0.2 * size, a + (i < 2 ? 0.2 : -0.2), z - 0.2 * size)}, 0.004 + 0.004 * rc,
                   i % 2 ? Finish::Copper : Finish::Metal, 0.05);
        }
        const int bottles = std::min(3, d.restarts);
        const double ball = 0.05 + 0.16 * std::min(rc, 0.35);
        for (int i = 0; i < bottles; ++i) {
            const double b = 0.78 * kTau + (i - 0.5 * (bottles - 1)) * 2.3 * ball / (r + ball) + 0.75;
            const Vec3d centre = Polar(std::max(flangeRadius, domeRing) + 1.3 * ball, b, faceZ + 0.45 * (pivotZ - faceZ));
            k.Sphere(centre, ball, Finish::Dark);
            k.Torus(1.005 * ball, 0.006, 0.012, 0.0, Finish::Metal, centre);
            k.Rod(centre + Vec3d(0.0, 0.0, 0.95 * ball), centre + Vec3d(0.0, 0.0, 1.3 * ball), 0.16 * ball, Finish::Metal);
            k.Rod(centre, Polar(0.7 * domeRing, b, centre.z), 0.2 * ball, Finish::Metal);
            k.Pipe({centre + Vec3d(0.0, 0.0, 1.25 * ball), centre + Vec3d(0.0, 0.0, 1.6 * ball), Polar(0.6 * domeRing, b + 0.3, centre.z + 1.2 * ball), Polar(0.6 * domeRing, b + 0.3, domeRingZ + 0.05)}, 0.006, Finish::Metal, 0.03);
        }
        // The igniter, on hydrogen, methane and kerosene engines.
        if (d.propellants != Propellants::Hypergolic) {
            const double b = -0.17 * kTau;
            const Vec3d foot = Polar(0.62 * rc, b, faceZ + 0.35 * (domeZ - faceZ));
            const Vec3d up = Polar(0.5, b, 1.0).Normalized();
            k.Rod(foot, foot + up * (0.35 * rc + 0.06), 0.035 * rc + 0.008, Finish::Metal);
            k.Rod(foot + up * (0.35 * rc + 0.06), foot + up * (0.45 * rc + 0.09), 0.045 * rc + 0.009, Finish::Red);
        }
    }

    const EngineDesign& d;
    const EnginePerformance& p;
    Kit k;
    EngineMesh& mesh_;
    double detail_ = 1.0;
    std::vector<ContourPoint> contour;
    double half = 0.0, throatZ = 0.0, faceZ = 0.0, topZ = 0.0, rt = 0.0, rc = 0.0, re = 0.0;
    double wallThroat = 0.0, wallExit = 0.0, chamberWall = 0.0, flangeRadius = 0.0, jointZ = 0.0;
    double manifoldTube = 0.0, manifoldZ = 0.0, manifoldRing = 0.0;
    double outletRing = 0.0, outletZ = 0.0, outletTube = 0.0;
    double domeZ = 0.0, domeRing = 0.0, domeRingZ = 0.0, pivotZ = 0.0, plateZ = 0.0, gimbalSize = 0.0, mountRadius = 0.0;
    bool regenerative = true, tubes = false, glows = false;
};

}  // namespace

const char* Name(Finish finish) {
    static const char* const names[] = {"Nozzle", "Metal", "Copper", "Dark", "White", "Rubber", "Red", "Blanket"};
    return names[std::clamp(int(finish), 0, int(Finish::Count) - 1)];
}

size_t EngineMesh::TriangleCount() const {
    size_t count = 0;
    for (const MeshSection& section : sections) {
        count += section.triangles.size() / 3;
    }
    return count;
}

EngineMesh BuildEngineMesh(const EngineDesign& design, const EnginePerformance& performance, double detail) {
    EngineMesh mesh;
    if (performance.throatRadius > 0.0 && performance.exitRadius > performance.throatRadius) {
        mesh.sections.reserve(2 * size_t(Finish::Count));
        EngineBuilder(design, performance, detail, mesh).Build();
    }
    return mesh;
}

}  // namespace rocket
