// AstroCore: drift-free accumulation of game time.
//
// Universal Time is ~1e9 s, where one double ulp is ~1.2e-7 s. Advancing it with
// plain UT += dt every frame rounds every step the same way, so the clock runs a
// few parts per million fast or slow. A free-fall reference frame would then
// move along its orbit at the wrong rate relative to physics, pushing a coasting
// vessel off its orbit by centimetres per second. Compensated (Kahan) summation
// keeps the accumulated time exact; the only rounding left is a non-accumulating
// +-6e-8 s when the value is read.
#pragma once

namespace astro {

class PreciseTime {
public:
    PreciseTime() = default;
    explicit PreciseTime(double seconds) : sum_(seconds) {}

    void Set(double seconds) {
        sum_ = seconds;
        compensation_ = 0.0;
    }

    void Add(double seconds) {
        const double y = seconds - compensation_;
        const double t = sum_ + y;
        compensation_ = (t - sum_) - y;
        sum_ = t;
    }

    double Seconds() const { return sum_ - compensation_; }

private:
    double sum_ = 0.0;
    double compensation_ = 0.0;
};

}  // namespace astro
