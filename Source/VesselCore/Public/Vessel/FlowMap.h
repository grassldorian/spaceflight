// The craft as the air meets it: a small map across the flow that says, for every place, how far
// in or out of the craft's outline it is, where the craft begins and ends along the flow there, and
// where the shock wave ahead of it stands. The reentry glow is drawn round it (Shaders/Public/Reentry.ush).
#pragma once

#include "Vessel/VesselApi.h"

#include "Astro/Vec3d.h"

#include <vector>

namespace vessel {

class VesselModel;

// Points on the craft's skin, craft space (m), evenly spread.
struct FlowHull {
    std::vector<astro::Vec3d> points;
    double spacing = 0.2;  // m between them
};

// From the parts' profiles and the interstages; at most about maxPoints.
VESSELCORE_API FlowHull MakeFlowHull(const VesselModel& model, int maxPoints = 9000);

struct FlowMap {
    static constexpr int kSize = 48;  // cells each way

    // The map's frame, craft space: downstream (the way the air goes), across, and other = across x downstream.
    // In Unreal's mirrored axes downstream, across, other are X, Y, Z.
    astro::Vec3d downstream, across, other;
    astro::Vec3d origin;        // the middle of the craft across the flow, at its foremost point
    double halfAcross = 0.0;    // m from the middle to the map's edge, along `across`
    double halfOther = 0.0;
    double length = 0.0;        // m from the craft's foremost to its rearmost point
    double thickness = 0.0;     // m, the radius of the largest disc that fits into the outline
    double reach = 0.0;         // m from the middle to the furthest point of the outline
    // Four values a cell, `across` running fastest: the distance from the outline (m, positive outside);
    // where the craft begins and where it ends along the flow (m from the origin; outside: as at the
    // nearest place inside); where the shock wave stands (m from the origin, negative: ahead of it).
    std::vector<float> cells;

    bool IsValid() const { return !cells.empty(); }
    // Interpolated, at a place across the flow (m from the middle); outside the map as at its edge.
    VESSELCORE_API void At(double y, double z, double out[4]) const;
};

// air: the way the air goes past the craft, craft space (any length).
VESSELCORE_API FlowMap BuildFlowMap(const FlowHull& hull, const astro::Vec3d& air);

}  // namespace vessel
