#include "Vessel/PartDefinition.h"

#include "Astro/Constants.h"

#include <cmath>

namespace vessel {

std::vector<astro::Vec3d> EngineModule::NozzleAxes() const {
    std::vector<astro::Vec3d> axes{astro::Vec3d()};
    for (int i = 0; i < nozzleRing; ++i) {
        const double angle = 2.0 * astro::kPi * i / nozzleRing;
        axes.push_back({nozzleRingRadius * std::cos(angle), nozzleRingRadius * std::sin(angle), 0.0});
    }
    return axes;
}

double ProfileVolume(const std::vector<ProfilePoint>& profile) {
    double volume = 0.0;
    for (size_t i = 1; i < profile.size(); ++i) {
        const double h = profile[i].z - profile[i - 1].z;
        const double r1 = profile[i - 1].radius, r2 = profile[i].radius;
        volume += astro::kPi * h * (r1 * r1 + r1 * r2 + r2 * r2) / 3.0;
    }
    return volume;
}

astro::Vec3d ProfileCentroid(const std::vector<ProfilePoint>& profile) {
    double volume = 0.0;
    double moment = 0.0;
    for (size_t i = 1; i < profile.size(); ++i) {
        const double z1 = profile[i - 1].z;
        const double h = profile[i].z - z1;
        const double r1 = profile[i - 1].radius, r2 = profile[i].radius;
        const double sum = r1 * r1 + r1 * r2 + r2 * r2;
        if (h <= 0.0 || sum <= 0.0) {
            continue;
        }
        const double v = astro::kPi * h * sum / 3.0;
        // Centroid of a conical frustum measured from its r1 end.
        const double zc = z1 + h * (r1 * r1 + 2.0 * r1 * r2 + 3.0 * r2 * r2) / (4.0 * sum);
        volume += v;
        moment += v * zc;
    }
    if (volume <= 0.0) {
        return profile.empty() ? astro::Vec3d() : astro::Vec3d(0.0, 0.0, 0.5 * (profile.front().z + profile.back().z));
    }
    return {0.0, 0.0, moment / volume};
}

}  // namespace vessel
