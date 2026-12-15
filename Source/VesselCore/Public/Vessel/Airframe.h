// VesselCore: what makes a part fly like a plane: wings with their control surfaces, wheels,
// a jet, and where its weight sits. All of it in part space (+z ahead, +x down, +y left, m),
// so it follows the part wherever it is fitted. Airplane.h flies it.
#pragma once

#include "Astro/Vec3d.h"

#include <optional>
#include <string>
#include <vector>

namespace vessel {

enum class ControlKind : int {
    Elevator,  // pitch, and a share of the roll (rollShare)
    Aileron,   // roll; droops with the flaps (flapShare)
    Flap,
    Slat,      // at the leading edge: comes out with the angle to the air, and with the flaps
    Rudder,    // yaw; two of them open outwards as the air brake
};

struct ControlSurface {
    ControlKind kind = ControlKind::Aileron;
    double from = 0.0, to = 1.0;    // the part of the span it takes
    double chord = 0.25;            // the part of the chord that moves (1: the whole surface turns)
    double up = 25.0, down = 25.0;  // deg, as far as its trailing edge goes
    double rate = 80.0;             // deg/s
    double rollShare = 0.0;         // elevator
    double flapShare = 0.0;         // aileron
};

// A wing, tailplane or fin.
struct WingModule {
    std::string name;             // "wing": the model's moving pieces are called after it
    astro::Vec3d root, tip;       // where its leading edge starts and ends
    double rootChord = 1.0, tipChord = 1.0;
    int strips = 5;
    bool mirrored = false;        // there is one on either side (y and -y)
    double maxLift = 1.15;        // of the section, before the air lets go
    double friction = 0.0070;     // drag coefficient of the bare surface
    std::vector<ControlSurface> controls;
};

// A wheel on its leg. Its spring is set by how far it gives under the weight it is made for.
struct WheelModule {
    std::string name;             // "nose", "main"
    astro::Vec3d contact;         // the tyre's lowest point with that weight on it
    bool mirrored = false;
    double load = 40000.0;        // N
    double give = 0.15;           // m the leg has given then
    double travel = 0.38;         // m from hanging free to the stop
    double damping = 0.55;        // of the critical
    double radius = 0.33;
    double steer = 0.0;           // deg
    double brake = 0.0;           // friction its brake can use up
    double breakSpeed = 7.5;      // m/s straight down that breaks the leg
    // Going up, the leg turns about this point (the left one's, as with the rest).
    astro::Vec3d foldPoint, foldAxis;
    double foldAngle = 0.0;       // deg
    astro::Vec3d slide{-1.0, 0.0, 0.0};  // the way its foot goes as it gives, along the strut (as modelled; the spring itself works straight up)
};

// A lid over a wheel's bay, modelled open.
struct GearDoor {
    std::string name;
    astro::Vec3d point, axis;     // its hinge
    double angle = 90.0;          // deg it turns to shut
    bool mirrored = false;
};

// A turbofan with an afterburner.
struct JetModule {
    double dryThrust = 0.0;       // N, standing at sea level
    double reheatThrust = 0.0;    // N
    double idle = 0.04;           // of dryThrust
    double dryUse = 2.5e-5;       // kg/s per N
    double reheatUse = 5.2e-5;    // kg/s per N, all of it with the afterburner full on
    double spoolTime = 2.6;       // s from idle to full
    double bestRatio = 1.07;      // total temperature ratio up to which the thrust grows with the speed
    astro::Vec3d point;           // where it pushes
    double nozzleRadius = 0.35;
};

// Mass that sits away from the part's middle.
struct MassLump {
    double mass = 0.0;            // kg
    astro::Vec3d position;
    astro::Vec3d size;            // m, of the box it fills
};

struct AirframeModule {
    std::vector<WingModule> wings;
    std::vector<WheelModule> wheels;
    std::vector<GearDoor> doors;
    std::optional<JetModule> jet;
    std::vector<MassLump> masses;  // all of dryMass; empty: in the profile's middle
    MassLump fuel;                 // where the propellant is (its mass isn't used)
    std::optional<astro::Vec3d> eye;  // the pilot's, in a part with a cockpit
    // The head-up display's glass: its corners as the pilot sees them, lower left, lower right, upper right, upper left.
    std::vector<astro::Vec3d> hud;

    // The body between the wings
    double dragArea = 0.30;        // m^2, straight ahead
    double sideArea = 14.0;        // m^2 seen from the side, and
    double topArea = 6.0;          // from above without the wings
    double pitchVolume = 5.0;      // m^3 of body ahead of the wings, which wants to turn across the air,
    double yawVolume = 12.0;       // and of all of it seen from the side
    double gearDragArea = 0.55;    // m^2, wheels down
    double brakeDragArea = 1.3;    // m^2, air brake open
    double gearTime = 4.0;         // s from up to down

    // Limits the stability help keeps to
    double maxLoad = 8.0, minLoad = -3.0;  // g
    double maxAngle = 22.0;        // deg to the air
    double rollRate = 220.0;       // deg/s

    // What touches the ground when the wheels don't
    std::vector<astro::Vec3d> contacts;
};

}  // namespace vessel
