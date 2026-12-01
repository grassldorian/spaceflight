#include "Terrain/CubeSphere.h"

#include <cmath>

namespace terrain {

namespace {

constexpr double kQuarterPi = 0.78539816339744830962;

const FaceAxes kFaces[kFaceCount] = {
    {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},
    {{-1, 0, 0}, {0, -1, 0}, {0, 0, 1}},
    {{0, 1, 0}, {-1, 0, 0}, {0, 0, 1}},
    {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
    {{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}},
    {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},
};

}  // namespace

const FaceAxes& Face(int face) { return kFaces[face]; }

astro::Vec3d FaceToDirection(int face, double u, double v) {
    const FaceAxes& f = kFaces[face];
    return (f.normal + f.axisU * std::tan(kQuarterPi * u) + f.axisV * std::tan(kQuarterPi * v)).Normalized();
}

FacePoint DirectionToFace(const astro::Vec3d& d) {
    const double ax = std::fabs(d.x), ay = std::fabs(d.y), az = std::fabs(d.z);
    FacePoint p;
    if (ax >= ay && ax >= az) {
        p.face = d.x >= 0.0 ? 0 : 1;
    } else if (ay >= az) {
        p.face = d.y >= 0.0 ? 2 : 3;
    } else {
        p.face = d.z >= 0.0 ? 4 : 5;
    }
    const FaceAxes& f = kFaces[p.face];
    const double along = astro::Dot(d, f.normal);
    p.u = std::atan(astro::Dot(d, f.axisU) / along) / kQuarterPi;
    p.v = std::atan(astro::Dot(d, f.axisV) / along) / kQuarterPi;
    return p;
}

}  // namespace terrain
