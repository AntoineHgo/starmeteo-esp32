// SPDX-License-Identifier: GPL-3.0-only
// The frames of one transmission: wake-up, time, forecast.
#pragma once

#include <cstdint>
#include <ctime>
#include <vector>

#include "alert.h"
#include "forecast.h"
#include "types.h"

// What the downloads provide. Times are 0 when there is nothing yet.
struct WeatherData {
    std::vector<starmeteo::HourlySample> samples;
    time_t samplesAt = 0;
    std::vector<AlertPeriod> alerts;
    time_t alertsAt = 0;
};

constexpr time_t kMaxForecastAge = 24 * 3600;

struct Frame {
    const char* name;
    std::vector<uint8_t> bytes;
};

struct Sequence {
    std::vector<Frame> frames;
    // Why the forecast is missing, or Ok. The station then still gets the time.
    starmeteo::Status forecastStatus = starmeteo::Status::Ok;
    bool stormAlert = false;
};

// Builds a sequence whose first frame leaves at `now`. The next ones follow after `gapMs` of silence.
// Returns an error, and no frame, if even the time can't be encoded.
starmeteo::Status buildSequence(const WeatherData& weather, int department, time_t now,
                                uint32_t gapMs, Sequence& out);

// Whether the data gives a valid forecast today and tomorrow, so that it can replace the previous one.
starmeteo::Status checkForecast(const std::vector<starmeteo::HourlySample>& samples, time_t now);
