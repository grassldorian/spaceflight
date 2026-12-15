#include "TestFramework.h"

#include "AirplaneTestData.h"

#include "Astro/Constants.h"

#include <cmath>
#include <cstdio>

using namespace airplanetest;

namespace {

constexpr double kFrame = 1.0 / 60.0;
constexpr double kDeg = astro::kRadToDeg;

struct Loads {
    Vec3d force, torque;
    vessel::AirplaneReadings readings;
};
// In a steady wind at sea level: angle to the air, wind from the right, the craft's own turning (craft axes).
Loads Wind(World& world, double speed, double angle, double slide = 0.0, const Vec3d& rates = {}) {
    world.position = {0.0, 0.0, 0.0};
    vessel::AirplaneMotion motion;
    motion.velocity = {speed * std::sin(angle), -speed * std::sin(slide) * std::cos(angle), speed * std::cos(angle) * std::cos(slide)};
    motion.angularVelocity = rates;
    Loads loads;
    world.plane.AirLoads(world.model, motion, world.Air(), 0.0, loads.force, loads.torque, &loads.readings);
    return loads;
}

// Climbs or sinks at this speed (m/s) with the stick, holds the air speed with the throttle.
void Guide(World& world, double climb, double speed) {
    world.controls.pitch = std::clamp((climb - world.velocity.z) * 0.3, -0.6, 0.8);
    world.controls.throttle = std::clamp(0.30 + (speed - world.Speed()) * 0.08, 0.0, 0.86);
}

}  // namespace

ASTRO_TEST("Airplane/Lift, balance and drag of the FC-1") {
    World world;
    const double speed = 100.0, q = 0.5 * world.Air().density * speed * speed, area = world.plane.WingArea();
    ASTRO_CHECK_NEAR(area, 30.0, 1.5);
    const Loads flat = Wind(world, speed, 0.0), up = Wind(world, speed, 0.05);
    const double lift = -(up.force.x - flat.force.x) / (q * area * 0.05);
    // A fine lattice of the same wing gave 2.98 (Tools/Blender/plane.py's shapes, docs/PLANES.md).
    ASTRO_CHECK_NEAR(lift, 3.0, 0.25);
    // The lift acts behind the centre of mass: the nose goes back down by itself, if only just.
    const double margin = (up.torque.y - flat.torque.y) / -(up.force.x - flat.force.x) / world.plane.MeanChord();
    ASTRO_CHECK(margin > 0.01 && margin < 0.12);
    ASTRO_CHECK_NEAR(flat.readings.drag / (q * area), 0.020, 0.005);
    // Drag that comes with the lift, near what a wing this long can do (1 / (pi x aspect ratio) = 0.115).
    const Loads more = Wind(world, speed, 0.2);
    const double cl = more.readings.lift / (q * area), cost = (more.readings.drag - flat.readings.drag) / (q * area) / (cl * cl);
    ASTRO_CHECK(cost > 0.11 && cost < 0.20);
    std::printf("  lift slope %.2f per rad, lift %.1f %% of the chord behind the balance point, drag %.4f + %.3f CL^2\n", lift, margin * 100.0,
                flat.readings.drag / (q * area), cost);
}

ASTRO_TEST("Airplane/Turns into the wind and resists turning") {
    World world;
    const Loads base = Wind(world, 120.0, 0.05);
    const Loads right = Wind(world, 120.0, 0.05, 0.05);
    ASTRO_CHECK(right.torque.x > base.torque.x + 1000.0);  // wind from the right: nose goes right
    ASTRO_CHECK(right.torque.z < base.torque.z - 1000.0);  // and the right wing up
    ASTRO_CHECK(Wind(world, 120.0, 0.05, 0.0, {0.2, 0.0, 0.0}).torque.x < base.torque.x - 100.0);
    ASTRO_CHECK(Wind(world, 120.0, 0.05, 0.0, {0.0, 0.2, 0.0}).torque.y < base.torque.y - 1000.0);
    ASTRO_CHECK(Wind(world, 120.0, 0.05, 0.0, {0.0, 0.0, 0.2}).torque.z < base.torque.z - 1000.0);
    // The same on both sides.
    const Loads left = Wind(world, 120.0, 0.05, -0.05);
    ASTRO_CHECK_NEAR(left.torque.x, -right.torque.x, 1.0);
    ASTRO_CHECK_NEAR(left.torque.z, -right.torque.z, 1.0);
}

ASTRO_TEST("Airplane/Wings stall and never push forwards") {
    World world;
    const double speed = 80.0, q = 0.5 * world.Air().density * speed * speed, area = world.plane.WingArea();
    double most = 0.0, at = 0.0;
    bool dragged = true;
    for (int degrees = -180; degrees <= 180; degrees += 2) {
        const Loads loads = Wind(world, speed, degrees / kDeg);
        dragged &= loads.readings.drag > 0.0 && std::isfinite(loads.torque.Length());
        if (degrees > 0 && degrees < 60 && loads.readings.lift > most) {
            most = loads.readings.lift;
            at = degrees;
        }
    }
    ASTRO_CHECK(dragged);
    const double peak = most / (q * area);
    ASTRO_CHECK(peak > 0.85 && peak < 1.4);
    ASTRO_CHECK(Wind(world, speed, 70.0 / kDeg).readings.stalled > 0.7);
    ASTRO_CHECK(Wind(world, speed, 10.0 / kDeg).readings.stalled < 0.01);
    ASTRO_CHECK(Wind(world, speed, 75.0 / kDeg).readings.lift < 0.6 * most);
    std::printf("  most lift %.2f at %.0f deg\n", peak, at);
}

ASTRO_TEST("Airplane/A parked plane stands still at any frame rate") {
    for (const double dt : {1.0 / 120.0, kFrame, 1.0 / 30.0, 0.1}) {
        World world;
        world.Park();
        world.controls.parkingBrake = true;
        world.Run(5.0, dt);
        const Vec3d there = world.position;
        const double share = world.plane.State().wheels[0].load / (world.model.ComputeMassProperties().mass * astro::kG0);
        ASTRO_CHECK_NEAR(share, 0.14, 0.02);  // on the nose wheel
        world.Run(60.0, dt);
        ASTRO_CHECK((world.position - there).Length() < 0.005);
        ASTRO_CHECK(world.rates.Length() < 1e-3);
        ASTRO_CHECK(world.last.readings.wheelsDown == 3);
    }
}

ASTRO_TEST("Airplane/Takes off, and the frame rate doesn't matter") {
    double runs[3] = {};
    int index = 0;
    for (const double dt : {1.0 / 120.0, kFrame, 1.0 / 15.0}) {
        World world;
        world.Park();
        world.controls.parkingBrake = true;
        world.controls.flaps = 0.6;
        world.controls.throttle = 1.0;
        world.Run(3.0, dt);
        world.controls.parkingBrake = false;
        double lifted = 0.0;
        while (world.position.z < 60.0 && world.time < 40.0) {
            world.controls.pitch = world.Speed() > 65.0 ? 0.5 : 0.0;
            world.Frame(dt);
            if (lifted <= 0.0 && world.last.readings.wheelsDown == 0 && world.Speed() > 50.0) {
                lifted = world.position.x;
            }
            ASTRO_CHECK(world.Pitch() < 14.0 / kDeg || world.position.z > 2.5);  // the tail stays off the ground
        }
        runs[index++] = lifted;
        ASTRO_CHECK(world.position.z >= 60.0);
        ASTRO_CHECK(std::fabs(world.position.y) < 1.0);
        ASTRO_CHECK(lifted > 150.0 && lifted < 650.0);
    }
    ASTRO_CHECK_NEAR(runs[2], runs[0], 25.0);
    std::printf("  off the ground after %.0f, %.0f and %.0f m at 120, 60 and 15 frames a second\n", runs[0], runs[1], runs[2]);
}

ASTRO_TEST("Airplane/Hands off, it keeps its path; in a bank too") {
    World world;
    world.Fly(1500.0, 170.0, 0.06);
    world.controls.throttle = 0.35;
    world.Run(5.0);
    const double height = world.position.z, climb = world.velocity.z;
    world.Run(30.0);
    ASTRO_CHECK_NEAR(world.position.z - height, climb * 30.0, 60.0);
    world.controls.roll = 0.4;
    while (world.Bank() < 35.0 / kDeg && world.time < 60.0) {
        world.Frame(kFrame);
    }
    world.controls.roll = 0.0;
    world.Run(1.0);
    const double bank = world.Bank(), sink = world.velocity.z;
    world.Run(20.0);
    ASTRO_CHECK_NEAR(world.Bank() * kDeg, bank * kDeg, 4.0);
    ASTRO_CHECK(std::fabs(world.velocity.z - sink) < 6.0);
    ASTRO_CHECK(std::fabs(world.last.readings.sideslip) * kDeg < 1.0);
}

ASTRO_TEST("Airplane/Full stick stays inside the limits") {
    for (const double speed : {90.0, 160.0, 260.0}) {
        World world;
        world.Fly(2500.0, speed, 0.06);
        world.controls.throttle = 1.0;
        world.Run(2.0);
        double load = 0.0, angle = 0.0;
        world.controls.pitch = 1.0;
        for (int i = 0; i < 360; ++i) {
            world.controls.roll = i > 120 && i < 240 ? 1.0 : 0.0;
            world.Frame(kFrame);
            load = std::max(load, world.last.readings.load);
            angle = std::max(angle, world.last.readings.angleOfAttack * kDeg);
            ASTRO_CHECK(std::fabs(world.last.readings.sideslip) * kDeg < 10.0);
        }
        ASTRO_CHECK(load < 9.0);
        ASTRO_CHECK(angle < 26.0);
        std::printf("  %.0f m/s: most %.1f g, %.1f deg to the air\n", speed, load, angle);
    }
}

ASTRO_TEST("Airplane/Rolls round and stops where it is let go") {
    World world;
    world.Fly(2500.0, 200.0, 0.05);
    world.controls.throttle = 0.5;
    world.Run(1.0);
    world.controls.roll = 1.0;
    double turned = 0.0, before = world.Bank();
    const double start = world.time;
    while (turned < 2.0 * astro::kPi && world.time < start + 10.0) {
        world.Frame(kFrame);
        double step = world.Bank() - before;
        step += step < -astro::kPi ? 2.0 * astro::kPi : step > astro::kPi ? -2.0 * astro::kPi : 0.0;
        turned += step;
        before = world.Bank();
    }
    ASTRO_CHECK(world.time - start > 1.2 && world.time - start < 2.6);
    world.controls.roll = 0.0;
    world.Run(1.0);
    const double bank = world.Bank();
    world.Run(3.0);
    ASTRO_CHECK_NEAR(world.Bank(), bank, 2.0 / kDeg);
}

ASTRO_TEST("Airplane/Without help it can stall, and recovers") {
    World world;
    world.Fly(3000.0, 110.0, 0.08);
    world.controls.assist = false;
    world.controls.throttle = 0.1;
    world.controls.pitch = 1.0;
    double stalled = 0.0, angle = 0.0;
    for (int i = 0; i < 600; ++i) {
        world.Frame(kFrame);
        stalled = std::max(stalled, world.last.readings.stalled);
        angle = std::max(angle, world.last.readings.angleOfAttack * kDeg);
    }
    ASTRO_CHECK(stalled > 0.3);
    ASTRO_CHECK(angle > 30.0);
    world.controls.pitch = 0.0;
    world.controls.throttle = 0.8;
    world.Run(12.0);
    ASTRO_CHECK(world.last.readings.stalled < 0.02);
    ASTRO_CHECK(std::fabs(world.last.readings.angleOfAttack) * kDeg < 12.0);
    ASTRO_CHECK(world.position.z > 1000.0);
}

ASTRO_TEST("Airplane/Lands by hand and stops") {
    World world;
    world.Fly(150.0, 80.0, 0.12);
    world.gear = 1.0;
    world.controls.flaps = 1.0;
    double touch = 0.0, touched = 0.0;
    while (world.time < 120.0 && !(world.last.readings.wheelsDown == 3 && world.Speed() < 0.05)) {
        const double height = world.position.z - 1.83;
        if (touched <= 0.0) {
            Guide(world, height > 14.0 ? -3.8 : -0.4 - 0.22 * height, 72.0);
            if (height < 3.0) {
                world.controls.throttle = 0.0;
            }
        } else {
            world.controls.pitch = 0.0;
            world.controls.throttle = 0.0;
            world.controls.airBrake = 1.0;
            world.controls.wheelBrake = world.last.readings.wheelsDown == 3 ? 1.0 : 0.0;
        }
        world.Frame(kFrame);
        if (touched <= 0.0 && world.last.readings.wheelsDown > 0) {
            touched = world.position.x;
            touch = world.last.touchdown;
        }
    }
    const double roll = world.position.x - touched;
    ASTRO_CHECK(touched > 0.0);
    ASTRO_CHECK(!world.broken);
    ASTRO_CHECK(touch < 3.5);
    ASTRO_CHECK(world.Speed() < 0.1);
    ASTRO_CHECK(roll > 200.0 && roll < 1300.0);
    ASTRO_CHECK(std::fabs(world.position.y) < 2.0);
    std::printf("  touched down sinking %.1f m/s, stopped after %.0f m\n", touch, roll);
}

ASTRO_TEST("Airplane/A fall onto the wheels breaks them") {
    World world;
    world.Park();
    world.position.z += 5.0;
    world.Run(2.0);
    ASTRO_CHECK(world.broken);
    World soft;
    soft.Park();
    soft.position.z += 0.5;
    soft.Run(2.0);
    ASTRO_CHECK(!soft.broken);
}

ASTRO_TEST("Airplane/Steers on the ground and brakes") {
    World world;
    world.Park();
    world.controls.throttle = 0.35;
    while (world.Speed() < 8.0 && world.time < 30.0) {
        world.Frame(kFrame);
    }
    world.controls.throttle = 0.1;
    world.controls.yaw = 0.5;
    world.Run(4.0);
    ASTRO_CHECK(world.position.y < -2.0);  // +y is left: it went right
    ASTRO_CHECK(std::fabs(world.Bank()) * kDeg < 6.0);
    world.controls.yaw = 0.0;
    world.controls.throttle = 0.0;
    world.controls.wheelBrake = 1.0;
    world.Run(5.0);
    ASTRO_CHECK(world.Speed() < 0.05);
}

ASTRO_TEST("Airplane/Surfaces turn about their hinges the way the air feels them") {
    const vessel::AirframeModule frame = *Catalog().Parts().front().airframe;
    for (const vessel::WingModule& wing : frame.wings) {
        for (const vessel::ControlSurface& surface : wing.controls) {
            for (const bool right : {false, true}) {
                const vessel::Airplane::Hinge hinge = vessel::Airplane::HingeOf(wing, surface, right);
                const bool slat = surface.kind == vessel::ControlKind::Slat;
                const Vec3d edge = hinge.point + Vec3d{0.0, 0.0, slat ? 0.2 : -0.5};  // the edge that moves
                const Vec3d moved = hinge.point + astro::Quatd::FromAxisAngle(hinge.axis, 0.3).Rotate(edge - hinge.point);
                if (surface.kind == vessel::ControlKind::Rudder) {
                    ASTRO_CHECK(moved.y < edge.y - 0.08);  // to the right
                } else {
                    ASTRO_CHECK(moved.x > edge.x + 0.04);  // down
                }
            }
        }
    }
}

ASTRO_TEST("Airplane/The jet: height, speed, afterburner and fuel") {
    const vessel::JetModule jet = *Catalog().Parts().front().airframe->jet;
    const vessel::AirplaneAir sea{1.225, 101325.0, 288.15, 340.3}, high{0.4135, 26500.0, 223.3, 299.5};
    double use = 0.0, wet = 0.0;
    ASTRO_CHECK_NEAR(vessel::Airplane::JetThrust(jet, sea, 0.0, 1.0, 0.0, &use), 80000.0, 1.0);
    ASTRO_CHECK_NEAR(vessel::Airplane::JetThrust(jet, sea, 0.0, 1.0, 1.0, &wet), 125000.0, 1.0);
    ASTRO_CHECK_NEAR(use, 2.0, 0.1);
    ASTRO_CHECK_NEAR(wet, 6.5, 0.2);
    ASTRO_CHECK(vessel::Airplane::JetThrust(jet, high, 0.0, 1.0, 1.0) < 40000.0);
    ASTRO_CHECK(vessel::Airplane::JetThrust(jet, high, 1.5, 1.0, 1.0) > 2.0 * vessel::Airplane::JetThrust(jet, high, 0.0, 1.0, 1.0));
    ASTRO_CHECK(vessel::Airplane::JetThrust(jet, {}, 0.0, 1.0, 1.0) == 0.0);

    World world;
    world.Fly(3000.0, 200.0);
    world.controls.throttle = 1.0;
    world.model.MutableCraft().parts[0].resources[static_cast<size_t>(vessel::Resource::RP1)] = 40.0;
    world.Run(4.0);
    ASTRO_CHECK(world.plane.State().reheat > 0.9);
    world.Run(12.0);
    ASTRO_CHECK(world.Fuel() == 0.0);
    ASTRO_CHECK(world.last.readings.thrust == 0.0);
}

ASTRO_TEST("Airplane/Top speeds") {
    const double wanted[4][4] = {{500.0, 0.86, 0.90, 1.10}, {500.0, 1.0, 1.10, 1.30}, {7000.0, 0.86, 1.05, 1.40}, {7000.0, 1.0, 1.60, 2.10}};
    for (const double* row : wanted) {
        World world;
        world.Fly(row[0], row[0] > 1000.0 ? 330.0 : 280.0, 0.02);
        world.controls.throttle = row[1];
        for (int i = 0; i < 160; ++i) {
            world.model.MutableCraft().parts[0].resources[static_cast<size_t>(vessel::Resource::RP1)] = 1600.0;
            world.controls.pitch = std::clamp((row[0] - world.position.z) * 0.002 - world.velocity.z * 0.01, -0.3, 0.3);
            world.Run(1.0, 1.0 / 30.0);
        }
        ASTRO_CHECK_NEAR(world.position.z, row[0], 100.0);
        ASTRO_CHECK(world.last.readings.mach > row[2] && world.last.readings.mach < row[3]);
        std::printf("  at %.0f m, throttle %.0f %%: Mach %.2f (%.0f m/s)\n", row[0], row[1] * 100.0, world.last.readings.mach, world.Speed());
    }
}
