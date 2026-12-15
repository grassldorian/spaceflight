#include "Vessel/Airplane.h"

#include "Astro/Constants.h"

#include <algorithm>
#include <cmath>

namespace vessel {

using astro::Cross;
using astro::Dot;
using astro::Mat3d;
using astro::Quatd;
using astro::Vec3d;

namespace {

constexpr double kStep = 1.0 / 240.0;  // s
constexpr double kDeg = astro::kPi / 180.0;
constexpr double kPoints = 60.0;       // spans behind the craft the trailing vortices reach

// Craft space (x down, y left, z ahead) and flight axes (x ahead, y right, z down): the same turn both ways.
Vec3d ToFlight(const Vec3d& v) { return {v.z, -v.y, v.x}; }
Vec3d ToCraft(const Vec3d& v) { return {v.z, -v.y, v.x}; }

double Smooth(double from, double to, double x) {
    const double t = std::clamp((x - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}
double Mix(double a, double b, double t) { return a + (b - a) * t; }
double Toward(double value, double target, double step) { return value + std::clamp(target - value, -step, step); }
double Sign(double x) { return x < 0.0 ? -1.0 : 1.0; }

// Velocity at p from a straight vortex a -> b of strength 1; within `core` of it, it fades.
Vec3d Vortex(const Vec3d& p, const Vec3d& a, const Vec3d& b, double core) {
    const Vec3d r1 = p - a, r2 = p - b, r0 = b - a;
    const double l1 = r1.Length(), l2 = r2.Length();
    if (l1 < 1e-9 || l2 < 1e-9) {
        return {};
    }
    const Vec3d c = Cross(r1, r2);
    return c * (Dot(r0, r1 / l1 - r2 / l2) / (4.0 * astro::kPi * (c.LengthSquared() + core * core * r0.LengthSquared())));
}

// The share of a change of angle that a moving piece of the chord makes (thin aerofoil theory).
double FlapEffect(double chord) {
    if (chord >= 0.999) {
        return 1.0;
    }
    const double t = std::acos(std::clamp(2.0 * chord - 1.0, -1.0, 1.0));
    return 1.0 - (t - std::sin(t)) / astro::kPi;
}

// Big angles do less: the air no longer follows the hinge.
double Followed(double angle) { return angle * (0.88 - 0.36 * std::min(std::fabs(angle) / 0.7, 1.0)); }

// What the speed of sound does to the drag.
double WaveDrag(double mach) {
    if (mach < 0.85) {
        return 1.0;
    }
    return mach < 1.08 ? 1.0 + 1.25 * Smooth(0.85, 1.08, mach) : 1.7 + 0.55 * std::exp(-(mach - 1.08) / 0.6);
}

Vec3d Solve(const Mat3d& a, const Vec3d& b) {
    const Vec3d c0 = a.Column(0), c1 = a.Column(1), c2 = a.Column(2);
    const double det = Dot(c0, Cross(c1, c2));
    if (std::fabs(det) < 1e-12) {
        return {};
    }
    return {Dot(b, Cross(c1, c2)) / det, Dot(c0, Cross(b, c2)) / det, Dot(c0, Cross(c1, b)) / det};
}

// Of an n x n matrix, rows first.
std::vector<double> Inverse(std::vector<double> a, int count) {
    const size_t n = static_cast<size_t>(count);
    std::vector<double> inverse(n * n, 0.0);
    for (size_t i = 0; i < n; ++i) {
        inverse[i * n + i] = 1.0;
    }
    for (size_t c = 0; c < n; ++c) {
        size_t pivot = c;
        for (size_t r = c + 1; r < n; ++r) {
            if (std::fabs(a[r * n + c]) > std::fabs(a[pivot * n + c])) {
                pivot = r;
            }
        }
        for (size_t k = 0; k < n && pivot != c; ++k) {
            std::swap(a[c * n + k], a[pivot * n + k]);
            std::swap(inverse[c * n + k], inverse[pivot * n + k]);
        }
        const double d = a[c * n + c];
        if (std::fabs(d) < 1e-14) {
            continue;
        }
        for (size_t k = 0; k < n; ++k) {
            a[c * n + k] /= d;
            inverse[c * n + k] /= d;
        }
        for (size_t r = 0; r < n; ++r) {
            const double f = r == c ? 0.0 : a[r * n + c];
            for (size_t k = 0; k < n && f != 0.0; ++k) {
                a[r * n + k] -= f * a[c * n + k];
                inverse[r * n + k] -= f * inverse[c * n + k];
            }
        }
    }
    return inverse;
}

Vec3d Mirrored(const Vec3d& point, bool right) { return {point.x, right ? -point.y : point.y, point.z}; }

}  // namespace

bool Airplane::Is(const VesselModel& model) {
    for (int i = 0; i < model.PartCount(); ++i) {
        if (model.Definition(i).airframe) {
            return true;
        }
    }
    return false;
}

void Airplane::Build(const VesselModel& model) {
    strips_.clear();
    wheels_.clear();
    jets_.clear();
    reach_ = {};
    wingArea_ = span_ = 0.0;
    double chords = 0.0, sweeps = 0.0, total = 0.0;
    bool first = true;
    for (int p = 0; p < model.PartCount(); ++p) {
        const PartDefinition& definition = model.Definition(p);
        if (!definition.airframe) {
            continue;
        }
        const AirframeModule& frame = *definition.airframe;
        const CraftPart& part = model.GetCraft().parts[static_cast<size_t>(p)];
        auto place = [&part](const Vec3d& point, bool right) { return part.position + part.rotation.Rotate(Mirrored(point, right)); };
        if (first) {
            limits_ = frame;
            first = false;
        }
        for (const WingModule& wing : frame.wings) {
            bool tail = false;
            for (const ControlSurface& c : wing.controls) {
                if (c.kind == ControlKind::Elevator) {
                    tail = true;
                    reach_.elevatorUp = c.up * kDeg;
                    reach_.elevatorDown = c.down * kDeg;
                    reach_.elevatorRate = c.rate * kDeg;
                } else if (c.kind == ControlKind::Aileron) {
                    reach_.aileron = std::min(c.up, c.down) * kDeg;
                    reach_.aileronRate = c.rate * kDeg;
                } else if (c.kind == ControlKind::Rudder) {
                    reach_.rudder = std::min(c.up, c.down) * kDeg;
                    reach_.rudderRate = c.rate * kDeg;
                }
            }
            for (int i = 0; i < (wing.mirrored ? 2 : 1) * wing.strips; ++i) {
                const bool right = i >= wing.strips;
                const int k = i % wing.strips;
                const Vec3d root = ToFlight(place(wing.root, right)), tip = ToFlight(place(wing.tip, right));
                const Vec3d across{0.0, tip.y - root.y, tip.z - root.z};
                const double span = across.Length();
                if (span < 1e-3) {
                    continue;
                }
                // Left to right, or top to bottom for upright ones: its lift is then up, or to the right.
                const bool upright = std::fabs(across.z) > std::fabs(across.y);
                const bool outward = upright ? across.z > 0.0 : across.y > 0.0;
                // Narrower towards the tip, where the lift falls off.
                auto edge = [&wing](int at) {
                    const double t = static_cast<double>(at) / wing.strips;
                    return wing.strips > 2 ? 0.3 * t + 0.7 * std::sin(0.5 * astro::kPi * t) : t;
                };
                const double u0 = edge(k), u1 = edge(k + 1), middle = 0.5 * (u0 + u1);
                auto point = [&](double u, double back) { return root + (tip - root) * u - Vec3d{Mix(wing.rootChord, wing.tipChord, u) * back, 0.0, 0.0}; };
                Strip strip;
                strip.a = point(outward ? u0 : u1, 0.25);
                strip.b = point(outward ? u1 : u0, 0.25);
                strip.quarter = point(middle, 0.25);
                strip.check = point(middle, 0.75);
                const Vec3d along = across * ((outward ? 1.0 : -1.0) / span);
                strip.normal = {0.0, along.z, -along.y};
                strip.chord = Mix(wing.rootChord, wing.tipChord, middle);
                strip.area = strip.chord * (u1 - u0) * span;
                strip.maxLift = wing.maxLift;
                strip.friction = wing.friction;
                strip.right = right;
                for (const ControlSurface& surface : wing.controls) {
                    const double share = std::max(0.0, std::min(u1, surface.to) - std::max(u0, surface.from)) / (u1 - u0);
                    if (share > 0.0) {
                        strip.moving.push_back({surface, share, FlapEffect(surface.chord)});
                    }
                }
                if (!upright && !tail) {
                    const double sweep = (root.x - 0.5 * wing.rootChord - (tip.x - 0.5 * wing.tipChord)) / span;
                    wingArea_ += strip.area;
                    chords += strip.area * strip.chord;
                    sweeps += strip.area * sweep * sweep;
                    total += strip.area;
                    span_ = std::max({span_, 2.0 * std::fabs(tip.y), 2.0 * std::fabs(root.y)});
                }
                strips_.push_back(std::move(strip));
            }
        }
        for (const WheelModule& module : frame.wheels) {
            for (int side = 0; side < (module.mirrored ? 2 : 1); ++side) {
                wheels_.push_back({module, p, side == 1, place(module.contact, side == 1), part.rotation.Rotate({-1.0, 0.0, 0.0})});
                reach_.steer = std::max(reach_.steer, module.steer * kDeg);
            }
        }
        if (frame.jet) {
            jets_.push_back({*frame.jet, p, ToFlight(place(frame.jet->point, false)), ToFlight(part.rotation.Rotate({0.0, 0.0, 1.0}))});
        }
    }
    meanChord_ = wingArea_ > 0.0 ? chords / wingArea_ : 1.0;
    slopeSweep_ = total > 0.0 ? sweeps / total : 0.0;
    wingArea_ = std::max(wingArea_, 0.01);
    span_ = std::max(span_, 0.1);
    state_.wheels.resize(wheels_.size());

    const size_t n = strips_.size();
    std::vector<double> down(n * n);
    wash_.assign(n * n, {});
    const Vec3d far{-kPoints * span_, 0.0, 0.0};
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j < n; ++j) {
            const Strip& s = strips_[j];
            auto from = [&](const Vec3d& p, bool bound) {
                const double core = 0.10 / (kPoints * span_);  // 10 cm
                const Vec3d trail = Vortex(p, s.a + far, s.a, core) + Vortex(p, s.b, s.b + far, core);
                return bound ? trail + Vortex(p, s.a, s.b, 0.02) : trail;
            };
            down[i * n + j] = Dot(from(strips_[i].check, true), strips_[i].normal);
            wash_[i * n + j] = from(strips_[i].quarter, i != j);
        }
    }
    inverse_ = Inverse(std::move(down), static_cast<int>(n));
}

double Airplane::Deflection(const AirplaneState& state, const ControlSurface& surface, bool right) {
    const double side = right ? -1.0 : 1.0;
    const double up = surface.up * kDeg, down = surface.down * kDeg;
    switch (surface.kind) {
    case ControlKind::Elevator:
        return std::clamp(state.elevator + side * surface.rollShare * state.aileron, -up, down);
    case ControlKind::Aileron:
        return std::clamp(side * state.aileron + surface.flapShare * state.flap * down, -up, down);
    case ControlKind::Flap:
        return state.flap * down;
    case ControlKind::Slat:
        return state.slat * down;
    case ControlKind::Rudder:
        return std::clamp(state.rudder - side * 0.8 * up * state.airBrake, -up, down);
    }
    return 0.0;
}

Airplane::Hinge Airplane::HingeOf(const WingModule& wing, const ControlSurface& surface, bool right) {
    const bool whole = surface.chord >= 1.0, slat = surface.kind == ControlKind::Slat;
    const double q = whole ? 0.55 : slat ? surface.chord : 1.0 - surface.chord;  // along the chord, from the leading edge
    auto at = [&](double s) {
        Vec3d p = wing.root + (wing.tip - wing.root) * s;
        p.z -= Mix(wing.rootChord, wing.tipChord, s) * q;
        p.y = right ? -p.y : p.y;
        return p;
    };
    Hinge hinge;
    hinge.point = at(surface.from);
    hinge.axis = whole ? Vec3d{0.0, 1.0, 0.0} : (at(surface.to) - hinge.point).Normalized();
    // Trailing edges go down round an axis that points right, slats out round one that points left, rudders right round one that points up.
    const double wrong = surface.kind == ControlKind::Rudder ? hinge.axis.x : slat ? -hinge.axis.y : hinge.axis.y;
    if (wrong > 0.0) {
        hinge.axis = hinge.axis * -1.0;
    }
    return hinge;
}

Airplane::Loads Airplane::Air(const Vec3d& velocity, const Vec3d& rates, const AirplaneAir& air, double gearDeploy, double height, const AirplaneState& state,
                              AirplaneReadings* readings) const {
    Loads loads;
    const double speed = velocity.Length();
    if (speed < 0.3 || air.density <= 1e-9) {
        return loads;
    }
    const double mach = air.speedOfSound > 0.0 ? speed / air.speedOfSound : 0.0;
    const double wave = WaveDrag(mach);
    const double trailing = 1.0 - 0.5 * Smooth(0.95, 1.25, mach);  // in supersonic flow a flap only changes what lies behind its hinge

    // How much more lift than in slow air or, well above the speed of sound, less.
    const double ratio = span_ * span_ / wingArea_;
    auto bottom = [&](double m2) { return 2.0 + std::sqrt(4.0 + ratio * ratio * std::max(1.0 - m2 + slopeSweep_, 0.02)); };
    double stronger = bottom(0.0) / bottom(std::min(mach * mach, 0.9));
    if (mach > 0.95) {
        const double slow = 2.0 * astro::kPi * ratio / bottom(0.0);
        const double fast = std::min(1.3, 4.0 / std::sqrt(std::max(mach * mach - 1.0, 0.05)) / slow);
        stronger = Mix(stronger, fast, Smooth(0.95, 1.15, mach));
    }
    const double cost = 0.035 + 0.12 * Smooth(0.95, 1.2, mach);  // drag that comes with the lift, on top of the wash
    const double back = 0.17 * Smooth(0.88, 1.25, mach);  // of the chord the lift has moved back
    const double near = height > 0.0 ? std::pow(16.0 * height / span_, 2.0) : 1e9;
    const double open = near / (1.0 + near);  // 1 high up, less close to the ground, where the wash can't go down
    stronger *= 1.0 + 0.6 * (1.0 - open);

    struct Flow {
        double across = 0.0, along = 0.0, aft = 0.0;  // m/s: from below, back along the chord, and its size
        double turned = 0.0;    // rad the strip counts as turned by what moves on it
        double flaps = 0.0;     // rad of it from flaps, whose lift sits further back
        double flapDrag = 0.0;
        double limit = 1.0;     // most lift
        double loose = 0.0;     // 1: the air has let go
        double vortex = 0.0;    // m^2/s
    };
    const size_t n = strips_.size();
    static thread_local std::vector<Flow> flows;
    flows.assign(n, {});
    static thread_local std::vector<double> bound;
    bound.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const Strip& s = strips_[i];
        Flow& f = flows[i];
        const Vec3d at = -(velocity + Cross(rates, s.check - balance_));
        f.aft = -at.x;
        f.along = std::fabs(at.x);
        f.across = Dot(at, s.normal);
        f.limit = s.maxLift;
        for (const Moving& moving : s.moving) {
            if (moving.surface.kind == ControlKind::Slat) {
                f.limit += 0.32 * state.slat * moving.share;
                f.flapDrag += 0.006 * state.slat * moving.share;
                continue;
            }
            double angle = Deflection(state, moving.surface, s.right);
            if (moving.surface.kind == ControlKind::Rudder) {
                angle = -angle;  // trailing edge right pushes the tail left
            }
            if (moving.surface.chord >= 0.999) {
                f.turned += angle * moving.share;
                continue;
            }
            const double turned = moving.effect * Followed(angle) * moving.share * trailing;
            f.turned += turned;
            f.flaps += turned;
            f.limit += 2.4 * std::max(turned, 0.0);
            f.flapDrag += 0.9 * moving.surface.chord * std::sin(angle) * std::sin(angle) * moving.share;
        }
        f.across += f.along * f.turned;
        bound[i] = -f.across;
    }
    double flat = 0.0, stalled = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const Strip& s = strips_[i];
        Flow& f = flows[i];
        const double* row = &inverse_[i * n];
        for (size_t j = 0; j < n; ++j) {
            f.vortex += row[j] * bound[j];
        }
        // Where a strip is asked for more than it can give, the air lets go.
        const double along = std::max(f.along, 0.05 * speed);
        const double limit = std::max(f.limit * (1.0 - 0.2 * Smooth(0.7, 1.0, mach)), 0.05);
        const double asked = 2.0 * f.vortex * stronger / (along * s.chord);
        const double x = std::fabs(asked) / limit;
        f.loose = f.aft < 0.0 ? 1.0 : Smooth(1.15, 2.2, x);
        f.vortex = Sign(asked) * (x < 0.8 ? x : 0.8 + 0.2 * std::tanh((x - 0.8) / 0.2)) * limit * 0.5 * along * s.chord * (1.0 - f.loose);
        if (std::fabs(s.normal.z) > 0.5) {
            flat += s.area;
            stalled += s.area * f.loose;
        }
    }
    auto push = [&](const Vec3d& force, const Vec3d& at) {
        loads.force += force;
        loads.moment += Cross(at - balance_, force);
    };
    for (size_t i = 0; i < n; ++i) {
        const Strip& s = strips_[i];
        const Flow& f = flows[i];
        Vec3d at = -(velocity + Cross(rates, s.quarter - balance_));
        const double here = std::max(at.Length(), 0.1);
        const double q = 0.5 * air.density * here * here * s.area;
        const Vec3d wind = at / here;
        const Vec3d* row = &wash_[i * n];
        Vec3d induced;
        for (size_t j = 0; j < n; ++j) {
            induced += row[j] * flows[j].vortex;
        }
        at += induced * open;
        const Vec3d centre = s.quarter - Vec3d{back * s.chord, 0.0, 0.0};
        const double lift = 2.0 * f.vortex / (here * s.chord);
        push(Cross(at, s.b - s.a) * (air.density * f.vortex) + wind * (q * (s.friction * wave + f.flapDrag + cost * lift * lift)), centre);
        if (f.flaps != 0.0) {
            loads.moment += Cross(Vec3d{-0.17 * s.chord, 0.0, 0.0}, s.normal) * (q * 3.2 * f.flaps * (1.0 - 0.5 * f.loose));
        }
        if (f.loose > 0.0) {
            // A plate held into the wind.
            const double rise = std::sin(std::atan2(std::fabs(f.across), f.along));
            const double normal = 1.5 * rise / (0.35 + 0.9 * rise) * f.loose;
            const double behind = f.aft < 0.0 ? 0.5 - 0.2 * rise : 0.1 + 0.2 * rise;  // of the chord, from the quarter
            push(s.normal * (Sign(f.across) * q * normal), s.quarter - Vec3d{behind * s.chord, 0.0, 0.0});
        }
    }
    // The body, the wheels and the brake.
    const double q = 0.5 * air.density * speed * speed;
    const Vec3d wind = velocity * (-1.0 / speed);
    const Vec3d middle{balance_.x, 0.0, balance_.z};
    push(Vec3d{wind.x * std::fabs(wind.x) * limits_.dragArea * wave, wind.y * std::fabs(wind.y) * limits_.sideArea * 0.8,
             wind.z * std::fabs(wind.z) * limits_.topArea * 0.9} * q, middle);
    loads.moment += Vec3d{0.0, limits_.pitchVolume * velocity.x * velocity.z, -limits_.yawVolume * velocity.x * velocity.y} * air.density;
    push(wind * (q * limits_.gearDragArea * gearDeploy), middle + Vec3d{0.0, 0.0, 1.1});
    push(wind * (q * limits_.brakeDragArea * state.airBrake), middle);
    if (readings) {
        readings->speed = speed;
        readings->equivalentSpeed = speed * std::sqrt(air.density / 1.225);
        readings->mach = mach;
        readings->angleOfAttack = std::atan2(velocity.z, velocity.x);
        readings->sideslip = std::asin(std::clamp(velocity.y / speed, -1.0, 1.0));
        readings->drag = Dot(loads.force, wind);
        readings->lift = (loads.force - wind * readings->drag).Length() * Sign(-loads.force.z);
        readings->stalled = flat > 0.0 ? stalled / flat : 0.0;
    }
    return loads;
}

void Airplane::AirLoads(const VesselModel& model, const AirplaneMotion& motion, const AirplaneAir& air, double gearDeploy, Vec3d& force, Vec3d& torque,
                        AirplaneReadings* readings) {
    balance_ = ToFlight(model.ComputeMassProperties().centerOfMass);
    const Loads loads = Air(ToFlight(motion.velocity), ToFlight(motion.angularVelocity), air, gearDeploy, 0.0, state_, readings);
    force = ToCraft(loads.force);
    torque = ToCraft(loads.moment);
}

double Airplane::JetThrust(const JetModule& jet, const AirplaneAir& air, double mach, double spool, double reheat, double* use) {
    const double m = std::min(mach, 3.0);
    const double ram = 1.0 + 0.2 * m * m;
    const double warmth = air.temperature / 288.15 * ram;
    const double recovery = m > 1.0 ? std::max(0.2, 1.0 - 0.075 * std::pow(m - 1.0, 1.35)) : 1.0;
    const double push = air.pressure / 101325.0 * std::pow(ram, 3.5) * recovery;
    // Past a certain warmth of the air coming in, the engine has to hold back to stay cool.
    auto lapse = [&](double fall) { return warmth > jet.bestRatio ? std::max(0.0, 1.0 - fall * (warmth - jet.bestRatio) / warmth) : 1.0; };
    const double dry = jet.dryThrust * push * lapse(3.8) * (1.0 - 0.2 * std::min(m, 1.0)) * Mix(jet.idle, 1.0, std::clamp(spool, 0.0, 1.0));
    const double wet = std::max(0.0, jet.reheatThrust - jet.dryThrust) * push * lapse(2.6) * std::clamp(reheat, 0.0, 1.0);
    if (use) {
        // The afterburner's share, so that full reheat comes out at reheatUse.
        const double extra = jet.reheatThrust > jet.dryThrust ? (jet.reheatThrust * jet.reheatUse - jet.dryThrust * jet.dryUse) / (jet.reheatThrust - jet.dryThrust) : 0.0;
        *use = (dry * jet.dryUse + wet * extra) * std::sqrt(std::max(air.temperature, 100.0) / 288.15) * (1.0 + 0.35 * m);
    }
    return dry + wet;
}

Vec3d Airplane::WantedTurning(const AirplaneControls& controls, const Vec3d& velocity, const Vec3d& rates, const Vec3d& gravity, double load, double wingLoad) const {
    const double g0 = astro::kG0;
    const double speed = std::max(velocity.Length(), 1.0), v = std::max(speed, 45.0);
    const double angle = std::atan2(velocity.z, velocity.x), slide = std::asin(std::clamp(velocity.y / speed, -1.0, 1.0));
    const double g = std::max(gravity.Length(), 0.1), level = std::hypot(gravity.y, gravity.z);
    const double bank = std::atan2(gravity.y, gravity.z);
    const double climb = std::clamp(-Dot(velocity, gravity) / (speed * g), -1.0, 1.0);

    // Pitch: the stick asks for load. Let go, the plane keeps to its path, in a bank too; tilted far over
    // or pointing straight up, its nose just stays where it is.
    const double weight = (gravity.z * std::cos(angle) - gravity.x * std::sin(angle)) / g0;  // g it takes for the path not to turn
    const double held = std::sqrt(1.0 - climb * climb) / std::max(std::cos(bank), 0.5) * g / g0;
    const double loose = std::max(Smooth(50.0 * kDeg, 72.0 * kDeg, std::fabs(bank)), 1.0 - Smooth(0.2, 0.45, level / g));
    const double neutral = Mix(held, weight, loose);
    // (In slow flight all of the stick is what the wings can still give.)
    const double most = std::min(limits_.maxLoad, std::max(wingLoad, 1.15 * neutral)), least = std::max(limits_.minLoad, -0.5 * wingLoad);
    const double wanted = neutral + controls.pitch * std::max(controls.pitch > 0.0 ? most - neutral : neutral - least, 0.0);
    const double follow = g0 / v * (load - weight);  // rad/s at which its path turns
    double pitch = g0 / v * (wanted - weight) + 1.5 * g0 / v * (wanted - load);
    pitch = std::clamp(pitch, -25.0 * kDeg, 32.0 * kDeg);
    pitch = std::min(pitch, follow + 2.2 * (limits_.maxAngle * kDeg - angle));
    pitch = std::max(pitch, follow + 2.2 * (-8.0 * kDeg - angle));

    // Roll about the way it flies; the rudder keeps the wind from ahead, or puts it as far to the side as the pedals ask.
    const double fastest = std::min(limits_.rollRate * kDeg, 0.26 * speed / span_) * (1.0 - 0.55 * Smooth(0.45, 1.0, angle / (limits_.maxAngle * kDeg)));
    const double roll = controls.roll * fastest;
    const double slideWanted = -controls.yaw * 12.0 * kDeg * std::min(1.0, 120.0 / v);
    const double yaw = roll * std::tan(std::clamp(angle, -0.3, 0.5)) + gravity.y / v + 1.6 * (slide - slideWanted);
    return {7.0 * (roll - rates.x), 6.0 * (pitch - rates.y), 4.5 * (yaw - rates.z)};
}

AirplaneStep Airplane::Step(VesselModel& model, const AirplaneMotion& motion, const AirplaneAir& air, const GroundProbe& ground, const AirplaneControls& controls,
                            double gearDeploy, double dt) {
    AirplaneStep result;
    const MassProperties mass = model.ComputeMassProperties();
    if (dt <= 0.0 || mass.mass <= 0.0) {
        return result;
    }
    balance_ = ToFlight(mass.centerOfMass);
    const Mat3d turn = Mat3d::FromColumns(ToCraft({1.0, 0.0, 0.0}), ToCraft({0.0, 1.0, 0.0}), ToCraft({0.0, 0.0, 1.0}));
    const Mat3d inertia = turn.Transposed() * mass.inertia * turn;

    // velocity and moved go along the axes as they were at the start of the frame, rates along the craft's own.
    const Vec3d start = ToFlight(motion.velocity), startRates = ToFlight(motion.angularVelocity), gravity = ToFlight(motion.gravity);
    Vec3d velocity = start, rates = startRates, moved;
    Mat3d pose;

    struct Under {
        Vec3d point, normal;
        double grip = 1.0, drag = 0.0;
        bool solid = false;
    };
    std::vector<Under> under(wheels_.size());
    double height = 0.0;  // of the centre of mass, where there is ground (0: none near)
    for (size_t i = 0; i < wheels_.size() && ground; ++i) {
        const GroundPlane plane = ground(wheels_[i].contact);
        under[i] = {ToFlight(plane.point) - balance_, ToFlight(plane.normal), plane.grip, plane.drag, plane.solid};
        if (plane.solid && height <= 0.0) {
            height = std::max(0.5, -Dot(under[i].point, under[i].normal));
        }
    }
    const bool legsOut = gearDeploy > 0.98;
    const double heavy = mass.mass * astro::kG0;
    const int steps = std::max(1, static_cast<int>(std::ceil(dt / kStep - 1e-6)));
    const double h = dt / steps;

    // What each surface does now: rad/s^2 per rad, columns aileron, elevator, rudder.
    Mat3d effect;
    const bool flying = start.Length() > 12.0 && air.density > 1e-4;
    if (flying && controls.assist) {
        const Vec3d base = Air(start, rates, air, gearDeploy, height, state_, nullptr).moment;
        Vec3d columns[3];
        for (int k = 0; k < 3; ++k) {
            AirplaneState trial = state_;
            double& value = k == 0 ? trial.aileron : k == 1 ? trial.elevator : trial.rudder;
            const double e = value > 0.0 ? -0.06 : 0.06;
            value += e;
            columns[k] = Solve(inertia, (Air(start, rates, air, gearDeploy, height, trial, nullptr).moment - base) / e);
        }
        effect = Mat3d::FromColumns(columns[0], columns[1], columns[2]);
    }

    AirplaneReadings& readings = result.readings;
    double burnt = 0.0, loadSum = 0.0;
    for (int step = 0; step < steps; ++step) {
        const Mat3d toBody = pose.Transposed();
        const Vec3d here = toBody * velocity, weight = toBody * gravity;
        const double speed = here.Length();
        const double mach = air.speedOfSound > 0.0 ? speed / air.speedOfSound : 0.0;

        // --- Jets
        Vec3d force, moment;
        readings.thrust = readings.massFlow = 0.0;
        if (!jets_.empty()) {
            const double dry = std::clamp(controls.throttle / kDryFull, 0.0, 1.0);
            const double wet = controls.throttle > kReheat ? 0.3 + 0.7 * std::min((controls.throttle - kReheat) / (1.0 - kReheat), 1.0) : 0.0;
            const double quick = 1.5 / std::max(jets_.front().module.spoolTime, 0.1);
            state_.spool = Toward(state_.spool, dry, h * quick * (dry > state_.spool ? 0.25 + 0.75 * state_.spool : 1.0));
            state_.reheat = Toward(state_.reheat, state_.spool > 0.92 ? wet : 0.0, h * 1.6);
        }
        for (const Jet& jet : jets_) {
            const CraftPart& part = model.GetCraft().parts[static_cast<size_t>(jet.part)];
            if (part.activated && !part.flamedOut && air.oxygen) {
                double use = 0.0;
                const double thrust = JetThrust(jet.module, air, mach, state_.spool, state_.reheat, &use);
                force += jet.direction * thrust;
                moment += Cross(jet.point - balance_, jet.direction * thrust);
                readings.thrust += thrust;
                readings.massFlow += use;
            }
        }
        burnt += readings.massFlow * h;

        // --- Air
        const Loads loads = Air(here, rates, air, gearDeploy, height, state_, &readings);
        force += loads.force;
        moment += loads.moment;

        // --- Wheels
        readings.wheelsDown = 0;
        readings.wheelSlip = 0.0;
        int mains = 0;
        for (size_t i = 0; i < wheels_.size(); ++i) {
            const WheelModule& module = wheels_[i].module;
            AirplaneState::Wheel& wheel = state_.wheels[i];
            const bool before = wheel.touching;
            wheel.touching = false;
            wheel.load = wheel.slide = 0.0;
            const Vec3d up = ToFlight(wheels_[i].leg);
            const Vec3d hanging = ToFlight(wheels_[i].contact) - balance_ - up * module.give;
            const Vec3d normal = toBody * under[i].normal;
            const double lean = Dot(up, normal);
            double give = 0.0;
            if (legsOut && under[i].solid && lean > 0.3) {
                give = Dot(toBody * (under[i].point - moved) - hanging, normal) / lean;
            }
            if (give <= 0.0) {
                wheel.give = Toward(wheel.give, 0.0, h * 1.5);
                wheel.alongStretch = wheel.sideStretch = 0.0;
                wheel.spin *= 1.0 - 0.1 * h;
                wheel.turned = std::fmod(wheel.turned + wheel.spin * h, 2.0 * astro::kPi);
                continue;
            }
            const Vec3d contact = hanging + up * give;
            const Vec3d v = here + Cross(rates, contact);
            const double closing = -Dot(v, normal) / lean;
            if (!before && module.steer == 0.0) {
                result.touchdown = std::max(result.touchdown, closing);
            }
            result.legBroken |= closing > module.breakSpeed && give > 0.6 * module.travel;
            const double stiffness = module.load / module.give;
            const double damping = 2.0 * module.damping * std::sqrt(stiffness * module.load / astro::kG0);
            double n = stiffness * give + damping * closing * std::min(1.0, give / 0.04) * (closing < 0.0 ? 1.3 : 0.8);
            n = std::max(n + 8.0 * stiffness * std::max(give - module.travel, 0.0), 0.0);
            wheel.give = give;
            wheel.load = n;
            if (n <= 0.0) {
                continue;
            }
            wheel.touching = true;
            ++readings.wheelsDown;
            mains += module.steer == 0.0 ? 1 : 0;
            // The tyre is pulled out of shape until it grips or slides.
            const double steer = module.steer > 0.0 ? state_.steer : 0.0;
            Vec3d ahead{std::cos(steer), std::sin(steer), 0.0};
            ahead = (ahead - normal * Dot(ahead, normal)).Normalized();
            const Vec3d right = Cross(ahead, normal);
            const double along = Dot(v, ahead), across = Dot(v, right);
            const double grip = 0.85 * under[i].grip * n;
            const double spring = 22.0 * std::max(n, 0.2 * module.load);
            const double still = 1.2 * std::sqrt(spring * module.load / astro::kG0) / (1.0 + std::fabs(along));
            const double brake = std::max(controls.parkingBrake ? 1.0 : 0.0, std::clamp(controls.wheelBrake, 0.0, 1.0)) * module.brake * under[i].grip;
            const double hold = std::min(grip, (0.016 + under[i].drag + brake) * n);
            wheel.sideStretch = std::clamp(wheel.sideStretch + (across - std::fabs(along) * wheel.sideStretch / 0.35) * h, -grip / spring, grip / spring);
            wheel.alongStretch = std::clamp(wheel.alongStretch + along * h, -hold / spring, hold / spring);
            double lengthways = std::clamp(-(spring * wheel.alongStretch + still * along), -hold, hold);
            double sideways = std::clamp(-(spring * wheel.sideStretch + still * across), -grip, grip);
            const double both = std::hypot(lengthways, sideways);
            if (both > 0.98 * grip) {
                lengthways *= grip / both;
                sideways *= grip / both;
                wheel.slide = std::fabs(across);
                readings.wheelSlip = std::max(readings.wheelSlip, wheel.slide);
            }
            const Vec3d f = normal * n + ahead * lengthways + right * sideways;
            force += f;
            moment += Cross(contact, f);
            wheel.spin += (along / module.radius - wheel.spin) * std::min(1.0, h * 25.0);
            wheel.turned = std::fmod(wheel.turned + wheel.spin * h, 2.0 * astro::kPi);
        }
        airborne_ = mains > 0 ? 0.0 : airborne_ + h;

        const Vec3d turning = Solve(inertia, moment - Cross(rates, inertia * rates));

        // --- Surfaces. Without help, or on the wheels, the stick moves them.
        // (By itself it moves them less the harder the air pushes, or a finger's width would break the wings.)
        const double gentle = controls.assist ? 1.0 : std::clamp(5000.0 / std::max(0.5 * air.density * speed * speed, 1.0), 0.12, 1.0);
        const double pull = std::clamp(controls.assist ? controls.pitch : controls.pitch * gentle + controls.trim, -1.0, 1.0);
        double elevator = -pull * (pull > 0.0 ? reach_.elevatorUp : reach_.elevatorDown);
        double aileron = std::clamp(controls.roll, -1.0, 1.0) * reach_.aileron, rudder = std::clamp(controls.yaw, -1.0, 1.0) * reach_.rudder;
        if (controls.assist && flying) {
            if (height > 0.0 && elevator < 0.0) {
                // Not so far up on the wheels that the tail would hit the ground.
                const double nose = std::asin(std::clamp((toBody * under[0].normal).x, -1.0, 1.0));
                elevator *= std::clamp((13.0 * kDeg - nose) / (5.0 * kDeg), -0.3, 1.0);
            }
            elevator += std::clamp(0.9 * rates.y, -0.2, 0.2);
            // In the air they change by what is missing of the turning that is wanted, as far as they can do something about it.
            const double inAir = Smooth(0.05, 0.5, airborne_);
            if (inAir > 0.0) {
                const double angle = std::atan2(here.z, here.x);
                const double across = (force.x * std::sin(angle) - force.z * std::cos(angle)) / heavy;  // g that bend its path
                const Vec3d missing = WantedTurning(controls, here, rates, weight, across,
                    0.5 * air.density * speed * speed * wingArea_ * (1.2 + 0.25 * state_.flap) / heavy) - turning;
                Mat3d square = effect.Transposed() * effect;
                for (int k = 0; k < 3; ++k) {
                    square.m[k][k] += 0.05;
                }
                const Vec3d change = Solve(square, effect.Transposed() * missing);
                aileron = Mix(aileron, state_.aileron + std::clamp(change.x, -0.5, 0.5), inAir);
                elevator = Mix(elevator, state_.elevator + std::clamp(change.y, -0.5, 0.5), inAir);
                rudder = Mix(rudder, state_.rudder + std::clamp(change.z, -0.5, 0.5), inAir);
            }
        }
        state_.elevator = std::clamp(Toward(state_.elevator, elevator, reach_.elevatorRate * h), -reach_.elevatorUp, reach_.elevatorDown);
        state_.aileron = std::clamp(Toward(state_.aileron, aileron, reach_.aileronRate * h), -reach_.aileron, reach_.aileron);
        state_.rudder = std::clamp(Toward(state_.rudder, rudder, reach_.rudderRate * h), -reach_.rudder, reach_.rudder);
        // Flaps go in by themselves when the air pushes too hard; slats come out when the nose is high.
        const double flap = std::clamp(controls.flaps, 0.0, 1.0);
        state_.flap = Toward(state_.flap, flap * (1.0 - Smooth(140.0, 185.0, readings.equivalentSpeed)), 0.22 * h);
        const double high = speed > 12.0 ? Smooth(7.0 * kDeg, 13.0 * kDeg, std::atan2(here.z, here.x)) : 0.0;
        state_.slat = Toward(state_.slat, std::max(0.6 * flap, high) * (1.0 - Smooth(0.7, 0.95, mach)), 0.8 * h);
        state_.airBrake = Toward(state_.airBrake, std::clamp(controls.airBrake, 0.0, 1.0), 1.5 * h);
        state_.steer = Toward(state_.steer, std::clamp(controls.yaw, -1.0, 1.0) * reach_.steer / (1.0 + std::pow(speed / 9.0, 2.0)), 1.2 * h);

        // --- Move
        velocity += (pose * force / mass.mass + gravity) * h;
        rates += turning * h;
        moved += velocity * h;
        if (const double spinning = rates.Length(); spinning > 1e-12) {
            pose = pose * Quatd::FromAxisAngle(rates, spinning * h).ToMatrix();
        }
        loadSum -= force.z / heavy;
    }
    readings.load = loadSum / steps;

    // The fuel it took.
    for (const Jet& jet : jets_) {
        CraftPart& part = model.MutableCraft().parts[static_cast<size_t>(jet.part)];
        if (!part.activated || part.flamedOut) {
            continue;
        }
        const double need = burnt / static_cast<double>(jets_.size());
        const std::vector<int> sources = model.FuelSources(jet.part, Resource::RP1);
        auto tank = [&model](int s) -> double& { return model.MutableCraft().parts[static_cast<size_t>(s)].resources[static_cast<size_t>(Resource::RP1)]; };
        double there = 0.0;
        for (const int s : sources) {
            there += tank(s);
        }
        part.flamedOut = there <= need;
        for (const int s : sources) {
            tank(s) = there > need ? tank(s) * (1.0 - need / there) : 0.0;
        }
    }

    result.acceleration = ToCraft((velocity - start) / dt - gravity);
    result.angularAcceleration = ToCraft((pose * rates - startRates) / dt);
    return result;
}

}  // namespace vessel
