// Shared helpers for the AstroCore tests.
#pragma once

#include "Astro/Vec3d.h"

#include <cstdint>

namespace astrotest {

// Small deterministic RNG (xorshift64*) so test inputs are reproducible.
class Rng {
public:
    explicit Rng(uint64_t seed) : state_(seed ? seed : 0x9E3779B97F4A7C15ull) {}

    uint64_t Next() {
        state_ ^= state_ >> 12;
        state_ ^= state_ << 25;
        state_ ^= state_ >> 27;
        return state_ * 0x2545F4914F6CDD1Dull;
    }

    // Uniform in [lo, hi).
    double Uniform(double lo, double hi) {
        const double unit = static_cast<double>(Next() >> 11) * (1.0 / 9007199254740992.0);
        return lo + (hi - lo) * unit;
    }

    astro::Vec3d UnitVector() {
        for (;;) {
            const astro::Vec3d v{Uniform(-1.0, 1.0), Uniform(-1.0, 1.0), Uniform(-1.0, 1.0)};
            const double len2 = v.LengthSquared();
            if (len2 > 1e-4 && len2 <= 1.0) {
                return v.Normalized();
            }
        }
    }

private:
    uint64_t state_;
};

inline double RelativeError(const astro::Vec3d& actual, const astro::Vec3d& expected) {
    return (actual - expected).Length() / expected.Length();
}

}  // namespace astrotest
