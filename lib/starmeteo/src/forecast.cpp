// SPDX-License-Identifier: GPL-3.0-only
// The icon mapping and rain thresholds come from CelebWeather, Copyright (C) Olivier Sannier
// (GPL-3.0), https://github.com/obones/CelebWeather.
#include "forecast.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <limits>

namespace starmeteo {
namespace {

constexpr size_t kSlots = 4;
constexpr int kSlotHours = 6;
constexpr int kSlotMiddle = 3;

struct IconRow {
    uint8_t weatherCode;
    uint8_t day;
    uint8_t night;
};

constexpr IconRow kIcons[] = {
    {0, 0x00, 0x18},   // clear sky
    {1, 0x01, 0x19},   // mainly clear
    {2, 0x02, 0x19},   // partly cloudy
    {3, 0x03, 0x19},   // overcast
    {45, 0x83, 0x83},  // fog
    {48, 0x44, 0x44},  // depositing rime fog
    {51, 0x47, 0x5A},  // drizzle: light
    {53, 0x48, 0x5B},  //   moderate
    {55, 0x49, 0x5C},  //   dense
    {56, 0x07, 0x1A},  // freezing drizzle: light
    {57, 0x08, 0x1B},  //   dense
    {61, 0x04, 0x1A},  // rain: slight
    {63, 0x05, 0x1B},  //   moderate
    {65, 0x06, 0x1C},  //   heavy
    {66, 0x04, 0x1A},  // freezing rain: light
    {67, 0x45, 0x1C},  //   heavy
    {71, 0x10, 0x20},  // snow fall: slight
    {73, 0x10, 0x20},  //   moderate
    {75, 0x11, 0x21},  //   heavy
    {77, 0x10, 0x20},  // snow grains
    {80, 0x07, 0x1A},  // rain showers: slight
    {81, 0x08, 0x1B},  //   moderate
    {82, 0x09, 0x1C},  //   violent
    {85, 0x12, 0x20},  // snow showers: slight
    {86, 0x13, 0x21},  //   heavy
    {95, 0x0A, 0x1D},  // thunderstorm
    {96, 0x0B, 0x1E},  //   with slight hail
    {99, 0x4C, 0x4C},  //   with heavy hail
};

struct DayAccumulator {
    std::bitset<24> hours;
    float tempMin = std::numeric_limits<float>::infinity();
    float tempMax = -std::numeric_limits<float>::infinity();
    float rain = 0;
    std::array<int, kSlots> weatherCodes{};
};

int clampTemperature(float value) {
    return static_cast<int>(std::clamp(value, static_cast<float>(kMinTemperature),
                                       static_cast<float>(kMaxTemperature)));
}

}  // namespace

bool iconFor(int weatherCode, bool night, uint8_t& icon) {
    for (const IconRow& row : kIcons) {
        if (row.weatherCode == weatherCode) {
            icon = night ? row.night : row.day;
            return true;
        }
    }
    return false;
}

uint8_t rainLevel(float probability) {
    // Midpoints between the levels 0, 5, 10, 20, 25, 30, 40, 50, 60, 70, 75, 80, 90, 95, 98 %.
    static constexpr float kThresholds[] = {2.5f, 7.5f,  15.f,  22.5f, 27.5f, 35.f,  45.f,
                                            55.f, 65.f, 72.5f, 77.5f, 85.f,  92.5f, 97.f};
    uint8_t level = 0;
    for (float threshold : kThresholds) {
        if (probability < threshold) break;
        ++level;
    }
    return level;
}

Status buildForecast(const HourlySample* samples, size_t count, const Date& firstDay,
                     Forecast& out) {
    out = Forecast{};
    if (!isValid(firstDay)) return Status::BadDate;

    std::array<DayAccumulator, kForecastDays> days;
    const int32_t first = dayNumber(firstDay);

    for (size_t i = 0; i < count; ++i) {
        const HourlySample& sample = samples[i];
        if (!isValid(sample.date) || sample.hour < 0 || sample.hour > 23) return Status::BadDate;
        const int32_t index = dayNumber(sample.date) - first;
        if (index < 0 || index >= static_cast<int32_t>(kForecastDays)) continue;

        if (!std::isfinite(sample.temperature)) return Status::BadTemperature;
        if (!(sample.rainProbability >= 0 && sample.rainProbability <= 100)) return Status::BadRain;
        uint8_t icon;
        if (!iconFor(sample.weatherCode, false, icon)) return Status::BadWeatherCode;

        DayAccumulator& day = days[index];
        day.hours.set(sample.hour);
        day.tempMin = std::min(day.tempMin, sample.temperature);
        day.tempMax = std::max(day.tempMax, sample.temperature);
        day.rain = std::max(day.rain, sample.rainProbability);
        if (sample.hour % kSlotHours == kSlotMiddle) {
            day.weatherCodes[sample.hour / kSlotHours] = sample.weatherCode;
        }
    }

    Forecast forecast{};
    forecast.firstDay = firstDay;
    for (size_t d = 0; d < kForecastDays; ++d) {
        const DayAccumulator& day = days[d];
        if (!day.hours.all()) return Status::IncompleteForecast;

        DayForecast& result = forecast.days[d];
        result.tempMin = clampTemperature(std::floor(day.tempMin));
        result.tempMax = clampTemperature(std::ceil(day.tempMax));
        result.rainLevel = rainLevel(day.rain);

        // Highest WMO code as the whole-day icon: upstream's heuristic, not a severity order.
        iconFor(*std::max_element(day.weatherCodes.begin(), day.weatherCodes.end()), false,
                result.icons[0]);
        for (size_t slot = 0; slot < kSlots; ++slot) {
            // The original network used night icons for the evening too; upstream does not.
            const bool night = slot == 0 || slot == kSlots - 1;
            iconFor(day.weatherCodes[slot], night, result.icons[slot + 1]);
        }
    }
    out = forecast;
    return Status::Ok;
}

}  // namespace starmeteo
