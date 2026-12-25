#pragma once

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace gravity {

struct CalendarDate {
    int year = 2000, month = 1, day = 1;
    bool operator==(const CalendarDate& o) const { return year == o.year && month == o.month && day == o.day; }
};

// Days are counted from noon on 1 January 2000 (J2000), where planetary tables begin. Dates are Gregorian.
// Both follow Howard Hinnant's public domain algorithms.
inline double DaysAtNoon(CalendarDate d) {
    const int y = d.year - (d.month <= 2);
    const int era = (y >= 0 ? y : y - 399) / 400, yearOfEra = y - era * 400;
    const int dayOfYear = (153 * (d.month + (d.month > 2 ? -3 : 9)) + 2) / 5 + d.day - 1;
    return era * 146097.0 + yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear - 730425.0;
}

inline CalendarDate DateOf(double days) {
    const int64_t z = static_cast<int64_t>(std::floor(days + 0.5)) + 730425;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097, dayOfEra = z - era * 146097;
    const int64_t yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    const int64_t dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100), m = (5 * dayOfYear + 2) / 153;
    const int month = static_cast<int>(m < 10 ? m + 3 : m - 9);
    return {static_cast<int>(yearOfEra + era * 400 + (month <= 2)), month, static_cast<int>(dayOfYear - (153 * m + 2) / 5 + 1)};
}

inline int DaysInMonth(int year, int month) {
    const CalendarDate next = month == 12 ? CalendarDate{year + 1, 1, 1} : CalendarDate{year, month + 1, 1};
    return static_cast<int>(DaysAtNoon(next) - DaysAtNoon({year, month, 1}));
}

inline double DaysNow() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count() / 86400.0 - 10957.5;
}

inline std::string DateText(double days) {  // "24 Dec 2026"; empty where a date says nothing any more
    if (!(std::abs(days) < 3.6e6)) return "";
    constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const CalendarDate d = DateOf(days);
    return std::to_string(d.day) + " " + kMonths[d.month - 1] + " " + std::to_string(d.year);
}

}
