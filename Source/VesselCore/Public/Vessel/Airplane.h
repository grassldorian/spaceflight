// VesselCore: flies the parts that have an airframe: lift, drag, stall, jet thrust and wheels.
//
// Wings are cut into strips, each with a horseshoe vortex, so that every strip feels the others:
// that gives the lift of any plan, the drag that comes with it, the wash on the tail and, as every
// strip sees the craft's own turning, its damping. What the air does when it lets go of a strip is
// laid over it.
//
// Planes swing quickly and their legs are stiff, so a frame is cut into short steps over the
// motion it will make, and the frame's average acceleration is handed to the rigid body.
//
// Inside, the usual axes of flight are used: x ahead, y right, z down.
#pragma once

#include "Vessel/Airframe.h"
#include "Vessel/VesselApi.h"
#include "Vessel/VesselModel.h"

#include "Astro/Vec3d.h"

#include <functional>
#include <vector>

namespace vessel {

struct AirplaneControls {
    double pitch = 0.0;       // -1..1, + nose up
    double roll = 0.0;        // + right wing down
    double yaw = 0.0;         // + nose right
    double trim = 0.0;        // -1..1, added to the pitch without the stability help
    double throttle = 0.0;    // 0..1; above Airplane::kReheat the afterburner is lit
    double flaps = 0.0;       // 0..1
    double airBrake = 0.0;    // 0..1
    double wheelBrake = 0.0;  // 0..1
    bool parkingBrake = false;
    bool assist = true;       // the stick asks for load and turning, and the plane stays inside its limits
};

struct AirplaneAir {
    double density = 0.0;     // kg/m^3
    double pressure = 0.0;    // Pa
    double temperature = 288.15;
    double speedOfSound = 340.0;
    bool oxygen = true;       // jets need it
};

struct GroundPlane {
    astro::Vec3d point;       // craft space
    astro::Vec3d normal;      // out of the ground
    double grip = 1.0;        // 1 concrete, less on grass
    double drag = 0.0;        // rolling drag on top of the tyre's own (soft ground)
    bool solid = true;        // false: water or nothing
};
// The ground below a point in craft space.
using GroundProbe = std::function<GroundPlane(const astro::Vec3d&)>;

struct AirplaneMotion {
    astro::Vec3d velocity;         // of the centre of mass through the air and over the ground, craft space, m/s
    astro::Vec3d angularVelocity;  // craft space, rad/s
    astro::Vec3d gravity;          // craft space, m/s^2
};

struct AirplaneReadings {
    double speed = 0.0;            // m/s through the air
    double equivalentSpeed = 0.0;  // m/s that would push as hard at sea level
    double mach = 0.0;
    double angleOfAttack = 0.0;    // rad
    double sideslip = 0.0;         // rad, + wind from the right
    double load = 0.0;             // g along the craft's own up
    double lift = 0.0, drag = 0.0; // N
    double thrust = 0.0;           // N
    double stalled = 0.0;          // the share of the wings the air has let go of
    double massFlow = 0.0;         // kg/s
    int wheelsDown = 0;            // on the ground
    double wheelSlip = 0.0;        // m/s the tyres slide
};

struct AirplaneStep {
    astro::Vec3d acceleration;         // m/s^2, the frame's average without gravity, craft space
    astro::Vec3d angularAcceleration;  // rad/s^2
    AirplaneReadings readings;
    bool legBroken = false;            // came down too hard
    double touchdown = 0.0;            // m/s straight down as a main wheel met the ground (0: it didn't)
};

// Where the moving parts are.
struct AirplaneState {
    double elevator = 0.0;   // rad, trailing edge down
    double aileron = 0.0;    // rad, the left one's trailing edge down (rolls right)
    double rudder = 0.0;     // rad, trailing edge right (nose right)
    double flap = 0.0;       // 0..1
    double slat = 0.0;       // 0..1
    double airBrake = 0.0;   // 0..1
    double spool = 0.0;      // the jet's speed: 0 idle .. 1 full
    double reheat = 0.0;     // 0..1
    double steer = 0.0;      // rad, + right
    struct Wheel {
        double give = 0.0;       // m
        double turned = 0.0;     // rad
        double alongStretch = 0.0, sideStretch = 0.0;  // m, how the tyre is pulled out of shape
        double load = 0.0;       // N
        double spin = 0.0;       // rad/s
        double slide = 0.0;      // m/s
        bool touching = false;
    };
    std::vector<Wheel> wheels;
};

class Airplane {
public:
    static constexpr double kReheat = 0.90;   // throttle the afterburner lights at
    static constexpr double kDryFull = 0.86;  // throttle of full thrust without it

    VESSELCORE_API static bool Is(const VesselModel& model);
    // Takes over the craft's wings, wheels and jets; again whenever its parts change.
    VESSELCORE_API void Build(const VesselModel& model);

    // One frame. Moves the surfaces, burns fuel. gearDeploy: 0 up .. 1 down.
    VESSELCORE_API AirplaneStep Step(VesselModel& model, const AirplaneMotion& motion, const AirplaneAir& air, const GroundProbe& ground,
                                     const AirplaneControls& controls, double gearDeploy, double dt);

    // The air's force and torque about the centre of mass (craft space), surfaces as they are.
    VESSELCORE_API void AirLoads(const VesselModel& model, const AirplaneMotion& motion, const AirplaneAir& air, double gearDeploy,
                                 astro::Vec3d& force, astro::Vec3d& torque, AirplaneReadings* readings = nullptr);

    const AirplaneState& State() const { return state_; }
    AirplaneState& MutableState() { return state_; }

    struct Wheel {
        WheelModule module;
        int part = 0;
        bool right = false;
        astro::Vec3d contact;  // craft space, with its usual load
        astro::Vec3d leg;      // the way it gives, craft space
    };
    const std::vector<Wheel>& Wheels() const { return wheels_; }
    // How far this surface is turned now (rad), as the model shows it. Trailing edge down (slats: out;
    // rudders: trailing edge right).
    double Deflection(const ControlSurface& surface, bool right) const { return Deflection(state_, surface, right); }
    VESSELCORE_API static double Deflection(const AirplaneState& state, const ControlSurface& surface, bool right);
    // The line it turns about (part space): turning by its deflection round `axis` moves it the way Deflection says.
    struct Hinge {
        astro::Vec3d point, axis;
    };
    VESSELCORE_API static Hinge HingeOf(const WingModule& wing, const ControlSurface& surface, bool right);
    double WingArea() const { return wingArea_; }
    double Span() const { return span_; }
    double MeanChord() const { return meanChord_; }
    const AirframeModule& Limits() const { return limits_; }

    // Thrust of a jet (N) and the fuel it burns (kg/s).
    VESSELCORE_API static double JetThrust(const JetModule& jet, const AirplaneAir& air, double mach, double spool, double reheat, double* use = nullptr);

private:
    struct Moving {
        ControlSurface surface;
        double share = 0.0;   // of the strip's width
        double effect = 0.0;  // how much of its turning counts as the strip's
    };
    struct Strip {
        astro::Vec3d a, b;    // the vortex, at a quarter of the chord (left to right, or top to bottom)
        astro::Vec3d quarter, check;
        astro::Vec3d normal;  // up, or right
        double chord = 0.0, area = 0.0;
        double maxLift = 1.0, friction = 0.0;
        bool right = false;
        std::vector<Moving> moving;
    };
    struct Loads {
        astro::Vec3d force, moment;  // flight axes, about the centre of mass
    };
    struct Jet {
        JetModule module;
        int part = 0;
        astro::Vec3d point, direction;  // flight axes
    };
    struct Reach {  // rad, rad/s
        double elevatorUp = 0.0, elevatorDown = 0.0, aileron = 0.0, rudder = 0.0, steer = 0.0;
        double elevatorRate = 1.0, aileronRate = 1.5, rudderRate = 1.2;
    };

    Loads Air(const astro::Vec3d& velocity, const astro::Vec3d& rates, const AirplaneAir& air, double gearDeploy, double height,
              const AirplaneState& state, AirplaneReadings* readings) const;
    // Stability help: how fast it should start turning (rad/s^2, flight axes). load: g now; wingLoad: the most g the wings can make here.
    astro::Vec3d WantedTurning(const AirplaneControls& controls, const astro::Vec3d& velocity, const astro::Vec3d& rates, const astro::Vec3d& gravity,
                               double load, double wingLoad) const;

    std::vector<Strip> strips_;
    std::vector<double> inverse_;     // of the strips' wash on each other's check points
    std::vector<astro::Vec3d> wash_;  // at their quarter points
    std::vector<Wheel> wheels_;
    std::vector<Jet> jets_;
    AirframeModule limits_;
    Reach reach_;
    astro::Vec3d balance_;            // centre of mass, flight axes
    double wingArea_ = 1.0, span_ = 1.0, meanChord_ = 1.0;
    double slopeSweep_ = 0.0;         // the tangent of the sweep at half the chord, squared
    AirplaneState state_;
    double airborne_ = 0.0;           // s since the main wheels left the ground
};

}  // namespace vessel
