// WeatherCore: where the air over every place has come from in the last two days.
//
// Real cloud systems look the way they do because the wind has drawn them out: moist air from the
// tropics wound into the fronts of a low, dry polar air breaking in behind it, filaments, streaks.
// So the moisture pattern isn't noise at the place itself but noise at the place the air was then.
// The wind is a function of the time alone (the zonal winds, drifting eddies, the storms of the
// schedule), so every path can be followed back from any moment without keeping any state.
//
// Times are the calendar's seconds, distances those on a globe of Earth's size (WeatherModel.h).
#pragma once

#include "Astro/Vec3d.h"

#include <cstdint>
#include <vector>

namespace weather {

struct Storm;

// One parcel of air. Patterns are laid down every half day and last for a day: at any time two of
// them show, one coming and one going.
struct AirPath {
    astro::Vec3d from[2];     // the places (directions) where the air was when the two were laid down
    double weight[2] = {1.0, 0.0};
    int64_t pattern[2] = {0, 0};  // which ones: for the noise's seed
    double poleward = 0.0;    // degrees of latitude it has come towards its pole: such air rises and clouds over
    double front = 0.0;       // how much that differs from its neighbours': degrees per degree
    double windEast = 0.0;    // m/s, now
    double windNorth = 0.0;
};

class AirFlow {
public:
    static constexpr double kStep = 3.0 * 3600.0;     // s: of the paths
    static constexpr double kLevel = 6.0 * 3600.0;    // s: between the winds they read
    static constexpr int kLevels = 9;

    // storms: those at ut, at ut - kLevel and so on, kLevels times. declination: the Sun's, degrees.
    AirFlow(double ut, uint64_t seed, double declination, const std::vector<std::vector<Storm>>& storms);

    AirPath At(const astro::Vec3d& direction) const;

private:
    struct Wind {
        float x = 0.0f, y = 0.0f, z = 0.0f;  // rad/s along the ground, in the globe's frame
    };
    struct Cell {
        float from[2][3];
        float poleward;
        float front;
    };
    static astro::Vec3d WindAt(const std::vector<Wind>& grid, const astro::Vec3d& direction);

    std::vector<Cell> cells_;
    std::vector<Wind> wind_;  // now
    double weight_ = 0.0;
    int64_t pattern_ = 0;
};

}  // namespace weather
