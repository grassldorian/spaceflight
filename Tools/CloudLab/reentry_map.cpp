// Packs a craft for the reentry glow's lab (reentry.py): the map the game would make of it (vessel::FlowMap) and the
// craft's own sections, as floats in the shape of a 64^3 RGBA8 noise volume.
//   reentry_map <craft.txt> <angle between its nose and its motion, deg> <out.raw>
#include "../../Source/VesselCore/Private/Vessel/FlowMap.cpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>

int main(int argc, char** argv) {
    using namespace vessel;
    if (argc < 4) {
        return 1;
    }
    // A craft: for each part its place (m), then how many points its profile has and these (z, radius).
    std::ifstream in(argv[1]);
    std::vector<Section> sections;
    double x, y, z;
    int count;
    while (in >> x >> y >> z >> count) {
        std::vector<ProfilePoint> profile(count);
        for (ProfilePoint& point : profile) {
            in >> point.z >> point.radius;
        }
        AddSections(profile, {x, y, z}, astro::Quatd(), sections);
    }
    const double angle = std::atof(argv[2]) * 3.14159265358979323846 / 180.0;
    const FlowHull hull = HullOf(sections, 9000);
    const auto before = std::chrono::steady_clock::now();
    FlowMap map;
    for (int i = 0; i < 20; ++i) {
        map = BuildFlowMap(hull, Vec3d(-std::sin(angle), 0.0, -std::cos(angle)));
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before).count() / 20;
    std::printf("%zu points, map %.2f ms; half %.2f x %.2f, length %.2f, thickness %.2f, reach %.2f m\n", hull.points.size(), ms, map.halfAcross,
                map.halfOther, map.length, map.thickness, map.reach);

    std::vector<float> data(64 * 64 * 64, 0.0f);
    auto put = [&data](int at, const Vec3d& v) {
        data[at] = static_cast<float>(v.x);
        data[at + 1] = static_cast<float>(v.y);
        data[at + 2] = static_cast<float>(v.z);
    };
    data[0] = static_cast<float>(map.halfAcross);
    data[1] = static_cast<float>(map.halfOther);
    data[2] = static_cast<float>(map.length);
    data[3] = static_cast<float>(map.thickness);
    data[4] = static_cast<float>(map.reach);
    put(5, map.downstream);
    put(8, map.across);
    put(11, map.other);
    put(14, map.origin);
    data[17] = static_cast<float>(FlowMap::kSize);
    std::copy(map.cells.begin(), map.cells.end(), data.begin() + 64);
    // For drawing the craft: how many sections, then both ends of each with their radii.
    int n = 0;
    for (const Section& section : sections) {
        const int at = 20001 + 8 * n++;
        put(at, section.a);
        data[at + 3] = static_cast<float>(section.ra);
        put(at + 4, section.b);
        data[at + 7] = static_cast<float>(section.rb);
    }
    data[20000] = static_cast<float>(n);
    std::ofstream(argv[3], std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size() * 4));
    return 0;
}
