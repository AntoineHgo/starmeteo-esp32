// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>
#include <ctime>

namespace starmeteo {

// On anything but Ok the output argument is left empty: send nothing.
enum class Status : uint8_t {
    Ok,
    BadDepartment,
    BadDate,
    BadTemperature,
    BadRain,
    BadWeatherCode,
    BadStormAlert,
    IncompleteForecast,
    StaleForecast,  // the forecast does not start on the day being sent
    BadMessage,
    BadSensorId,
    BadHumidity,
};

const char* toString(Status status);

struct Date {
    int year;
    int month;  // 1-12
    int day;    // 1-31
};

struct DateTime {
    Date date;
    int hour;
    int minute;
};

bool operator==(const Date& a, const Date& b);
inline bool operator!=(const Date& a, const Date& b) { return !(a == b); }

// Real calendar date, within the 2000-2063 range the 6-bit year field can carry.
bool isValid(const Date& date);
bool isValid(const DateTime& dateTime);

// Days since 1970-01-01.
int32_t dayNumber(const Date& date);

// Local time to put in a 0xF frame, rounded to the nearest minute because the station restarts
// its seconds at 0 on reception. Depends on the process timezone (TZ / tzset).
DateTime toFrameTime(time_t now);

}  // namespace starmeteo
