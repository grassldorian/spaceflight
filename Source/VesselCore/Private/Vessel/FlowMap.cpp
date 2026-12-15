#include "Vessel/FlowMap.h"

#include "Vessel/VesselModel.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace vessel {

using astro::Vec3d;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int N = FlowMap::kSize;

struct Section {
    Vec3d a, b;      // the axis' ends, craft space
    Vec3d u, v;      // across it
    double ra, rb;
};

void AddSections(const std::vector<ProfilePoint>& profile, const Vec3d& position, const astro::Quatd& rotation, std::vector<Section>& out)
{
    const Vec3d u = rotation.Rotate(Vec3d(1.0, 0.0, 0.0));
    const Vec3d v = rotation.Rotate(Vec3d(0.0, 1.0, 0.0));
    auto place = [&](double z) { return position + rotation.Rotate(Vec3d(0.0, 0.0, z)); };
    if (profile.size() < 2) {
        return;
    }
    out.push_back({place(profile.front().z), place(profile.front().z), u, v, 0.0, profile.front().radius});
    for (size_t i = 1; i < profile.size(); ++i) {
        out.push_back({place(profile[i - 1].z), place(profile[i].z), u, v, profile[i - 1].radius, profile[i].radius});
    }
    out.push_back({place(profile.back().z), place(profile.back().z), u, v, profile.back().radius, 0.0});
}

// Squared distance to the nearest marked cell along one line, and which one it is (lower envelope of parabolas).
void NearestOnLine(const double* f, const int* from, int stride, double step, double* outD, int* outFrom)
{
    int hull[N];
    double edge[N + 1];
    int count = 0;
    const double h2 = step * step;
    for (int q = 0; q < N; ++q) {
        const double fq = f[q * stride];
        if (fq == std::numeric_limits<double>::infinity()) {
            continue;
        }
        double s = -std::numeric_limits<double>::infinity();
        while (count > 0) {
            const int p = hull[count - 1];
            s = ((fq / h2 + static_cast<double>(q) * q) - (f[p * stride] / h2 + static_cast<double>(p) * p)) / (2.0 * (q - p));
            if (s > edge[count - 1]) {
                break;
            }
            --count;
            s = -std::numeric_limits<double>::infinity();
        }
        hull[count] = q;
        edge[count] = s;
        ++count;
    }
    if (count == 0) {
        for (int q = 0; q < N; ++q) {
            outD[q] = std::numeric_limits<double>::infinity();
            outFrom[q] = -1;
        }
        return;
    }
    int k = 0;
    for (int q = 0; q < N; ++q) {
        while (k + 1 < count && edge[k + 1] < q) {
            ++k;
        }
        const double d = (q - hull[k]) * step;
        outD[q] = d * d + f[hull[k] * stride];
        outFrom[q] = from[hull[k] * stride];
    }
}

// For every cell the distance to the nearest one with mark == wanted, and its index.
void Nearest(const std::vector<char>& mark, char wanted, double stepY, double stepZ, std::vector<double>& distance, std::vector<int>& nearest)
{
    std::vector<double> d(N * N);
    std::vector<int> from(N * N);
    for (int i = 0; i < N * N; ++i) {
        d[i] = mark[i] == wanted ? 0.0 : std::numeric_limits<double>::infinity();
        from[i] = i;
    }
    double lineD[N];
    int lineFrom[N];
    for (int z = 0; z < N; ++z) {
        NearestOnLine(&d[z * N], &from[z * N], 1, stepY, lineD, lineFrom);
        std::copy(lineD, lineD + N, &d[z * N]);
        std::copy(lineFrom, lineFrom + N, &from[z * N]);
    }
    for (int y = 0; y < N; ++y) {
        NearestOnLine(&d[y], &from[y], N, stepZ, lineD, lineFrom);
        for (int z = 0; z < N; ++z) {
            d[z * N + y] = lineD[z];
            from[z * N + y] = lineFrom[z];
        }
    }
    distance.resize(N * N);
    for (int i = 0; i < N * N; ++i) {
        distance[i] = std::sqrt(d[i]);
    }
    nearest = std::move(from);
}

void Blur(std::vector<double>& field, int times)
{
    std::vector<double> next(N * N);
    for (int time = 0; time < times; ++time) {
        for (int pass = 0; pass < 2; ++pass) {
            const int stride = pass == 0 ? 1 : N;
            for (int z = 0; z < N; ++z) {
                for (int y = 0; y < N; ++y) {
                    const int i = z * N + y;
                    const int k = pass == 0 ? y : z;
                    const double before = field[k > 0 ? i - stride : i];
                    const double after = field[k < N - 1 ? i + stride : i];
                    next[i] = 0.25 * (before + after) + 0.5 * field[i];
                }
            }
            field.swap(next);
        }
    }
}

// Points on the skin of all sections.
FlowHull HullOf(const std::vector<Section>& sections, int maxPoints)
{
    double area = 0.0;
    for (const Section& s : sections) {
        const double slant = std::hypot((s.b - s.a).Length(), s.rb - s.ra);
        area += kPi * (s.ra + s.rb) * slant;
    }
    FlowHull hull;
    hull.spacing = std::max(0.12, std::sqrt(area / std::max(maxPoints, 100)));
    for (const Section& s : sections) {
        const double slant = std::hypot((s.b - s.a).Length(), s.rb - s.ra);
        const int rows = std::max(1, static_cast<int>(std::ceil(slant / hull.spacing)));
        for (int row = 0; row <= rows; ++row) {
            const double t = static_cast<double>(row) / rows;
            const double radius = s.ra + (s.rb - s.ra) * t;
            const Vec3d middle = s.a + (s.b - s.a) * t;
            const int around = std::max(1, static_cast<int>(std::ceil(2.0 * kPi * radius / hull.spacing)));
            for (int k = 0; k < around; ++k) {
                const double angle = 2.0 * kPi * (k + 0.5 * (row & 1)) / around;
                hull.points.push_back(middle + s.u * (radius * std::cos(angle)) + s.v * (radius * std::sin(angle)));
            }
        }
    }
    return hull;
}

}  // namespace

FlowHull MakeFlowHull(const VesselModel& model, int maxPoints)
{
    std::vector<Section> sections;
    for (int i = 0; i < model.PartCount(); ++i) {
        const CraftPart& part = model.GetCraft().parts[i];
        const PartDefinition& definition = model.Definition(i);
        AddSections(definition.profile, part.position, part.rotation, sections);
        if (part.shroudLength > 0.0) {
            if (const AttachNode* node = definition.FindNode(part.shroudNode)) {
                const double way = node->direction.z < 0.0 ? -1.0 : 1.0;
                const std::vector<ProfilePoint> shroud = {{node->position.z, part.shroudRadius}, {node->position.z + way * part.shroudLength, part.shroudTopRadius}};
                AddSections(shroud, part.position, part.rotation, sections);
            }
        }
    }
    return HullOf(sections, maxPoints);
}

FlowMap BuildFlowMap(const FlowHull& hull, const Vec3d& air)
{
    FlowMap map;
    const double speed = air.Length();
    if (hull.points.empty() || speed <= 0.0) {
        return map;
    }
    // The frame turns smoothly with the craft: its long axis seen across the flow, and end-on a fixed side of it.
    map.downstream = air / speed;
    const Vec3d lean = Vec3d(0.04, 0.02, 1.0);
    Vec3d across = lean - map.downstream * Dot(lean, map.downstream);
    if (across.Length() < 1e-3) {
        across = Vec3d(1.0, 0.0, 0.0) - map.downstream * map.downstream.x;
    }
    map.across = across / across.Length();
    map.other = Cross(map.across, map.downstream);

    const double inf = std::numeric_limits<double>::infinity();
    double loX = inf, hiX = -inf, loY = inf, hiY = -inf, loZ = inf, hiZ = -inf;
    for (const Vec3d& p : hull.points) {
        const double x = Dot(p, map.downstream), y = Dot(p, map.across), z = Dot(p, map.other);
        loX = std::min(loX, x), hiX = std::max(hiX, x);
        loY = std::min(loY, y), hiY = std::max(hiY, y);
        loZ = std::min(loZ, z), hiZ = std::max(hiZ, z);
    }
    const double midY = 0.5 * (loY + hiY), midZ = 0.5 * (loZ + hiZ);
    const double slim = std::max(0.25, 0.5 * std::min(hiY - loY, hiZ - loZ));
    const double margin = 0.6 * slim + 0.2;
    map.origin = map.downstream * loX + map.across * midY + map.other * midZ;
    map.length = hiX - loX;
    map.halfAcross = 0.5 * (hiY - loY) + margin;
    map.halfOther = 0.5 * (hiZ - loZ) + margin;
    const double stepY = 2.0 * map.halfAcross / N, stepZ = 2.0 * map.halfOther / N;

    // Where the skin is first and last met in each cell; a point covers the cells within its spacing.
    std::vector<double> front(N * N, inf), rear(N * N, -inf);
    const double spreadY = std::max(0.0, 0.5 * hull.spacing - 0.25 * stepY), spreadZ = std::max(0.0, 0.5 * hull.spacing - 0.25 * stepZ);
    for (const Vec3d& p : hull.points) {
        const double x = Dot(p, map.downstream) - loX;
        const double y = Dot(p, map.across) - midY, z = Dot(p, map.other) - midZ;
        map.reach = std::max(map.reach, std::hypot(y, z));
        const int y0 = std::clamp(static_cast<int>((y - spreadY + map.halfAcross) / stepY), 0, N - 1);
        const int y1 = std::clamp(static_cast<int>((y + spreadY + map.halfAcross) / stepY), 0, N - 1);
        const int z0 = std::clamp(static_cast<int>((z - spreadZ + map.halfOther) / stepZ), 0, N - 1);
        const int z1 = std::clamp(static_cast<int>((z + spreadZ + map.halfOther) / stepZ), 0, N - 1);
        for (int cz = z0; cz <= z1; ++cz) {
            for (int cy = y0; cy <= y1; ++cy) {
                double& f = front[cz * N + cy];
                double& r = rear[cz * N + cy];
                f = std::min(f, x);
                r = std::max(r, x);
            }
        }
    }
    std::vector<char> inside(N * N);
    for (int i = 0; i < N * N; ++i) {
        inside[i] = front[i] < inf;
    }
    // A cell at the outline may have caught only a point further along: it takes its neighbours' first and last.
    const std::vector<double> firstMet = front, lastMet = rear;
    for (int z = 0; z < N; ++z) {
        for (int y = 0; y < N; ++y) {
            const int i = z * N + y;
            for (int k = 0; inside[i] && k < 9; ++k) {
                const int cy = y + k % 3 - 1, cz = z + k / 3 - 1;
                if (cy >= 0 && cy < N && cz >= 0 && cz < N) {
                    front[i] = std::min(front[i], firstMet[cz * N + cy]);
                    rear[i] = std::max(rear[i], lastMet[cz * N + cy]);
                }
            }
        }
    }

    std::vector<double> out, in;
    std::vector<int> nearestIn, nearestOut;
    Nearest(inside, 1, stepY, stepZ, out, nearestIn);
    Nearest(inside, 0, stepY, stepZ, in, nearestOut);
    const double half = 0.25 * (stepY + stepZ);
    std::vector<double> edge(N * N), begins(N * N), ends(N * N), shock(N * N);
    for (int i = 0; i < N * N; ++i) {
        // Spreading the points over the cells has made the outline up to a spacing too large.
        edge[i] = (inside[i] ? half - in[i] : out[i] - half) + 0.5 * std::max(spreadY, spreadZ);
        map.thickness = std::max(map.thickness, -edge[i]);
        begins[i] = front[nearestIn[i]];
        ends[i] = rear[nearestIn[i]];
    }
    map.thickness = std::max(map.thickness, 0.15);

    // The shock wave wraps the craft: no further back anywhere than a cone from each place on its front allows.
    // It stands off a blunt front by about a seventh of its radius.
    const double standoff = 0.14 * map.thickness;
    for (int i = 0; i < N * N; ++i) {
        shock[i] = inside[i] ? begins[i] - standoff : inf;
    }
    constexpr double kSlope = 0.9;  // m back per m aside
    const double dy = kSlope * stepY, dz = kSlope * stepZ, dd = kSlope * std::hypot(stepY, stepZ);
    for (int pass = 0; pass < 2; ++pass) {
        auto reach = [&shock](int i, int j, double d) { shock[i] = std::min(shock[i], shock[j] + d); };
        for (int z = 0; z < N; ++z) {
            for (int y = 0; y < N; ++y) {
                const int i = z * N + y;
                if (y > 0) reach(i, i - 1, dy);
                if (z > 0) reach(i, i - N, dz);
                if (z > 0 && y > 0) reach(i, i - N - 1, dd);
                if (z > 0 && y < N - 1) reach(i, i - N + 1, dd);
            }
        }
        for (int z = N - 1; z >= 0; --z) {
            for (int y = N - 1; y >= 0; --y) {
                const int i = z * N + y;
                if (y < N - 1) reach(i, i + 1, dy);
                if (z < N - 1) reach(i, i + N, dz);
                if (z < N - 1 && y < N - 1) reach(i, i + N + 1, dd);
                if (z < N - 1 && y > 0) reach(i, i + N - 1, dd);
            }
        }
    }
    Blur(edge, 1);
    Blur(begins, 2);
    Blur(ends, 2);
    Blur(shock, 6);

    map.cells.resize(4 * N * N);
    for (int i = 0; i < N * N; ++i) {
        map.cells[4 * i + 0] = static_cast<float>(edge[i]);
        map.cells[4 * i + 1] = static_cast<float>(begins[i]);
        map.cells[4 * i + 2] = static_cast<float>(ends[i]);
        map.cells[4 * i + 3] = static_cast<float>(std::min(shock[i], begins[i] - 0.3 * standoff));
    }
    return map;
}

void FlowMap::At(double y, double z, double out[4]) const
{
    const double u = std::clamp((y / halfAcross * 0.5 + 0.5) * N - 0.5, 0.0, N - 1.0);
    const double v = std::clamp((z / halfOther * 0.5 + 0.5) * N - 0.5, 0.0, N - 1.0);
    const int y0 = std::min(static_cast<int>(u), N - 2), z0 = std::min(static_cast<int>(v), N - 2);
    const double fy = u - y0, fz = v - z0;
    for (int c = 0; c < 4; ++c) {
        auto cell = [&](int dy, int dz) { return static_cast<double>(cells[4 * ((z0 + dz) * N + y0 + dy) + c]); };
        out[c] = (cell(0, 0) * (1.0 - fy) + cell(1, 0) * fy) * (1.0 - fz) + (cell(0, 1) * (1.0 - fy) + cell(1, 1) * fy) * fz;
    }
}

}  // namespace vessel
