// SPDX-License-Identifier: GPL-3.0-only
// Application layer: the messages the station understands, as POCSAG alphanumeric text.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "forecast.h"
#include "types.h"

namespace starmeteo {

// The original network sent the high temperature first (all captured frames), CelebWeather sends
// the low one first. To be confirmed on the station, see specs/status.md.
enum class TemperatureOrder : uint8_t { HighFirst, LowFirst };
constexpr TemperatureOrder kTemperatureOrder = TemperatureOrder::HighFirst;

// Departments and alert levels are plain ints so that an out-of-range value is rejected instead of
// being narrowed into a valid one.

// 0xF: date, time and the departments the station offers (1 to 31 of them). The station listens
// at 00/06/12/18h plus 12 minutes times the position of its department in the list.
Status encodeTime(const DateTime& time, const int* departments, size_t count,
                  std::string& message);

// 0x0: six days and rain probabilities. `today` is the local date of transmission and must be
// the forecast's first day. `stormAlert` is 0 (none) to 3; any other value than 0 displays
// "AVIS DE TEMPETE".
Status encodeForecastLong(const Forecast& forecast, const Date& today, int department,
                          int stormAlert, std::string& message,
                          TemperatureOrder order = kTemperatureOrder);

// 0x4: first four days, no rain. Fallback if the station ignores 0x0.
Status encodeForecastShort(const Forecast& forecast, const Date& today, int department,
                           int stormAlert, std::string& message,
                           TemperatureOrder order = kTemperatureOrder);

// 0xE without any vigilance element: only wakes the station up.
std::string encodeWakeUp();

}  // namespace starmeteo
