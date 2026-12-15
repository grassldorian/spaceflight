// AstroCore: the reference frame that the Unreal world is expressed in.
//
// The game never puts the Solar System into Unreal world space. Instead the
// Unreal world is a small local frame around the active vessel, and this class
// maps between that frame and body-centred inertial (BCI) coordinates.
//
// Two kinds of frame:
//  - Rotating: axes turn with the body (IAU rotation), so the ground and the
//    launch pad stand still. The origin is fixed in body-fixed coordinates,
//    optionally drifting at a constant body-fixed velocity (velocity
//    re-centring, called Krakensbane in KSP). Objects need gravity plus
//    centrifugal and Coriolis acceleration.
//  - FreeFall: axes are inertial and the origin follows an exact Kepler orbit
//    around the body. Objects only need the tidal difference between gravity
//    at their position and at the origin, so a coasting vessel at the origin
//    feels zero acceleration and never drifts off its analytic orbit, however
//    coarse the physics step.
//
// "Frame-local" vectors use frame axes with AstroCore handedness and metres;
// convert to Unreal space with PlanetSim::ToUnreal at the boundary.
#pragma once

#include "Astro/AstroApi.h"

#include "Astro/Orbit.h"
#include "Astro/SolarSystem.h"
#include "Astro/Vec3d.h"

namespace astro {

enum class FrameMode : int {
    Rotating = 0,
    FreeFall = 1,
};

// Position (m) and velocity (m/s) in frame axes, relative to the frame origin.
struct FrameState {
    Vec3d position;
    Vec3d velocity;
};

class ReferenceFrame {
public:
    ReferenceFrame() = default;

    // Rotating frame with its origin at a body-fixed point and the given axes
    // (columns = frame axes expressed in body-fixed coordinates).
    ASTROCORE_API static ReferenceFrame MakeRotating(BodyId body, const Vec3d& originBodyFixed, const Mat3d& axesInBodyFixed, double ut);

    // Free-fall frame whose origin passes through the given BCI state at time ut
    // and then follows the Kepler orbit through it. Axes are fixed in BCI.
    ASTROCORE_API static ReferenceFrame MakeFreeFall(BodyId body, const StateVector& originBci, const Mat3d& axesInBci, double ut);

    BodyId Body() const { return body_; }
    FrameMode Mode() const { return mode_; }

    // Frame axes expressed in BCI axes (columns) at time ut.
    ASTROCORE_API Mat3d Axes(double ut) const;
    // Angular velocity of the frame axes, BCI, rad/s (zero for free fall).
    ASTROCORE_API Vec3d AxesAngularVelocity() const;
    // BCI position of the origin and its rate of change.
    ASTROCORE_API StateVector Origin(double ut) const;

    ASTROCORE_API StateVector ToBci(const FrameState& local, double ut) const;
    ASTROCORE_API FrameState FromBci(const StateVector& bci, double ut) const;

    // Acceleration (frame axes) a free body at `local` needs so that its motion in
    // this frame is exact two-body motion around the frame body: gravity minus the
    // frame's own acceleration, plus centrifugal and Coriolis terms when rotating.
    ASTROCORE_API Vec3d Acceleration(const FrameState& local, double ut) const;

    // Same body, mode and axes; the origin moves to `newOrigin` (frame-local) and
    // takes on its velocity. Shift every object by -newOrigin to keep it in place.
    ASTROCORE_API ReferenceFrame Recentered(const FrameState& newOrigin, double ut) const;

    // Other mode with the same axes at time ut and the origin at `newOrigin`.
    ASTROCORE_API ReferenceFrame Switched(FrameMode mode, const FrameState& newOrigin, double ut) const;

    // Free-fall frame around another body (SOI change), same axes at time ut,
    // origin at `newOrigin`.
    ASTROCORE_API ReferenceFrame WithBody(BodyId newBody, const FrameState& newOrigin, double ut) const;

    // Free-fall only: the orbit the origin follows.
    const Orbit& OriginOrbit() const { return originOrbit_; }
    // Rotating only: how fast the origin drifts over the body (m/s, frame axes); zero when it stands still.
    Vec3d Drift() const { return mode_ == FrameMode::Rotating ? axesInBodyFixed_.Transposed() * driftBodyFixed_ : Vec3d(); }

private:
    BodyId body_ = BodyId::Earth;
    FrameMode mode_ = FrameMode::FreeFall;

    // Free fall
    Orbit originOrbit_;
    Mat3d axesInBci_;

    // Rotating: origin(t) = originBodyFixed_ + driftBodyFixed_ * (t - driftEpoch_), body-fixed.
    Vec3d originBodyFixed_;
    Vec3d driftBodyFixed_;
    double driftEpoch_ = 0.0;
    Mat3d axesInBodyFixed_;
};

// Converts a frame-local state from one frame to another at time ut; the frames
// may belong to different bodies.
ASTROCORE_API FrameState TransformState(const ReferenceFrame& from, const ReferenceFrame& to, const FrameState& local,
                                        double ut);

// Rotation that takes vectors in `from` axes to `to` axes at time ut.
ASTROCORE_API Mat3d TransformRotation(const ReferenceFrame& from, const ReferenceFrame& to, double ut);

// Converts a rigid body's angular velocity (rad/s, frame axes) between frames.
ASTROCORE_API Vec3d TransformAngularVelocity(const ReferenceFrame& from, const ReferenceFrame& to, const Vec3d& omega,
                                             double ut);

// Point-mass gravity of a body at a position relative to its centre, m/s^2.
ASTROCORE_API Vec3d GravityAcceleration(double mu, const Vec3d& position);

// Local east-north-up axes (columns) at a latitude/longitude, in body-fixed coordinates.
ASTROCORE_API Mat3d EastNorthUp(double latitude, double longitude);

}  // namespace astro
