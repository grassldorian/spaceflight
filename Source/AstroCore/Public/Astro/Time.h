// AstroCore: game time. Universal Time (UT) in the game is double seconds
// since J2000.0 (2000-01-01 12:00). Game time is treated as TT throughout and
// leap seconds are ignored; the sub-minute difference to UTC is irrelevant for
// gameplay.
#pragma once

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
double JulianDateFromCalendar(const CalendarDate& date);
CalendarDate CalendarFromJulianDate(double julianDate);

double SecondsSinceJ2000FromJulianDate(double julianDate);
double JulianDateFromSecondsSinceJ2000(double seconds);

double SecondsSinceJ2000FromCalendar(const CalendarDate& date);
CalendarDate CalendarFromSecondsSinceJ2000(double seconds);

// Julian centuries since J2000, used by ephemeris rate terms.
double JulianCenturiesSinceJ2000(double seconds);

}  // namespace astro
