#include "Astro/Trajectory.h"

#include "Astro/Constants.h"
#include "Astro/Kepler.h"
#include "Astro/Soi.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace astro {

ManeuverAxes ManeuverFrame(const StateVector& state) {
    ManeuverAxes axes;
    axes.prograde = state.velocity.Normalized();
    Vec3d normal = Cross(state.position, state.velocity);
    if (normal.LengthSquared() <= 0.0) {
        // Purely radial motion: any normal perpendicular to the velocity will do.
        normal = Cross(axes.prograde, std::fabs(axes.prograde.z) < 0.9 ? Vec3d{0.0, 0.0, 1.0} : Vec3d{1.0, 0.0, 0.0});
    }
    axes.normal = normal.Normalized();
    axes.radial = Cross(axes.prograde, axes.normal);
    return axes;
}

Vec3d NodeToInertial(const StateVector& state, const Vec3d& nodeDeltaV) {
    const ManeuverAxes axes = ManeuverFrame(state);
    return axes.prograde * nodeDeltaV.x + axes.normal * nodeDeltaV.y + axes.radial * nodeDeltaV.z;
}

Vec3d InertialToNode(const StateVector& state, const Vec3d& inertialDeltaV) {
    const ManeuverAxes axes = ManeuverFrame(state);
    return {Dot(inertialDeltaV, axes.prograde), Dot(inertialDeltaV, axes.normal), Dot(inertialDeltaV, axes.radial)};
}

std::vector<BodyId> ChildBodies(BodyId parent) {
    std::vector<BodyId> children;
    for (int index = 0; index < kBodyCount; ++index) {
        const BodyId candidate = static_cast<BodyId>(index);
        if (candidate != parent && GetBody(candidate).parent == parent) {
            children.push_back(candidate);
        }
    }
    return children;
}

std::optional<double> NextPeriapsisTime(const Orbit& orbit, double afterTime) {
    return orbit.NextTimeAtTrueAnomaly(0.0, afterTime);
}

std::optional<double> NextApoapsisTime(const Orbit& orbit, double afterTime) {
    if (!orbit.IsElliptic()) {
        return std::nullopt;
    }
    return orbit.NextTimeAtTrueAnomaly(kPi, afterTime);
}

namespace {

// Time the orbit next comes down to radius r (inbound), if it does.
std::optional<double> NextInboundTimeAtRadius(const Orbit& orbit, double radius, double afterTime) {
    if (orbit.PeriapsisRadius() >= radius) {
        return std::nullopt;
    }
    if (orbit.eccentricity <= 0.0) {
        return afterTime;  // circular below the radius: already there
    }
    const double cosNu = (orbit.SemiLatusRectum() / radius - 1.0) / orbit.eccentricity;
    const double inbound = -std::acos(std::clamp(cosNu, -1.0, 1.0));
    return orbit.NextTimeAtTrueAnomaly(inbound, afterTime);
}

StateVector Offset(const StateVector& state, const StateVector& offset, double sign) {
    return {state.position + offset.position * sign, state.velocity + offset.velocity * sign};
}

}  // namespace

std::vector<TrajectoryPatch> PredictTrajectory(BodyId body, const Orbit& orbit, double startTime,
                                               const std::vector<ManeuverNode>& nodes, const TrajectorySettings& settings) {
    // Indices of the nodes still to come, in time order.
    std::vector<int> pending;
    for (int index = 0; index < static_cast<int>(nodes.size()); ++index) {
        if (nodes[index].ut >= startTime) {
            pending.push_back(index);
        }
    }
    std::sort(pending.begin(), pending.end(), [&](int a, int b) { return nodes[a].ut < nodes[b].ut; });
    size_t nextNode = 0;

    std::vector<TrajectoryPatch> patches;
    BodyId currentBody = body;
    Orbit current = orbit;
    double t0 = startTime;
    BodyId lastExited = BodyId::Sun;
    double lastExitTime = -std::numeric_limits<double>::infinity();
    const double horizonEnd = startTime + settings.horizon;

    for (int patchIndex = 0; patchIndex < settings.maxPatches && t0 < horizonEnd; ++patchIndex) {
        const BodyInfo& info = GetBody(currentBody);
        TrajectoryPatch patch;
        patch.body = currentBody;
        patch.orbit = current;
        patch.startTime = t0;
        patch.nextBody = currentBody;

        double eventTime = horizonEnd;
        if (current.IsElliptic()) {
            eventTime = std::min(eventTime, t0 + settings.lookaheadOrbits * current.Period());
        }
        // Always reach the next planned node, however many revolutions away it is.
        if (nextNode < pending.size() && nodes[pending[nextNode]].ut <= horizonEnd) {
            eventTime = std::max(eventTime, nodes[pending[nextNode]].ut);
        }
        PatchEnd end = PatchEnd::Horizon;
        BodyId nextBody = currentBody;

        if (nextNode < pending.size() && nodes[pending[nextNode]].ut <= eventTime) {
            eventTime = nodes[pending[nextNode]].ut;
            end = PatchEnd::Maneuver;
        }
        if (current.PositionAt(t0).Length() < info.meanRadius) {
            eventTime = t0;
            end = PatchEnd::Impact;
        } else if (const std::optional<double> impact = NextInboundTimeAtRadius(current, info.meanRadius, t0);
                   impact && *impact < eventTime) {
            eventTime = *impact;
            end = PatchEnd::Impact;
        }
        if (currentBody != BodyId::Sun && end != PatchEnd::Impact) {
            if (const std::optional<double> exit = FindSoiExitTime(current, BodySoiRadius(currentBody), t0);
                exit && *exit < eventTime) {
                eventTime = *exit;
                end = PatchEnd::SoiExit;
                nextBody = info.parent;
            }
        }
        for (const BodyId child : ChildBodies(currentBody)) {
            // Don't re-enter the SOI just left (the vessel sits on its boundary).
            const double searchStart = (child == lastExited && t0 - lastExitTime < 1.0) ? t0 + 1.0 : t0;
            if (searchStart >= eventTime) {
                continue;
            }
            if (const std::optional<double> entry = FindBodySoiEntryTime(current, child, searchStart, eventTime);
                entry && *entry < eventTime) {
                eventTime = *entry;
                end = PatchEnd::SoiEntry;
                nextBody = child;
            }
        }

        patch.endTime = eventTime;
        patch.end = end;
        patch.nextBody = nextBody;
        if (end == PatchEnd::Maneuver) {
            patch.maneuverIndex = pending[nextNode];
        }
        patches.push_back(patch);

        if (end == PatchEnd::Horizon || end == PatchEnd::Impact) {
            break;
        }

        StateVector state = current.StateAt(eventTime);
        switch (end) {
        case PatchEnd::Maneuver:
            state.velocity += NodeToInertial(state, nodes[pending[nextNode]].deltaV);
            ++nextNode;
            break;
        case PatchEnd::SoiExit:
            state = Offset(state, BodyStateRelativeToParent(currentBody, eventTime), 1.0);
            lastExited = currentBody;
            lastExitTime = eventTime;
            break;
        case PatchEnd::SoiEntry:
            state = Offset(state, BodyStateRelativeToParent(nextBody, eventTime), -1.0);
            break;
        default:
            break;
        }
        currentBody = nextBody;
        current = Orbit::FromStateVector(state, GetBody(currentBody).mu, eventTime);
        t0 = eventTime;
    }
    return patches;
}

std::optional<TrajectoryState> StateOnTrajectory(const std::vector<TrajectoryPatch>& patches, double t) {
    for (int index = 0; index < static_cast<int>(patches.size()); ++index) {
        const TrajectoryPatch& patch = patches[index];
        if (t >= patch.startTime && t <= patch.endTime) {
            return TrajectoryState{patch.body, patch.orbit.StateAt(t), index};
        }
    }
    return std::nullopt;
}

std::optional<Encounter> FindEncounter(const std::vector<TrajectoryPatch>& patches, BodyId target) {
    for (int index = 1; index < static_cast<int>(patches.size()); ++index) {
        const TrajectoryPatch& patch = patches[index];
        if (patch.body != target || patches[index - 1].end != PatchEnd::SoiEntry) {
            continue;
        }
        Encounter encounter;
        encounter.body = target;
        encounter.patchIndex = index;
        encounter.entryTime = patch.startTime;
        encounter.periapsisRadius = patch.orbit.PeriapsisRadius();
        encounter.periapsisAltitude = encounter.periapsisRadius - GetBody(target).meanRadius;
        const std::optional<double> periapsis = NextPeriapsisTime(patch.orbit, patch.startTime);
        encounter.periapsisTime = periapsis ? *periapsis : patch.startTime;
        return encounter;
    }
    return std::nullopt;
}

Approach FindClosestApproach(const Orbit& vessel, BodyId body, double startTime, double endTime) {
    auto distance = [&](double t) {
        return Distance(vessel.PositionAt(t), BodyStateRelativeToParent(body, t).position);
    };
    Approach best{startTime, distance(startTime)};
    if (endTime <= startTime) {
        return best;
    }
    // Coarse scan, then golden-section refinement around the best sample.
    constexpr int kSamples = 400;
    const double step = (endTime - startTime) / kSamples;
    for (int index = 1; index <= kSamples; ++index) {
        const double t = startTime + step * index;
        const double d = distance(t);
        if (d < best.distance) {
            best = {t, d};
        }
    }
    double lo = std::max(startTime, best.time - step);
    double hi = std::min(endTime, best.time + step);
    constexpr double kInvPhi = 0.6180339887498949;
    double a = hi - kInvPhi * (hi - lo);
    double b = lo + kInvPhi * (hi - lo);
    double fa = distance(a);
    double fb = distance(b);
    for (int iteration = 0; iteration < 60 && hi - lo > 0.01; ++iteration) {
        if (fa < fb) {
            hi = b;
            b = a;
            fb = fa;
            a = hi - kInvPhi * (hi - lo);
            fa = distance(a);
        } else {
            lo = a;
            a = b;
            fa = fb;
            b = lo + kInvPhi * (hi - lo);
            fb = distance(b);
        }
    }
    const double t = 0.5 * (lo + hi);
    const double d = distance(t);
    if (d < best.distance) {
        best = {t, d};
    }
    return best;
}

}  // namespace astro
