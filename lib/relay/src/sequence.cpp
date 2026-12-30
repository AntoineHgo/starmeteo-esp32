// SPDX-License-Identifier: GPL-3.0-only
#include "sequence.h"

#include <string>

#include "frames.h"
#include "pocsag.h"

using namespace starmeteo;

namespace {

constexpr time_t kAlertHorizon = 6 * 3600;  // until the next transmission
constexpr uint32_t kShortFrameMs = 1147;    // wake-up and time frames: 172 bytes at 1200 bps

Date localDate(time_t time, int days = 0) {
    std::tm local{};
    localtime_r(&time, &local);
    if (days != 0) {
        local.tm_mday += days;
        local.tm_hour = 12;  // away from clock changes
        local.tm_isdst = -1;
        std::mktime(&local);
    }
    return {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday};
}

Status buildForecastFrame(const WeatherData& weather, int department, time_t sentAt,
                          bool stormAlert, std::vector<uint8_t>& bytes) {
    if (weather.samplesAt == 0) return Status::IncompleteForecast;
    if (sentAt - weather.samplesAt > kMaxForecastAge) return Status::StaleForecast;
    const Date today = localDate(sentAt);
    Forecast forecast;
    std::string message;
    Status status =
        buildForecast(weather.samples.data(), weather.samples.size(), today, forecast);
    if (status == Status::Ok) {
        status = encodeForecastLong(forecast, today, department, stormAlert ? 1 : 0, message);
    }
    if (status == Status::Ok) status = buildPocsag(message, bytes);
    return status;
}

}  // namespace

Status buildSequence(const WeatherData& weather, int department, time_t now, uint32_t gapMs,
                     Sequence& out) {
    out = Sequence{};
    const uint32_t stepMs = kShortFrameMs + gapMs;
    const time_t timeAt = now + stepMs / 1000;
    const time_t forecastAt = now + 2 * stepMs / 1000;

    std::vector<uint8_t> wakeUp, time, forecast;
    std::string message;
    Status status = encodeTime(toFrameTime(timeAt), &department, 1, message);
    if (status == Status::Ok) status = buildPocsag(message, time);
    if (status == Status::Ok) status = buildPocsag(encodeWakeUp(), wakeUp);
    if (status != Status::Ok) return status;
    out.frames = {{"0xE", wakeUp}, {"0xF", time}};

    out.stormAlert = alertBetween(weather.alerts, forecastAt, forecastAt + kAlertHorizon);
    out.forecastStatus = buildForecastFrame(weather, department, forecastAt, out.stormAlert, forecast);
    if (out.forecastStatus == Status::Ok) out.frames.push_back({"0x0", forecast});
    return Status::Ok;
}

Status checkForecast(const std::vector<HourlySample>& samples, time_t now) {
    Forecast forecast;
    for (int days : {0, 1}) {
        const Status status =
            buildForecast(samples.data(), samples.size(), localDate(now, days), forecast);
        if (status != Status::Ok) return status;
    }
    return Status::Ok;
}
