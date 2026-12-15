#include "Astro/Time.h"

#include "Astro/Constants.h"

#include <cmath>

namespace astro {

double JulianDateFromCalendar(const CalendarDate& date) {
    int year = date.year;
    int month = date.month;
    if (month <= 2) {
        year -= 1;
        month += 12;
    }
    const double a = std::floor(year / 100.0);
    const double b = 2.0 - a + std::floor(a / 4.0);
    const double dayFraction = (date.hour + (date.minute + date.second / 60.0) / 60.0) / 24.0;
    return std::floor(365.25 * (year + 4716)) + std::floor(30.6001 * (month + 1)) + date.day + dayFraction + b - 1524.5;
}

CalendarDate CalendarFromJulianDate(double julianDate) {
    const double shifted = julianDate + 0.5;
    const double z = std::floor(shifted);
    const double f = shifted - z;

    double a = z;
    if (z >= 2299161.0) {
        const double alpha = std::floor((z - 1867216.25) / 36524.25);
        a = z + 1.0 + alpha - std::floor(alpha / 4.0);
    }
    const double b = a + 1524.0;
    const double c = std::floor((b - 122.1) / 365.25);
    const double d = std::floor(365.25 * c);
    const double e = std::floor((b - d) / 30.6001);

    CalendarDate out;
    const double dayWithFraction = b - d - std::floor(30.6001 * e) + f;
    out.day = static_cast<int>(std::floor(dayWithFraction));
    out.month = static_cast<int>(e < 14.0 ? e - 1.0 : e - 13.0);
    out.year = static_cast<int>(out.month > 2 ? c - 4716.0 : c - 4715.0);

    double secondsOfDay = (dayWithFraction - out.day) * kRealSecondsPerDay;  // the clock's, 24 hours a day
    // Round to the nearest millisecond so values like 12:00:00 don't come back
    // as 11:59:59.9999 because of floating-point noise.
    secondsOfDay = std::round(secondsOfDay * 1000.0) / 1000.0;
    if (secondsOfDay >= kRealSecondsPerDay) {
        secondsOfDay = kRealSecondsPerDay - 0.001;
    }
    out.hour = static_cast<int>(secondsOfDay / 3600.0);
    secondsOfDay -= out.hour * 3600.0;
    out.minute = static_cast<int>(secondsOfDay / 60.0);
    out.second = secondsOfDay - out.minute * 60.0;
    return out;
}

double SecondsSinceJ2000FromJulianDate(double julianDate) {
    return (julianDate - kJ2000JulianDate) * kSecondsPerDay;
}

double JulianDateFromSecondsSinceJ2000(double seconds) {
    return kJ2000JulianDate + seconds / kSecondsPerDay;
}

double SecondsSinceJ2000FromCalendar(const CalendarDate& date) {
    return SecondsSinceJ2000FromJulianDate(JulianDateFromCalendar(date));
}

CalendarDate CalendarFromSecondsSinceJ2000(double seconds) {
    return CalendarFromJulianDate(JulianDateFromSecondsSinceJ2000(seconds));
}

double JulianCenturiesSinceJ2000(double seconds) {
    return seconds / kSecondsPerJulianCentury;
}

}  // namespace astro
