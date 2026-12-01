#include "Astro/ReferenceFrame.h"

#include <cmath>

namespace astro {

Vec3d GravityAcceleration(double mu, const Vec3d& position) {
    const double r2 = position.LengthSquared();
    const double r = std::sqrt(r2);
    return position * (-mu / (r2 * r));
}

Mat3d EastNorthUp(double latitude, double longitude) {
    const double sLat = std::sin(latitude), cLat = std::cos(latitude);
    const double sLon = std::sin(longitude), cLon = std::cos(longitude);
    const Vec3d east{-sLon, cLon, 0.0};
    const Vec3d north{-sLat * cLon, -sLat * sLon, cLat};
    const Vec3d up{cLat * cLon, cLat * sLon, sLat};
    return Mat3d::FromColumns(east, north, up);
}

ReferenceFrame ReferenceFrame::MakeRotating(BodyId body, const Vec3d& originBodyFixed, const Mat3d& axesInBodyFixed,
                                            double ut) {
    ReferenceFrame frame;
    frame.body_ = body;
    frame.mode_ = FrameMode::Rotating;
    frame.originBodyFixed_ = originBodyFixed;
    frame.driftBodyFixed_ = {};
    frame.driftEpoch_ = ut;
    frame.axesInBodyFixed_ = axesInBodyFixed;
    return frame;
}

ReferenceFrame ReferenceFrame::MakeFreeFall(BodyId body, const StateVector& originBci, const Mat3d& axesInBci, double ut) {
    ReferenceFrame frame;
    frame.body_ = body;
    frame.mode_ = FrameMode::FreeFall;
    frame.originOrbit_ = Orbit::FromStateVector(originBci, GetBody(body).mu, ut);
    frame.axesInBci_ = axesInBci;
    return frame;
}

Mat3d ReferenceFrame::Axes(double ut) const {
    if (mode_ == FrameMode::FreeFall) {
        return axesInBci_;
    }
    return BodyFixedToEcliptic(body_, ut) * axesInBodyFixed_;
}

Vec3d ReferenceFrame::AxesAngularVelocity() const {
    return mode_ == FrameMode::Rotating ? BodyAngularVelocity(body_) : Vec3d{};
}

StateVector ReferenceFrame::Origin(double ut) const {
    if (mode_ == FrameMode::FreeFall) {
        return originOrbit_.StateAt(ut);
    }
    const Mat3d r = BodyFixedToEcliptic(body_, ut);
    const Vec3d originBodyFixed = originBodyFixed_ + driftBodyFixed_ * (ut - driftEpoch_);
    const Vec3d position = r * originBodyFixed;
    return {position, Cross(BodyAngularVelocity(body_), position) + r * driftBodyFixed_};
}

StateVector ReferenceFrame::ToBci(const FrameState& local, double ut) const {
    const StateVector origin = Origin(ut);
    const Mat3d axes = Axes(ut);
    const Vec3d offset = axes * local.position;
    return {origin.position + offset, origin.velocity + axes * local.velocity + Cross(AxesAngularVelocity(), offset)};
}

FrameState ReferenceFrame::FromBci(const StateVector& bci, double ut) const {
    const StateVector origin = Origin(ut);
    const Mat3d axesT = Axes(ut).Transposed();
    const Vec3d offset = bci.position - origin.position;
    return {axesT * offset, axesT * (bci.velocity - origin.velocity - Cross(AxesAngularVelocity(), offset))};
}

Vec3d ReferenceFrame::Acceleration(const FrameState& local, double ut) const {
    const double mu = GetBody(body_).mu;
    const Mat3d axes = Axes(ut);
    const StateVector origin = Origin(ut);
    const Vec3d offset = axes * local.position;
    const Vec3d position = origin.position + offset;

    if (mode_ == FrameMode::FreeFall) {
        // The origin falls freely, so only the tidal difference remains.
        return axes.Transposed() * (GravityAcceleration(mu, position) - GravityAcceleration(mu, origin.position));
    }

    // Rotating: a = g(p) - w x (w x p) - 2 w x v_rot, with v_rot the velocity
    // relative to the rotating body (origin drift plus frame velocity).
    const Vec3d w = BodyAngularVelocity(body_);
    const Vec3d velocityRelativeToBody = BodyFixedToEcliptic(body_, ut) * driftBodyFixed_ + axes * local.velocity;
    const Vec3d inertial = GravityAcceleration(mu, position) - Cross(w, Cross(w, position)) -
                           2.0 * Cross(w, velocityRelativeToBody);
    return axes.Transposed() * inertial;
}

ReferenceFrame ReferenceFrame::Recentered(const FrameState& newOrigin, double ut) const {
    if (mode_ == FrameMode::FreeFall) {
        return MakeFreeFall(body_, ToBci(newOrigin, ut), axesInBci_, ut);
    }
    ReferenceFrame frame = *this;
    const Vec3d originNow = originBodyFixed_ + driftBodyFixed_ * (ut - driftEpoch_);
    frame.originBodyFixed_ = originNow + axesInBodyFixed_ * newOrigin.position;
    frame.driftBodyFixed_ = driftBodyFixed_ + axesInBodyFixed_ * newOrigin.velocity;
    frame.driftEpoch_ = ut;
    return frame;
}

ReferenceFrame ReferenceFrame::Switched(FrameMode mode, const FrameState& newOrigin, double ut) const {
    const StateVector originBci = ToBci(newOrigin, ut);
    const Mat3d axes = Axes(ut);
    if (mode == FrameMode::FreeFall) {
        return MakeFreeFall(body_, originBci, axes, ut);
    }
    const Mat3d rT = BodyFixedToEcliptic(body_, ut).Transposed();
    ReferenceFrame frame = MakeRotating(body_, rT * originBci.position, rT * axes, ut);
    const Vec3d velocityRelativeToBody = originBci.velocity - Cross(BodyAngularVelocity(body_), originBci.position);
    frame.driftBodyFixed_ = rT * velocityRelativeToBody;
    return frame;
}

ReferenceFrame ReferenceFrame::WithBody(BodyId newBody, const FrameState& newOrigin, double ut) const {
    StateVector originBci = ToBci(newOrigin, ut);
    const StateVector offset = BodyStateRelativeTo(newBody, body_, ut);
    originBci.position -= offset.position;
    originBci.velocity -= offset.velocity;
    return MakeFreeFall(newBody, originBci, Axes(ut), ut);
}

FrameState TransformState(const ReferenceFrame& from, const ReferenceFrame& to, const FrameState& local, double ut) {
    StateVector bci = from.ToBci(local, ut);
    if (from.Body() != to.Body()) {
        const StateVector offset = BodyStateRelativeTo(to.Body(), from.Body(), ut);
        bci.position -= offset.position;
        bci.velocity -= offset.velocity;
    }
    return to.FromBci(bci, ut);
}

Mat3d TransformRotation(const ReferenceFrame& from, const ReferenceFrame& to, double ut) {
    return to.Axes(ut).Transposed() * from.Axes(ut);
}

Vec3d TransformAngularVelocity(const ReferenceFrame& from, const ReferenceFrame& to, const Vec3d& omega, double ut) {
    const Vec3d inertial = from.Axes(ut) * omega + from.AxesAngularVelocity();
    return to.Axes(ut).Transposed() * (inertial - to.AxesAngularVelocity());
}

}  // namespace astro
