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
    // Rolling relief below the LOLA grid (355 m here): slopes of a few degrees at every scale.
    s.detail.wavelength = 800.0;
    s.detail.amplitude = 11.0;
    s.detail.octaves = 10;
    s.detail.persistence = 0.5;
    s.detail.seed = 7;
    // Craters from 240 m radius (just under what the data shows) down to 3 m.
    s.craters.maxRadius = 240.0;
    s.craters.minRadius = 3.0;
    s.craters.probability = 0.35;
    s.craters.seed = 3;
    s.finestFeature = 1.0;
    return s;
}

TerrainSettings EarthTerrainSettings(double radius) {
    // The home planet (Tools/PlanetGen): its data are about 245 m apart and carve the valleys,
    // coasts and lakes already; the detail starts below that.
    TerrainSettings s;
    s.radius = radius;
    s.hasOcean = true;
    // Gentle swells of a few metres to a few tens over the plains, more inland and up high.
    s.detail.wavelength = 2500.0;
    s.detail.amplitude = 12.0;
    s.detail.octaves = 11;
    s.detail.persistence = 0.5;
    s.detail.seed = 11;
    // Gullies and spurs down every slope the data has, sharp crests between them: up to about
    // 200 m in high mountains, tens of metres on hills, nothing on plains and valley floors.
    // Gridded, so that the shader draws the octaves too fine for a chunk (2048 m down to 16 m): beyond a
    // few hundred metres the vertices are too far apart for gullies, and the slopes looked smooth.
    s.erosion.wavelength = 2048.0;
    // Slopes of up to 8 a / wavelength per octave: about 0.33 for the first, each next 0.88 times that.
    s.erosion.amplitude = 85.0;
    s.erosion.octaves = 8;
    s.erosion.persistence = 0.44;
    s.erosion.sharpness = 0.35;
    s.erosion.gridded = true;
    s.erosion.steer = 1.0;
    s.erosion.seed = 13;
    s.erosionSlope = 0.35;
    s.erosionHeight = 1500.0;
    s.erosionSlopeStep = 1.5;
    // Dune seas where planetgen left loose sand: up to about 70 m high, 900 m apart.
    s.dunes.height = 45.0;
    s.dunes.spacing = 900.0;
    s.dunes.seed = 19;
    s.coast.wavelength = 1600.0;
    s.coast.amplitude = 140.0;
    s.coast.octaves = 9;
    s.coast.persistence = 0.5;
    s.coast.seed = 17;
    s.easeCoast = false;
    s.finestFeature = 1.0;
    return s;
}

TerrainSettings MarsTerrainSettings(double radius) {
    TerrainSettings s;
    s.radius = radius;
    // MOLA is about 700 m between samples here: rolling relief and fewer, softer
    // craters than the Moon's (wind and dust fill the small ones).
    s.detail.wavelength = 1400.0;
    s.detail.amplitude = 17.0;
    s.detail.octaves = 10;
    s.detail.persistence = 0.5;
    s.detail.seed = 17;
    s.craters.maxRadius = 300.0;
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

TerrainModel::TerrainModel(TerrainSettings settings, std::shared_ptr<const HeightMap> heights, std::shared_ptr<const CoastMap> coast,
    std::shared_ptr<const SurfaceMap> surface)
    : settings_(std::move(settings)), heights_(std::move(heights)) {
    if (coast && !coast->Empty()) {
        coast_ = std::move(coast);
    }
    if (surface && !surface->Empty()) {
        surface_ = std::move(surface);
    }
    const double dataMin = HasData() ? heights_->MinHeight() : 0.0;
    const double dataMax = HasData() ? heights_->MaxHeight() : 0.0;
    const double detail = FractalBound(settings_.detail) * (settings_.hasOcean ? 2.0 : 1.0);
    const double ridges = FractalBound(settings_.ridges) * 2.0;
    double erosion = 0.0;
    for (int octave = 0; octave < settings_.erosion.octaves; ++octave) {
        erosion += settings_.erosion.amplitude * std::pow(settings_.erosion.persistence, octave);
    }
    erosion *= 1.25;  // the strength's largest value
    const double crater = settings_.craters.maxRadius * settings_.craters.depthRatio * 1.3 * 2.0;
    const double dunes = surface_ ? settings_.dunes.height * 1.6 : 0.0;
    dataSpacing_ = HasData() ? 1.57079632679489661923 * settings_.radius / (heights_->Resolution() - 1) : 0.0;
    minSurface_ = dataMin - detail - crater - erosion;
    maxSurface_ = dataMax + detail + ridges + crater + erosion + dunes;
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

double TerrainModel::CoastDistance(const astro::Vec3d& direction, double featureSize, double& outLevel) const {
    // The roughness (at most ~800 m) only shows at the shore: it fades out 2 to 4 km away, where
    // it could no longer move the line, and costs nothing beyond.
    const double distance = coast_->Sample(direction, &outLevel);
    const double weight = 1.0 - SmoothStep(2000.0, 4000.0, std::fabs(distance));
    if (weight <= 0.0 || settings_.coast.amplitude <= 0.0) {
        return distance;
    }
    return distance + weight * FractalNoise(direction * settings_.radius, settings_.coast, featureSize);
}

double TerrainModel::Height(const astro::Vec3d& direction, double featureSize) const {
    double coast = 0.0, level = 0.0;
    return HeightAndCoast(direction, featureSize, coast, level);
}

double TerrainModel::HeightAndShore(const astro::Vec3d& direction, double featureSize, double& outShore, double* outLevel,
                                    GullyDetail* outGullies) const {
    double coast = 0.0, level = 0.0;
    const double height = HeightAndCoast(direction, featureSize, coast, level, outGullies);
    outShore = ShoreDistance(direction, coast, height - level);
    if (outLevel) {
        *outLevel = level;
    }
    return height;
}

double TerrainModel::HeightAndCoast(const astro::Vec3d& direction, double featureSize, double& outCoast, double& outLevel,
                                    GullyDetail* outGullies) const {
    outLevel = 0.0;
    if (outGullies) {
        *outGullies = GullyDetail();
    }
    double height = DataHeight(direction);
    const astro::Vec3d position = direction * settings_.radius;
    const double sand = surface_ && settings_.dunes.height > 0.0 ? surface_->Sample(direction).sand : 0.0;
    if (settings_.detail.amplitude > 0.0) {
        double scale = 1.0;
        if (settings_.hasOcean) {
            // Flat coastal plains and sea floor; rougher inland and up high, where gullies take over.
            scale = SmoothStep(0.0, 60.0, height) * std::min(1.0 + height / 1500.0, 1.6);
        }
        scale *= 1.0 - 0.6 * std::min(1.5 * sand, 1.0);  // between dunes the sand lies smooth
        if (scale > 0.0) {
            height += FractalNoise(position, settings_.detail, featureSize) * scale;
        }
    }
    if (settings_.erosion.amplitude > 0.0 && HasData() && height > 0.0) {
        // Gullies where the data slopes, strongest high up: none on plains, valley floors and the sea floor.
        const astro::Vec3d slope = DataSlope(direction);
        const double strength = SmoothStep(0.03, settings_.erosionSlope, slope.Length()) *
                                std::clamp(0.15 + height / settings_.erosionHeight, 0.15, 1.25);
        if (strength > 0.0) {
            ErosionState state;
            height += strength * ErosionNoise(position, direction, slope, settings_.erosion, featureSize, &state);
            if (outGullies) {
                outGullies->along = state.along;
                outGullies->strength = strength;
            }
        }
    }
    if (sand > settings_.dunes.minSand) {
        // Dunes on loose sand (the coast map below still keeps them out of the water).
        height += DuneHeight(direction, settings_.radius, sand, settings_.dunes, featureSize);
    }
    if (settings_.ridges.amplitude > 0.0 && height > settings_.ridgeStartHeight) {
        const double mountain = SmoothStep(settings_.ridgeStartHeight, settings_.ridgeStartHeight + 1500.0, height);
        height += (RidgeNoise(position, settings_.ridges, featureSize) - 0.5 * settings_.ridges.amplitude) * mountain;
    }
    if (settings_.craters.maxRadius > 0.0) {
        height += CraterHeight(position, settings_.radius, settings_.craters, featureSize);
    }
    if (coast_) {
        const double shore = CoastDistance(direction, featureSize, outLevel);
        outCoast = shore;
        double above = height - outLevel;
        if (shore > 0.0) {
            // Land: above the water, and (with coarse data) low by the shore whatever the data says.
            if (settings_.easeCoast) {
                const double slope = 0.6 * shore;
                const double eased = above > 0.0 ? above * slope / (slope + above) : above;
                above = eased + (above - eased) * SmoothStep(4000.0, 12000.0, shore);
            }
            // Kept above the water along the shore only (a few hundred metres): further off, land may lie
            // below a lake on a plateau or past its outlet, and nothing must lift it to the lake's level.
            const double lifted = std::max(above, 0.2 + std::min(0.01 * shore, 5.0));
            above += (lifted - above) * (1.0 - SmoothStep(150.0, 600.0, shore));
        } else {
            above = std::min(above, -0.2 + std::max(0.01 * shore, -5.0));
        }
        height = outLevel + above;
    }
    return ApplyFlatSites(direction, height);
}

astro::Vec3d TerrainModel::DataSlope(const astro::Vec3d& direction) const {
    const astro::Vec3d helper = std::fabs(direction.z) < 0.9 ? astro::Vec3d(0, 0, 1) : astro::Vec3d(1, 0, 0);
    const astro::Vec3d east = astro::Cross(helper, direction).Normalized();
    const astro::Vec3d north = astro::Cross(direction, east);
    const double step = settings_.erosionSlopeStep * dataSpacing_;
    const double angle = step / settings_.radius;
    auto at = [&](const astro::Vec3d& offset) { return DataHeight((direction + offset * angle).Normalized()); };
    return east * ((at(east) - at(-east)) / (2.0 * step)) + north * ((at(north) - at(-north)) / (2.0 * step));
}

double TerrainModel::ShoreDistance(const astro::Vec3d& direction, double coastDistance, double height) const {
    if (!coast_) {
        return height >= 0.0 ? std::max(height * 50.0, 1.0) : height * 50.0;  // as if the shore rose 1 in 50
    }
    double shore = coastDistance;
    for (const FlatSite& site : settings_.flatSites) {
        const double distance = site.Distance(direction, settings_.radius);
        if (distance < site.blendRadius && site.height >= 0.0) {
            shore = std::max(shore, 0.5 * (site.radius + site.blendRadius) - distance);  // a launch site is land
        }
    }
    return shore;
}

double TerrainModel::ApplyFlatSites(const astro::Vec3d& direction, double height) const {
    for (const FlatSite& site : settings_.flatSites) {
        const double distance = site.Distance(direction, settings_.radius);
        if (distance < site.blendRadius) {
            const double weight = 1.0 - SmoothStep(site.radius, site.blendRadius, distance);
            height += (site.height - height) * weight;
        }
    }
    return height;
}

double TerrainModel::SurfaceHeight(const astro::Vec3d& direction, double featureSize) const {
    double coast = 0.0, level = 0.0;
    const double height = HeightAndCoast(direction, featureSize, coast, level);
    return settings_.hasOcean ? std::max(height, level) : height;
}

bool TerrainModel::IsWater(const astro::Vec3d& direction) const {
    if (!settings_.hasOcean) {
        return false;
    }
    // With a coast map the shoreline has fine detail of its own.
    double coast = 0.0, level = 0.0;
    return HeightAndCoast(direction, coast_ ? 0.0 : 1e9, coast, level) < level;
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
