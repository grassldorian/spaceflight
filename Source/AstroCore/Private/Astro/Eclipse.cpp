#include "Astro/Eclipse.h"

#include "Astro/Constants.h"

#include <algorithm>
#include <cmath>

namespace astro {

double VisibleShare(double disc, double cover, double separation) {
    if (disc <= 0.0) {
        return separation < cover ? 0.0 : 1.0;
    }
    if (separation >= disc + cover) {
        return 1.0;
    }
    if (separation <= std::abs(cover - disc)) {
        return cover >= disc ? 0.0 : 1.0 - (cover * cover) / (disc * disc);
    }
    // The lens two circles share.
    const double d = separation, r = disc, c = cover;
    const double a = std::acos(std::clamp((d * d + r * r - c * c) / (2.0 * d * r), -1.0, 1.0));
    const double b = std::acos(std::clamp((d * d + c * c - r * r) / (2.0 * d * c), -1.0, 1.0));
    const double lens = r * r * (a - 0.5 * std::sin(2.0 * a)) + c * c * (b - 0.5 * std::sin(2.0 * b));
    return std::clamp(1.0 - lens / (kPi * r * r), 0.0, 1.0);
}

double SunShare(BodyId occluder, const Vec3d& point, double t) {
    const Vec3d toSun = -point;
    const Vec3d toBody = BodyStateHeliocentric(occluder, t).position - point;
    const double distance = toBody.Length();
    const double radius = GetBody(occluder).meanRadius;
    if (distance <= radius) {
        return 0.0;
    }
    return VisibleShare(std::asin(std::min(GetBody(BodyId::Sun).meanRadius / toSun.Length(), 1.0)), std::asin(radius / distance),
                        AngleBetween(toSun, toBody));
}

namespace {

// How far the target's centre is from the axis of the occluder's shadow; its whole distance on
// the sunward side, where no shadow reaches it.
double Miss(BodyId occluder, BodyId target, double t) {
    const Vec3d axis = BodyStateHeliocentric(occluder, t).position.Normalized();
    const Vec3d v = BodyStateRelativeTo(target, occluder, t).position;
    const double along = Dot(v, axis);
    return along > 0.0 ? (v - axis * along).Length() : v.Length();
}

}  // namespace

std::optional<EclipseEvent> FindEclipse(BodyId occluder, BodyId target, double startTime, double days, double maxMiss) {
    const double step = 0.25 * kSecondsPerDay;
    const double radius = GetBody(target).meanRadius;
    double before = Miss(occluder, target, startTime - step), here = Miss(occluder, target, startTime);
    for (double t = startTime; t < startTime + days * kSecondsPerDay; t += step) {
        const double after = Miss(occluder, target, t + step);
        if (here <= before && here <= after && here < 60.0 * radius) {
            double low = t - step, high = t + step;
            for (int i = 0; i < 60; ++i) {
                const double a = low + (high - low) / 3.0, b = high - (high - low) / 3.0;
                if (Miss(occluder, target, a) < Miss(occluder, target, b)) {
                    high = b;
                } else {
                    low = a;
                }
            }
            EclipseEvent event;
            event.time = 0.5 * (low + high);
            event.miss = Miss(occluder, target, event.time);
            if (event.time >= startTime && event.miss < maxMiss * radius) {
                const Vec3d centre = BodyStateHeliocentric(target, event.time).position;
                const Vec3d from = BodyStateHeliocentric(occluder, event.time).position;
                const Vec3d axis = from.Normalized();
                const Vec3d v = from - centre;
                const Vec3d offset = v - axis * Dot(v, axis);
                event.ground = offset - axis * std::sqrt(std::max(radius * radius - offset.LengthSquared(), 0.0));  // the sunward side
                event.share = SunShare(occluder, centre + event.ground, event.time);
                return event;
            }
        }
        before = here;
        here = after;
    }
    return std::nullopt;
}

}  // namespace astro
