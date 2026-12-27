// SPDX-License-Identifier: GPL-3.0-only
#include "types.h"

namespace starmeteo {

const char* toString(Status status) {
    switch (status) {
        case Status::Ok: return "ok";
        case Status::BadDepartment: return "department out of range";
        case Status::BadDate: return "invalid date or time";
        case Status::BadTemperature: return "missing or inconsistent temperature";
        case Status::BadRain: return "missing or out-of-range rain probability";
        case Status::BadWeatherCode: return "missing or unknown weather code";
        case Status::BadStormAlert: return "storm alert out of range";
        case Status::IncompleteForecast: return "incomplete forecast";
        case Status::StaleForecast: return "forecast does not start today";
        case Status::BadMessage: return "invalid message";
        case Status::BadSensorId: return "sensor id out of range";
        case Status::BadHumidity: return "humidity out of range";
    }
    return "unknown";
}

bool operator==(const Date& a, const Date& b) {
    return a.year == b.year && a.month == b.month && a.day == b.day;
}

bool isValid(const Date& date) {
    static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (date.year < 2000 || date.year > 2063 || date.month < 1 || date.month > 12) return false;
    // Every fourth year is a leap year over 2000-2063.
    const int leapDay = (date.month == 2 && date.year % 4 == 0) ? 1 : 0;
    return date.day >= 1 && date.day <= kDays[date.month - 1] + leapDay;
}

bool isValid(const DateTime& t) {
    return isValid(t.date) && t.hour >= 0 && t.hour <= 23 && t.minute >= 0 && t.minute <= 59;
}

int32_t dayNumber(const Date& date) {
    // Years start in March, so the leap day is the last day of the year.
    const int32_t y = date.month <= 2 ? date.year - 1 : date.year;
    const int32_t m = date.month <= 2 ? date.month + 9 : date.month - 3;
    const int32_t dayOfYear = (153 * m + 2) / 5 + date.day - 1;
    return 365 * y + y / 4 - y / 100 + y / 400 + dayOfYear - 719468;
}

DateTime toFrameTime(time_t now) {
    // Round before the conversion, so the carry also reaches the hour and the date.
    const time_t rounded = now + 29;
    std::tm local{};
    localtime_r(&rounded, &local);
    return {{local.tm_year + 1900, local.tm_mon + 1, local.tm_mday}, local.tm_hour, local.tm_min};
}

}  // namespace starmeteo
