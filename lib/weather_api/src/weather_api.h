// SPDX-License-Identifier: GPL-3.0-only
// Reads the answers of Open-Meteo and of Météo-France's Vigilance API.
#pragma once

#include <cstddef>
#include <ctime>
#include <functional>
#include <vector>

#include "alert.h"
#include "forecast.h"

enum class ParseStatus {
    Ok,
    BadJson,     // cut off, or not JSON
    BadContent,  // JSON, but not what we asked for
};
const char* toString(ParseStatus status);

// Hourly temperature_2m, precipitation_probability and weather_code, in Europe/Paris time. A null value
// stays "missing" in the sample. On anything but Ok, `samples` is empty.
ParseStatus parseForecast(const char* json, size_t length,
                          std::vector<starmeteo::HourlySample>& samples);

// Orange and red wind and thunderstorm warnings for a department, from "cartevigilance/encours". That
// document is large, so it is read byte by byte: `readByte` returns -1 at the end. If a warning comes
// without its times, it applies for 24 h from `now`. On anything but Ok, `alerts` is empty.
ParseStatus parseAlerts(const std::function<int()>& readByte, int department, time_t now,
                        std::vector<AlertPeriod>& alerts);
