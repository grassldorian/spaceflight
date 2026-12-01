#include "Terrain/Terrain.h"

#include <algorithm>
#include <cmath>

namespace terrain {

namespace {

double SmoothStep(double edge0, double edge1, double x) {
    const double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// Upper bound of a fractal's absolute value.
double FractalBound(const FractalSettings& s) {
    double sum = 0.0, amplitude = s.amplitude;
    for (int i = 0; i < s.octaves; ++i) {
        sum += amplitude;
        amplitude *= s.persistence;
    }
    return sum;
}

}  // namespace

TerrainSettings MoonTerrainSettings(double radius) {
    TerrainSettings s;
    s.radius = radius;
    // Rolling relief below the LOLA grid (~1.8 km): slopes of a few degrees at every scale.
    s.detail.wavelength = 4000.0;
    s.detail.amplitude = 45.0;
    s.detail.octaves = 12;
    s.detail.persistence = 0.5;
    s.detail.seed = 7;
    // Craters from 1.2 km radius (just under what the data shows) down to 3 m.
    s.craters.maxRadius = 1200.0;
    s.craters.minRadius = 3.0;
    s.craters.probability = 0.35;
    s.craters.seed = 3;
    s.finestFeature = 1.0;
    return s;
}

TerrainSettings EarthTerrainSettings(double radius) {
    TerrainSettings s;
    s.radius = radius;
    s.hasOcean = true;
    s.detail.wavelength = 9000.0;
    s.detail.amplitude = 30.0;
    s.detail.octaves = 12;
    s.detail.persistence = 0.5;
    s.detail.seed = 11;
    s.ridges.wavelength = 12000.0;
    s.ridges.amplitude = 220.0;
    s.ridges.octaves = 8;
    s.ridges.persistence = 0.5;
    s.ridges.seed = 13;
    s.ridgeStartHeight = 800.0;
    s.finestFeature = 1.0;
    return s;
}

TerrainSettings MarsTerrainSettings(double radius) {
    TerrainSettings s;
    s.radius = radius;
    // MOLA is about 3.5 km between samples here: rolling relief and fewer, softer
    // craters than the Moon's (wind and dust fill the small ones).
    s.detail.wavelength = 7000.0;
    s.detail.amplitude = 70.0;
    s.detail.octaves = 12;
    s.detail.persistence = 0.5;
    s.detail.seed = 17;
    s.craters.maxRadius = 1500.0;
    s.craters.minRadius = 4.0;
    s.craters.probability = 0.2;
    s.craters.depthRatio = 0.3;
    s.craters.seed = 19;
    s.finestFeature = 1.0;
    return s;
}

TerrainSettings GenericTerrainSettings(double radius, bool cratered) {
    TerrainSettings s;
    s.radius = radius;
    if (cratered) {
        s = MoonTerrainSettings(radius);
        s.craters.maxRadius = 0.02 * radius;  // big craters stand in for missing data
        s.detail.wavelength = 0.01 * radius;
        s.detail.amplitude = 0.0006 * radius;
        s.finestFeature = 2.0;
    } else {
        s.finestFeature = std::max(50.0, radius / 4000.0);
    }
    return s;
}

TerrainModel::TerrainModel(TerrainSettings settings, std::shared_ptr<const HeightMap> heights)
    : settings_(std::move(settings)), heights_(std::move(heights)) {
    const double dataMin = HasData() ? heights_->MinHeight() : 0.0;
    const double dataMax = HasData() ? heights_->MaxHeight() : 0.0;
    const double detail = FractalBound(settings_.detail) * (settings_.hasOcean ? 2.0 : 1.0);
    const double ridges = FractalBound(settings_.ridges) * 2.0;
    const double crater = settings_.craters.maxRadius * settings_.craters.depthRatio * 1.3 * 2.0;
    dataSpacing_ = HasData() ? 1.57079632679489661923 * settings_.radius / (heights_->Resolution() - 1) : 0.0;
    minSurface_ = dataMin - detail - crater;
    maxSurface_ = dataMax + detail + ridges + crater;
    for (const FlatSite& site : settings_.flatSites) {
        minSurface_ = std::min(minSurface_, site.height);
        maxSurface_ = std::max(maxSurface_, site.height);
    }
    if (settings_.hasOcean) {
        minSurface_ = std::max(minSurface_, 0.0);
    }
}

double TerrainModel::DataHeight(const astro::Vec3d& direction) const {
    return HasData() ? heights_->Sample(direction) : 0.0;
}

double TerrainModel::Height(const astro::Vec3d& direction, double featureSize) const {
    double height = DataHeight(direction);
    const astro::Vec3d position = direction * settings_.radius;
    if (settings_.detail.amplitude > 0.0) {
        double scale = 1.0;
        if (settings_.hasOcean) {
            // Flat coastal plains and sea floor; rougher inland and up high.
            scale = SmoothStep(0.0, 60.0, height) * (1.0 + height / 1500.0);
        }
        if (scale > 0.0) {
            height += FractalNoise(position, settings_.detail, featureSize) * scale;
        }
    }
    if (settings_.ridges.amplitude > 0.0 && height > settings_.ridgeStartHeight) {
        const double mountain = SmoothStep(settings_.ridgeStartHeight, settings_.ridgeStartHeight + 1500.0, height);
        height += (RidgeNoise(position, settings_.ridges, featureSize) - 0.5 * settings_.ridges.amplitude) * mountain;
    }
    if (settings_.craters.maxRadius > 0.0) {
        height += CraterHeight(position, settings_.radius, settings_.craters, featureSize);
    }
    return ApplyFlatSites(direction, height);
}

double TerrainModel::ApplyFlatSites(const astro::Vec3d& direction, double height) const {
    for (const FlatSite& site : settings_.flatSites) {
        const double distance = astro::Distance(direction, site.direction) * settings_.radius;
        if (distance < site.blendRadius) {
            const double weight = 1.0 - SmoothStep(site.radius, site.blendRadius, distance);
            height += (site.height - height) * weight;
        }
    }
    return height;
}

double TerrainModel::SurfaceHeight(const astro::Vec3d& direction, double featureSize) const {
    const double height = Height(direction, featureSize);
    return settings_.hasOcean ? std::max(height, 0.0) : height;
}

bool TerrainModel::IsWater(const astro::Vec3d& direction) const {
    return settings_.hasOcean && Height(direction, 1e9) < 0.0;
}

astro::Vec3d TerrainModel::Normal(const astro::Vec3d& direction, double step, double featureSize) const {
    // Two tangents, then central differences of the surface along them.
    const astro::Vec3d helper = std::fabs(direction.z) < 0.9 ? astro::Vec3d(0, 0, 1) : astro::Vec3d(1, 0, 0);
    const astro::Vec3d east = astro::Cross(helper, direction).Normalized();
    const astro::Vec3d north = astro::Cross(direction, east);
    const double angle = step / settings_.radius;
    auto point = [&](const astro::Vec3d& offset) {
        const astro::Vec3d d = (direction + offset * angle).Normalized();
        return d * (settings_.radius + SurfaceHeight(d, featureSize));
    };
    const astro::Vec3d dEast = point(east) - point(-east);
    const astro::Vec3d dNorth = point(north) - point(-north);
    astro::Vec3d normal = astro::Cross(dEast, dNorth).Normalized();
    return astro::Dot(normal, direction) < 0.0 ? -normal : normal;
}

}  // namespace terrain
