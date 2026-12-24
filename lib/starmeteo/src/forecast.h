// SPDX-License-Identifier: GPL-3.0-only
// Turns hourly weather values into what the station displays.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "types.h"

namespace starmeteo {

constexpr size_t kForecastDays = 6;
constexpr int kMinTemperature = -40;
constexpr int kMaxTemperature = 59;
constexpr uint8_t kMaxRainLevel = 0xE;
constexpr int kMissingWeatherCode = -1;

struct DayForecast {
    int tempMin;  // °C
    int tempMax;
    // Whole day, 00-06, 06-12, 12-18, 18-24. Codes: upstream doc/icons.md.
    std::array<uint8_t, 5> icons;
    uint8_t rainLevel;  // 0-14, see rainLevel()
};

struct Forecast {
    Date firstDay;
    std::array<DayForecast, kForecastDays> days;
};

// One hourly value, labelled with its local date and hour as Open-Meteo returns it. Fields default
// to "missing", which buildForecast() rejects: map a JSON null to these defaults, not to 0.
struct HourlySample {
    Date date;
    int hour;
    float temperature = NAN;                // °C
    float rainProbability = NAN;            // %
    int weatherCode = kMissingWeatherCode;  // WMO code
};

// Station icon for a WMO weather code. Returns false for a code Open-Meteo does not document.
bool iconFor(int weatherCode, bool night, uint8_t& icon);

// Station level (0-14) for a probability in percent.
uint8_t rainLevel(float probability);

// Builds six days starting at `firstDay`. Every hour (0-23) of every day is required; samples
// outside those days are ignored.
//
// Use plain hourly data. Open-Meteo's `temporal_resolution=hourly_6` temperatures cover the six
// hours *before* their timestamp, so today's first slot would hold yesterday evening.
Status buildForecast(const HourlySample* samples, size_t count, const Date& firstDay,
                     Forecast& out);

}  // namespace starmeteo
