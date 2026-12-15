// AstroCore: game time. Universal Time (UT) in the game is double seconds
// since J2000.0 (2000-01-01 12:00). Game time is treated as TT throughout and
// leap seconds are ignored; the sub-minute difference to UTC is irrelevant for
// gameplay. Days are shorter than real ones (kSecondsPerDay); the clock still divides
// them into 24 hours, which therefore run faster than a stopwatch.
#pragma once

#include "Astro/AstroApi.h"
#include "Astro/Constants.h"

namespace astro {

struct CalendarDate {
    int year = 2000;
    int month = 1;   // 1-12
    int day = 1;     // 1-31
    int hour = 12;   // 0-23
    int minute = 0;  // 0-59
    double second = 0.0;
};

// Gregorian calendar date to Julian date (Meeus, Astronomical Algorithms ch. 7).
ASTROCORE_API double JulianDateFromCalendar(const CalendarDate& date);
ASTROCORE_API CalendarDate CalendarFromJulianDate(double julianDate);

ASTROCORE_API double SecondsSinceJ2000FromJulianDate(double julianDate);
ASTROCORE_API double JulianDateFromSecondsSinceJ2000(double seconds);

ASTROCORE_API double SecondsSinceJ2000FromCalendar(const CalendarDate& date);
ASTROCORE_API CalendarDate CalendarFromSecondsSinceJ2000(double seconds);

// The calendar's own seconds since J2000, 86400 a day: what the weather and the aurora count in.
inline double ClockSeconds(double ut) { return ut / kTimeScale; }

// Julian centuries since J2000, used by ephemeris rate terms.
ASTROCORE_API double JulianCenturiesSinceJ2000(double seconds);

}  // namespace astro
