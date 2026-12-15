#include "TestFramework.h"
#include "TestUtil.h"

#include "Astro/Constants.h"
#include "Astro/Maneuvers.h"
#include "Astro/ReferenceFrame.h"
#include "Astro/SolarSystem.h"
#include "Astro/Time.h"

#include <algorithm>
#include <cmath>

using namespace astro;
using astrotest::Rng;

namespace {

const double kStartUt = SecondsSinceJ2000FromCalendar({2026, 12, 1, 12, 0, 0.0});
const double kCapeLatitude = 28.5729 * kDegToRad;
const double kCapeLongitude = -80.6490 * kDegToRad;

ReferenceFrame CapeRotatingFrame() {
    const BodyInfo& earth = GetBody(BodyId::Earth);
    const Vec3d site = LatLonAltToBodyFixed(kCapeLatitude, kCapeLongitude, 0.0, earth.meanRadius);
    return ReferenceFrame::MakeRotating(BodyId::Earth, site, EastNorthUp(kCapeLatitude, kCapeLongitude), kStartUt);
}

ReferenceFrame LeoFreeFallFrame() {
    const double r = GetBody(BodyId::Earth).meanRadius + 400e3;
    const double v = CircularSpeed(r, GetBody(BodyId::Earth).mu);
    const StateVector origin{{r, 0.0, 0.0}, {0.0, v * std::cos(0.5), v * std::sin(0.5)}};
    return ReferenceFrame::MakeFreeFall(BodyId::Earth, origin, Mat3d::RotationZ(0.3) * Mat3d::RotationX(-0.2), kStartUt);
}

// Integrates a free body in a frame with RK4, using only the frame's acceleration.
FrameState IntegrateInFrame(const ReferenceFrame& frame, FrameState s, double t0, double duration, double maxStep) {
    // Whole number of equal steps so the end time is exactly t0 + duration. Times are
    // t0 + i*dt rather than repeated t += dt: at t ~ 1e9 s, repeated addition drifts the
    // clock rate by ~1e-9, which moves a free-fall origin centimetres along its orbit.
    const int steps = std::max(1, static_cast<int>(std::ceil(duration / maxStep)));
    const double dt = duration / steps;
    for (int i = 0; i < steps; ++i) {
        const double t = t0 + i * dt;
        const Vec3d k1v = frame.Acceleration(s, t);
        const Vec3d k1x = s.velocity;
        const FrameState s2{s.position + k1x * (0.5 * dt), s.velocity + k1v * (0.5 * dt)};
        const Vec3d k2v = frame.Acceleration(s2, t + 0.5 * dt);
        const Vec3d k2x = s2.velocity;
        const FrameState s3{s.position + k2x * (0.5 * dt), s.velocity + k2v * (0.5 * dt)};
        const Vec3d k3v = frame.Acceleration(s3, t + 0.5 * dt);
        const Vec3d k3x = s3.velocity;
        const FrameState s4{s.position + k3x * dt, s.velocity + k3v * dt};
        const Vec3d k4v = frame.Acceleration(s4, t + dt);
        const Vec3d k4x = s4.velocity;
        s.position += (k1x + 2.0 * k2x + 2.0 * k3x + k4x) * (dt / 6.0);
        s.velocity += (k1v + 2.0 * k2v + 2.0 * k3v + k4v) * (dt / 6.0);
    }
    return s;
}

double MaxRoundTripError(const ReferenceFrame& frame, Rng& rng) {
    double worst = 0.0;
    for (int i = 0; i < 200; ++i) {
        const FrameState local{rng.UnitVector() * rng.Uniform(0.0, 5000.0), rng.UnitVector() * rng.Uniform(0.0, 3000.0)};
        const double t = kStartUt + rng.Uniform(0.0, 7200.0);
        const FrameState back = frame.FromBci(frame.ToBci(local, t), t);
        worst = std::max({worst, Distance(back.position, local.position), Distance(back.velocity, local.velocity)});
    }
    return worst;
}

}  // namespace

ASTRO_TEST("Frame/ToBci and FromBci round-trip in both modes") {
    Rng rng(11);
    ASTRO_CHECK_NEAR(MaxRoundTripError(CapeRotatingFrame(), rng), 0.0, 1e-6);
    ASTRO_CHECK_NEAR(MaxRoundTripError(LeoFreeFallFrame(), rng), 0.0, 1e-6);
}

ASTRO_TEST("Frame/rotating frame keeps the launch site still and gives ~9.79 m/s^2 down") {
    const ReferenceFrame frame = CapeRotatingFrame();
    // The origin (pad) moves with the ground at ~183 m/s in BCI but stays at rest in the frame.
    const StateVector pad = frame.ToBci({}, kStartUt);
    ASTRO_CHECK_NEAR(pad.velocity.Length(), 408.3 * kTimeScale, 0.3);
    const FrameState later = frame.FromBci(frame.ToBci({}, kStartUt + 3600.0), kStartUt + 3600.0);
    ASTRO_CHECK_NEAR(later.position.Length(), 0.0, 1e-6);

    // A body at rest on the pad needs gravity minus centrifugal: ~9.79 m/s^2 down, slightly south.
    const Vec3d a = frame.Acceleration({}, kStartUt);
    ASTRO_CHECK_NEAR(a.z, -9.79, 0.02);
    ASTRO_CHECK_NEAR(a.x, 0.0, 1e-6);
    ASTRO_CHECK(a.y < 0.0 && a.y > -0.03);
}

ASTRO_TEST("Frame/ballistic flight integrated in the rotating frame matches Kepler") {
    const ReferenceFrame frame = CapeRotatingFrame();
    const FrameState start{{0.0, 0.0, 1000.0}, {1200.0, 300.0, 900.0}};  // east, north, up (m/s)
    const double duration = 300.0;
    const FrameState end = IntegrateInFrame(frame, start, kStartUt, duration, 0.05);

    const Orbit exact = Orbit::FromStateVector(frame.ToBci(start, kStartUt), GetBody(BodyId::Earth).mu, kStartUt);
    const StateVector expected = exact.StateAt(kStartUt + duration);
    const StateVector actual = frame.ToBci(end, kStartUt + duration);
    ASTRO_CHECK_NEAR(Distance(actual.position, expected.position), 0.0, 1e-3);
    ASTRO_CHECK_NEAR(Distance(actual.velocity, expected.velocity), 0.0, 1e-5);
}

ASTRO_TEST("Frame/free-fall frame: origin feels nothing, nearby bodies follow Kepler") {
    const ReferenceFrame frame = LeoFreeFallFrame();
    ASTRO_CHECK_NEAR(frame.Acceleration({}, kStartUt + 1234.0).Length(), 0.0, 1e-15);

    // A body 500 m away drifting at 0.5 m/s, integrated for a whole orbit with 1 s steps.
    const FrameState start{{500.0, -200.0, 100.0}, {0.5, 0.1, -0.2}};
    const double duration = frame.OriginOrbit().Period();
    const FrameState end = IntegrateInFrame(frame, start, kStartUt, duration, 1.0);
    const Orbit exact = Orbit::FromStateVector(frame.ToBci(start, kStartUt), GetBody(BodyId::Earth).mu, kStartUt);
    ASTRO_CHECK_NEAR(Distance(frame.ToBci(end, kStartUt + duration).position, exact.StateAt(kStartUt + duration).position),
                     0.0, 1e-3);
    // Tidal accelerations are tiny: ~5e-6 s^-2 per metre of offset.
    ASTRO_CHECK(frame.Acceleration(start, kStartUt).Length() < 1e-2);
}

ASTRO_TEST("Frame/re-centring keeps every object's true state") {
    Rng rng(5);
    for (const ReferenceFrame& frame : {CapeRotatingFrame(), LeoFreeFallFrame()}) {
        const double t = kStartUt + 600.0;
        const FrameState newOrigin{{1800.0, -900.0, 400.0}, {250.0, 40.0, -30.0}};
        const ReferenceFrame moved = frame.Recentered(newOrigin, t);
        double worstPos = 0.0, worstVel = 0.0;
        for (int i = 0; i < 50; ++i) {
            const FrameState object{rng.UnitVector() * rng.Uniform(0.0, 3000.0), rng.UnitVector() * rng.Uniform(0.0, 400.0)};
            const FrameState shifted{object.position - newOrigin.position, object.velocity - newOrigin.velocity};
            const StateVector before = frame.ToBci(object, t);
            const StateVector after = moved.ToBci(shifted, t);
            worstPos = std::max(worstPos, Distance(before.position, after.position));
            worstVel = std::max(worstVel, Distance(before.velocity, after.velocity));
        }
        ASTRO_CHECK_NEAR(worstPos, 0.0, 1e-6);
        ASTRO_CHECK_NEAR(worstVel, 0.0, 1e-9);
        if (frame.Mode() == FrameMode::FreeFall) {
            // A free-fall origin keeps falling with the object it was centred on.
            const FrameState follower =
                moved.FromBci(frame.ToBci(IntegrateInFrame(frame, newOrigin, t, 10.0, 0.01), t + 10.0), t + 10.0);
            ASTRO_CHECK_NEAR(follower.position.Length(), 0.0, 1e-3);
        } else {
            // A rotating origin drifts in a straight line (in body-fixed terms) at the velocity it was given.
            const FrameState movedOrigin = frame.FromBci(moved.ToBci({}, t + 10.0), t + 10.0);
            ASTRO_CHECK_NEAR(Distance(movedOrigin.position, newOrigin.position + newOrigin.velocity * 10.0), 0.0, 1e-6);
            ASTRO_CHECK_NEAR(Distance(movedOrigin.velocity, newOrigin.velocity), 0.0, 1e-9);
        }
    }
}

ASTRO_TEST("Frame/switching modes keeps axes and true states continuous") {
    const ReferenceFrame rotating = CapeRotatingFrame();
    const double t = kStartUt + 120.0;
    const FrameState vessel{{3000.0, 1000.0, 99000.0}, {2200.0, 150.0, 800.0}};
    const ReferenceFrame freeFall = rotating.Switched(FrameMode::FreeFall, vessel, t);

    const Mat3d rotation = TransformRotation(rotating, freeFall, t);
    double offDiagonal = 0.0;
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            offDiagonal = std::max(offDiagonal, std::fabs(rotation.m[r][c] - (r == c ? 1.0 : 0.0)));
        }
    }
    ASTRO_CHECK_NEAR(offDiagonal, 0.0, 1e-12);  // objects keep their orientation

    const FrameState inFreeFall = TransformState(rotating, freeFall, vessel, t);
    ASTRO_CHECK_NEAR(inFreeFall.position.Length(), 0.0, 1e-6);  // vessel is the new origin
    ASTRO_CHECK_NEAR(inFreeFall.velocity.Length(), 0.0, 1e-6);

    const ReferenceFrame back = freeFall.Switched(FrameMode::Rotating, {}, t);
    const StateVector a = rotating.ToBci(vessel, t);
    const StateVector b = back.ToBci({}, t);
    ASTRO_CHECK_NEAR(Distance(a.position, b.position), 0.0, 1e-6);
    ASTRO_CHECK_NEAR(Distance(a.velocity, b.velocity), 0.0, 1e-9);

    // Spin: a body not rotating in the rotating frame turns at Earth's rate in the free-fall frame.
    const Vec3d spin = TransformAngularVelocity(rotating, freeFall, {}, t);
    ASTRO_CHECK_NEAR(spin.Length(), BodyAngularVelocity(BodyId::Earth).Length(), 1e-15);
}

ASTRO_TEST("Frame/changing body converts states between Earth and Moon") {
    const double t = kStartUt + kSecondsPerDay;
    const StateVector moon = BodyStateRelativeToParent(BodyId::Moon, t);
    // A vessel 6,000 km from the Moon's centre, moving 300 m/s relative to it.
    const StateVector vesselGeocentric{moon.position + Vec3d{6.0e6, 0.0, 0.0}, moon.velocity + Vec3d{0.0, 300.0, 0.0}};
    const ReferenceFrame earthFrame = ReferenceFrame::MakeFreeFall(BodyId::Earth, vesselGeocentric, Mat3d::Identity(), t);
    const ReferenceFrame moonFrame = earthFrame.WithBody(BodyId::Moon, {}, t);

    ASTRO_CHECK(moonFrame.Body() == BodyId::Moon);
    const StateVector selenocentric = moonFrame.ToBci({}, t);
    ASTRO_CHECK_NEAR(Distance(selenocentric.position, {6.0e6, 0.0, 0.0}), 0.0, 1e-4);
    ASTRO_CHECK_NEAR(Distance(selenocentric.velocity, {0.0, 300.0, 0.0}), 0.0, 1e-9);

    const StateVector earthRelMoon = BodyStateRelativeTo(BodyId::Earth, BodyId::Moon, t);
    ASTRO_CHECK_NEAR(Distance(earthRelMoon.position, -moon.position), 0.0, 1e-9);
}
