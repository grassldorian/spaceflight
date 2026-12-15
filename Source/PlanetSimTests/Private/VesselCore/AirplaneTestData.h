// The FC-1 as in Data/Parts/planes.json, and a flat world to fly it in without Unreal.
#pragma once

#include "Astro/Atmosphere.h"
#include "Astro/Constants.h"
#include "Astro/SolarSystem.h"
#include "Vessel/Airplane.h"
#include "Vessel/Craft.h"
#include "Vessel/VesselModel.h"

#include <algorithm>
#include <cmath>

namespace airplanetest {

using astro::Vec3d;

inline vessel::PartCatalog Catalog() {
    using namespace vessel;
    PartDefinition part;
    part.id = "plane_fc1";
    part.name = "FC-1";
    part.category = "Planes";
    part.dryMass = 6980.0;
    part.profile = {{-8.55, 0.585}, {-6.5, 0.72}, {-4.6, 0.78}, {-2.4, 0.76}, {0.0, 0.66}, {2.0, 0.42}, {3.62, 0.02}};
    part.command = CommandModule{0.0};
    TankModule tank;
    tank.capacity[static_cast<size_t>(Resource::RP1)] = 3200.0;
    part.tank = tank;
    part.crashTolerance = 8.0;

    AirframeModule frame;
    WingModule body;
    body.name = "body";
    body.root = {-0.30, 0.0, -0.10};
    body.tip = {-0.30, 1.0, -1.75};
    body.rootChord = 6.65;
    body.tipChord = 5.0;
    body.strips = 2;
    body.mirrored = true;
    body.maxLift = 1.6;
    WingModule wing;
    wing.name = "wing";
    wing.root = {-0.30, 1.0, -2.75};
    wing.tip = {-0.195, 4.55, -5.73};
    wing.rootChord = 4.0;
    wing.tipChord = 1.12;
    wing.strips = 6;
    wing.mirrored = true;
    wing.maxLift = 1.20;
    wing.controls = {{ControlKind::Slat, 0.135, 0.965, 0.125, 0.0, 25.0, 40.0, 0.0, 0.0},
                     {ControlKind::Flap, 0.075, 0.52, 0.235, 0.0, 35.0, 10.0, 0.0, 0.0},
                     {ControlKind::Aileron, 0.52, 0.90, 0.235, 25.0, 25.0, 100.0, 0.0, 0.4}};
    WingModule tail;
    tail.name = "tailplane";
    tail.root = {0.045, 0.69, -7.42};
    tail.tip = {0.11, 2.72, -9.28};
    tail.rootChord = 1.92;
    tail.tipChord = 0.66;
    tail.strips = 4;
    tail.mirrored = true;
    tail.maxLift = 1.0;
    tail.controls = {{ControlKind::Elevator, 0.0, 1.0, 1.0, 26.0, 14.0, 60.0, 0.35, 0.0}};
    WingModule fin;
    fin.name = "fin";
    fin.root = {-0.22, 0.66, -5.72};
    fin.tip = {-2.34, 1.47, -7.62};
    fin.rootChord = 2.38;
    fin.tipChord = 0.88;
    fin.strips = 3;
    fin.mirrored = true;
    fin.maxLift = 1.0;
    fin.controls = {{ControlKind::Rudder, 0.10, 0.80, 0.275, 28.0, 28.0, 80.0, 0.0, 0.0}};
    frame.wings = {body, wing, tail, fin};

    WheelModule nose;
    nose.name = "nose";
    nose.contact = {1.83, 0.0, 0.36};
    nose.load = 14000.0;
    nose.give = 0.12;
    nose.travel = 0.32;
    nose.radius = 0.235;
    nose.steer = 55.0;
    WheelModule main;
    main.name = "main";
    main.contact = {1.83, 1.35, -4.78};
    main.mirrored = true;
    main.load = 43000.0;
    main.give = 0.15;
    main.travel = 0.40;
    main.radius = 0.335;
    main.brake = 0.5;
    frame.wheels = {nose, main};

    JetModule jet;
    jet.dryThrust = 80000.0;
    jet.reheatThrust = 125000.0;
    jet.point = {0.0, 0.0, -8.0};
    frame.jet = jet;

    frame.masses = {{1400.0, {0.03, 0.0, 0.75}, {1.0, 1.0, 4.5}},  {480.0, {0.08, 0.0, -2.6}, {1.0, 1.6, 2.0}},   {1350.0, {0.03, 0.0, -4.1}, {0.9, 2.2, 4.0}},
                    {760.0, {-0.27, 0.0, -5.05}, {0.2, 8.5, 2.0}}, {420.0, {0.03, 0.0, -7.4}, {1.0, 1.4, 2.0}},   {230.0, {-1.17, 0.0, -7.4}, {1.8, 3.6, 1.5}},
                    {230.0, {0.08, 0.0, -8.5}, {0.1, 5.5, 1.0}},   {120.0, {1.08, 0.0, 0.45}, {1.0, 0.3, 0.6}},   {430.0, {0.98, 0.0, -5.1}, {0.9, 4.2, 0.8}},
                    {1450.0, {0.03, 0.0, -6.75}, {0.8, 0.8, 4.0}}, {110.0, {-0.12, 0.0, -0.05}, {1.0, 0.5, 0.5}}};
    frame.fuel = {0.0, {-0.02, 0.0, -4.15}, {0.8, 2.2, 3.5}};
    part.airframe = frame;
    PartCatalog catalog;
    catalog.Add(part);
    return catalog;
}

// Rigid body over flat ground (z up), moved once a frame the way the game's physics do it.
struct World {
    vessel::PartCatalog catalog = Catalog();
    vessel::VesselModel model{catalog, MakeCraft()};
    vessel::Airplane plane;
    vessel::AirplaneControls controls;
    vessel::AirplaneStep last;
    Vec3d position;           // of the centre of mass, m
    Vec3d velocity;
    astro::Quatd attitude;    // craft -> world
    Vec3d rates;              // world axes
    double gear = 1.0;
    double time = 0.0;
    double grass = 0.0;
    bool broken = false;

    World() {
        vessel::FillTanks(model.MutableCraft(), catalog);
        plane.Build(model);
    }
    static vessel::Craft MakeCraft() {
        vessel::Craft craft;
        vessel::CraftPart part;
        part.definition = "plane_fc1";
        part.activated = true;
        craft.parts.push_back(part);
        return craft;
    }
    // Nose towards +x, `pitch` rad up, its belly down.
    static astro::Quatd Level(double pitch) {
        const Vec3d nose{std::cos(pitch), 0.0, std::sin(pitch)}, belly{std::sin(pitch), 0.0, -std::cos(pitch)};
        return astro::Quatd::FromMatrix(astro::Mat3d::FromColumns(belly, astro::Cross(nose, belly), nose));
    }
    void Park() {
        attitude = Level(0.0);
        const Vec3d balance = model.ComputeMassProperties().centerOfMass;
        position = {0.0, 0.0, 1.83 - balance.x};
        velocity = rates = {};
    }
    void Fly(double altitude, double speed, double angle = 0.05) {
        attitude = Level(angle);
        position = {0.0, 0.0, altitude};
        velocity = {speed, 0.0, 0.0};
        rates = {};
        gear = 0.0;
    }
    vessel::AirplaneAir Air() const {
        const astro::AtmosphereSample sample = astro::SampleAtmosphere(astro::GetBody(astro::BodyId::Earth), std::max(position.z, 0.0));
        return {sample.density, sample.pressure, sample.temperature, sample.speedOfSound};
    }
    void Frame(double dt) {
        const astro::Quatd back = attitude.Conjugate();
        const Vec3d gravity{0.0, 0.0, -astro::kG0};
        const Vec3d balance = model.ComputeMassProperties().centerOfMass;
        vessel::GroundProbe probe;
        if (position.z < 30.0) {
            probe = [&](const Vec3d& point) {
                const Vec3d at = position + attitude.Rotate(point - balance);
                return vessel::GroundPlane{back.Rotate(Vec3d{at.x, at.y, 0.0} - position) + balance, back.Rotate({0.0, 0.0, 1.0}), 1.0, grass, true};
            };
        }
        last = plane.Step(model, {back.Rotate(velocity), back.Rotate(rates), back.Rotate(gravity)}, Air(), probe, controls, gear, dt);
        broken |= last.legBroken;
        velocity += (attitude.Rotate(last.acceleration) + gravity) * dt;
        rates += attitude.Rotate(last.angularAcceleration) * dt;
        position += velocity * dt;
        if (const double turn = rates.Length(); turn > 1e-12) {
            attitude = astro::Quatd::FromMatrix(astro::Quatd::FromAxisAngle(rates, turn * dt).ToMatrix() * attitude.ToMatrix());
        }
        time += dt;
    }
    void Run(double seconds, double dt = 1.0 / 60.0) {
        for (double t = 0.0; t < seconds - 0.5 * dt; t += dt) {
            Frame(dt);
        }
    }
    Vec3d Nose() const { return attitude.Rotate({0.0, 0.0, 1.0}); }
    double Pitch() const { return std::asin(std::clamp(Nose().z, -1.0, 1.0)); }
    double Bank() const { return std::atan2(attitude.Rotate({0.0, 1.0, 0.0}).z, -attitude.Rotate({1.0, 0.0, 0.0}).z); }  // + right wing down
    double Speed() const { return velocity.Length(); }
    double Fuel() const { return model.ResourceTotal(vessel::Resource::RP1); }
};

}  // namespace airplanetest
