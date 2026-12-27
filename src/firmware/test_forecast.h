// SPDX-License-Identifier: GPL-3.0-only
// Made-up forecast for the first tests on the station. Every value differs from its neighbours, so
// that a swapped temperature, slot or day is visible on the screen.
#pragma once

#include "forecast.h"

struct TestDay {
    int low;
    int high;
    float rainPercent;
    // WMO codes: whole day, 00-06, 06-12, 12-18, 18-24.
    int weather[5];
    const char* description;
};

constexpr TestDay kTestDays[starmeteo::kForecastDays] = {
    // Four different slots here, to check their order.
    {-5, 12, 10, {0, 0, 3, 63, 73}, "clear (slots: clear, overcast, rain, snow)"},
    {1, 23, 90, {63, 63, 63, 63, 63}, "rain"},
    {4, 18, 50, {73, 73, 73, 73, 73}, "snow"},
    {-9, 7, 30, {95, 95, 95, 95, 95}, "thunderstorm"},
    // A 4-day station should never show these two.
    {30, 35, 98, {45, 45, 45, 45, 45}, "fog"},
    {30, 35, 98, {45, 45, 45, 45, 45}, "fog"},
};

inline starmeteo::Forecast testForecast(const starmeteo::Date& firstDay) {
    starmeteo::Forecast forecast{};
    forecast.firstDay = firstDay;
    for (size_t d = 0; d < starmeteo::kForecastDays; ++d) {
        const TestDay& day = kTestDays[d];
        starmeteo::DayForecast& out = forecast.days[d];
        out.tempMin = day.low;
        out.tempMax = day.high;
        out.rainLevel = starmeteo::rainLevel(day.rainPercent);
        for (size_t i = 0; i < out.icons.size(); ++i) {
            const bool night = i == 1 || i == 4;
            starmeteo::iconFor(day.weather[i], night, out.icons[i]);
        }
    }
    return forecast;
}
