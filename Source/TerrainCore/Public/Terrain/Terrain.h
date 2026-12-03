// TerrainCore: a body's surface height anywhere, from measured data plus detail.
//
// Height(direction) = height map (if any) + fractal detail + craters, then
// flattened around launch sites. Detail and craters continue below the data's
// resolution (about 1.8 km on the Moon, 6.5 km on Earth) down to metre scale;
// asking for a feature size drops what is finer, which prefilters coarse
// meshes. A body with an ocean has water wherever the height is below zero; its
// visible and solid surface there is sea level. A coast map, if given, decides where
// the sea begins: heights bend up from the shore on land and down on the sea's side.
#pragma once

#include "Terrain/CoastMap.h"
#include "Terrain/HeightMap.h"
#include "Terrain/Noise.h"
#include "Terrain/TerrainApi.h"

#include <memory>
#include <vector>

namespace terrain {

// A disc flattened to a fixed height (a launch site), blended out to blendRadius.
struct FlatSite {
    astro::Vec3d direction;  // unit, body-fixed
    double height = 0.0;     // m
    double radius = 1500.0;  // m, fully flat inside
    double blendRadius = 4000.0;
};

struct TerrainSettings {
    double radius = 1.0;  // reference radius, m
    bool hasOcean = false;
    FractalSettings detail;        // scaled by DetailScale(height) on bodies with oceans
    FractalSettings ridges;        // mountains: added where the data height is high
    double ridgeStartHeight = 1e9;  // m
    CraterSettings craters;
    FractalSettings coast;          // what roughens the coast map's smooth shoreline
    std::vector<FlatSite> flatSites;
    double finestFeature = 1.0;  // m: the smallest feature meshes and contact resolve
};

// Ready-made settings for the bodies that have terrain data.
TERRAINCORE_API TerrainSettings MoonTerrainSettings(double radius);
TERRAINCORE_API TerrainSettings EarthTerrainSettings(double radius);
TERRAINCORE_API TerrainSettings MarsTerrainSettings(double radius);
// A body with no height data: cratered (rocky) or smooth (gas giants), detail
// down to a size that suits how close anyone gets.
TERRAINCORE_API TerrainSettings GenericTerrainSettings(double radius, bool cratered);

class TerrainModel {
public:
    TERRAINCORE_API TerrainModel(TerrainSettings settings, std::shared_ptr<const HeightMap> heights,
        std::shared_ptr<const CoastMap> coast = nullptr);

    const TerrainSettings& Settings() const { return settings_; }
    double Radius() const { return settings_.radius; }
    bool HasOcean() const { return settings_.hasOcean; }
    bool HasData() const { return heights_ && !heights_->Empty(); }

    // Height above the reference radius (m, can be below sea level) at a unit
    // body-fixed direction. featureSize 0 means full detail.
    TERRAINCORE_API double Height(const astro::Vec3d& direction, double featureSize = 0.0) const;
    // The same, and roughly how far it is to the shoreline (m), positive on land: what meshes
    // draw the waterline from. Both agree on which side is sea.
    TERRAINCORE_API double HeightAndShore(const astro::Vec3d& direction, double featureSize, double& outShore) const;
    // The measured height alone (no detail), m.
    TERRAINCORE_API double DataHeight(const astro::Vec3d& direction) const;

    // The solid or liquid surface: sea level over water.
    TERRAINCORE_API double SurfaceHeight(const astro::Vec3d& direction, double featureSize = 0.0) const;
    TERRAINCORE_API bool IsWater(const astro::Vec3d& direction) const;

    // Outward surface normal, from heights a distance step (m) apart.
    TERRAINCORE_API astro::Vec3d Normal(const astro::Vec3d& direction, double step, double featureSize = 0.0) const;

    // Distance between height samples (m), 0 without data.
    double DataSpacing() const { return dataSpacing_; }

    // Bounds of SurfaceHeight over the whole body (m), including detail.
    double MinSurfaceHeight() const { return minSurface_; }
    double MaxSurfaceHeight() const { return maxSurface_; }

private:
    double ApplyFlatSites(const astro::Vec3d& direction, double height) const;
    double CoastDistance(const astro::Vec3d& direction, double featureSize) const;
    double ShoreDistance(const astro::Vec3d& direction, double coastDistance, double height) const;
    double HeightAndCoast(const astro::Vec3d& direction, double featureSize, double& outCoast) const;

    TerrainSettings settings_;
    std::shared_ptr<const HeightMap> heights_;
    std::shared_ptr<const CoastMap> coast_;
    double minSurface_ = 0.0;
    double maxSurface_ = 0.0;
    double dataSpacing_ = 0.0;
};

}  // namespace terrain
