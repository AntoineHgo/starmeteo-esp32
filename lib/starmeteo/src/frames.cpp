// SPDX-License-Identifier: GPL-3.0-only
// Frame layouts from CelebWeather's doc/protocol.md and src/encoder.cpp, Copyright (C) Olivier
// Sannier (GPL-3.0), https://github.com/obones/CelebWeather, itself based on rf-tools by
// Jean-François DEL NERO.
#include "frames.h"

#include "nibbles.h"

namespace starmeteo {
namespace {

constexpr uint8_t kListenInterval = 12;  // minutes, the only value ever observed
constexpr size_t kMaxDepartments = 31;   // 5-bit count
constexpr size_t kShortForecastDays = 4;

bool isValidDepartment(int department) { return department >= 1 && department <= 95; }

void writeTemperature(NibbleWriter& w, int celsius) {
    const int shifted = celsius - kMinTemperature;
    w.nibble(static_cast<uint8_t>(shifted / 10));
    w.nibble(static_cast<uint8_t>(shifted % 10));
}

void writeDay(NibbleWriter& w, const DayForecast& day, TemperatureOrder order) {
    const size_t start = w.size();
    const bool highFirst = order == TemperatureOrder::HighFirst;
    writeTemperature(w, highFirst ? day.tempMax : day.tempMin);
    writeTemperature(w, highFirst ? day.tempMin : day.tempMax);
    for (uint8_t icon : day.icons) w.byte(icon);
    w.nibble(w.checksum(start));
}

Status writeForecast(NibbleWriter& w, uint8_t marker, size_t dayCount, const Forecast& forecast,
                     const Date& today, int department, int stormAlert, TemperatureOrder order) {
    if (!isValidDepartment(department)) return Status::BadDepartment;
    if (stormAlert < 0 || stormAlert > 3) return Status::BadStormAlert;
    if (!isValid(today) || !isValid(forecast.firstDay)) return Status::BadDate;
    if (forecast.firstDay != today) return Status::StaleForecast;
    for (const DayForecast& day : forecast.days) {
        if (day.tempMin < kMinTemperature || day.tempMax > kMaxTemperature ||
            day.tempMin > day.tempMax) {
            return Status::BadTemperature;
        }
        if (day.rainLevel > kMaxRainLevel) return Status::BadRain;
    }

    w.nibble(marker);
    w.byte(static_cast<uint8_t>(department));
    w.nibble(static_cast<uint8_t>(stormAlert << 2));
    w.nibble(0x4);
    w.nibble(w.checksum(0));
    for (size_t d = 0; d < dayCount; ++d) writeDay(w, forecast.days[d], order);
    return Status::Ok;
}

}  // namespace

Status encodeTime(const DateTime& time, const int* departments, size_t count,
                  std::string& message) {
    message.clear();
    if (!isValid(time)) return Status::BadDate;
    if (count < 1 || count > kMaxDepartments) return Status::BadDepartment;
    for (size_t i = 0; i < count; ++i) {
        if (!isValidDepartment(departments[i])) return Status::BadDepartment;
    }

    // Hours do not fit one BCD digit: 10-19 borrow +10 from the tens of minutes, while 20-23 are
    // sent as 10-13.
    const int hour = time.hour < 10 ? time.hour : time.hour - 10;
    const int minuteTens = time.minute / 10 + (time.hour >= 10 && time.hour <= 19 ? 10 : 0);

    NibbleWriter w;
    w.nibble(0xF);
    w.nibble(static_cast<uint8_t>(hour));
    w.nibble(static_cast<uint8_t>(minuteTens));
    w.nibble(static_cast<uint8_t>(time.minute % 10));
    w.nibble(static_cast<uint8_t>(time.date.month));
    w.bits(static_cast<uint32_t>(time.date.day / 10), 2);
    w.bits(static_cast<uint32_t>(time.date.day % 10), 4);
    w.bits(static_cast<uint32_t>(time.date.year - 2000), 6);
    w.nibble(w.checksum(0));

    const size_t listStart = w.size();
    w.bits(0, 12);
    w.bits(kListenInterval, 5);
    w.bits(static_cast<uint32_t>(count), 5);
    for (size_t i = 0; i < count; ++i) w.bits(static_cast<uint32_t>(departments[i]), 7);
    w.align();
    w.nibble(0x5);
    w.byte(w.checksum(listStart));
    w.byte(0x2D);

    message = w.toMessage();
    return Status::Ok;
}

Status encodeForecastLong(const Forecast& forecast, const Date& today, int department,
                          int stormAlert, std::string& message, TemperatureOrder order) {
    message.clear();
    NibbleWriter w;
    const Status status = writeForecast(w, 0x0, kForecastDays, forecast, today, department,
                                        stormAlert, order);
    if (status != Status::Ok) return status;

    const size_t rainStart = w.size();
    for (const DayForecast& day : forecast.days) {
        w.byte(0x3C);
        w.nibble(day.rainLevel);
        w.byte(0x6E);
    }
    w.byte(w.checksum(rainStart));
    w.byte(0x0B);

    message = w.toMessage();
    return Status::Ok;
}

Status encodeForecastShort(const Forecast& forecast, const Date& today, int department,
                           int stormAlert, std::string& message, TemperatureOrder order) {
    message.clear();
    NibbleWriter w;
    const Status status = writeForecast(w, 0x4, kShortForecastDays, forecast, today, department,
                                        stormAlert, order);
    if (status == Status::Ok) message = w.toMessage();
    return status;
}

std::string encodeWakeUp() {
    NibbleWriter w;
    w.byte(0xEA);
    w.nibble(0);  // number of vigilance elements
    w.nibble(0x7);
    w.byte(w.checksum(0));
    w.nibble(0xB);
    return w.toMessage();
}

}  // namespace starmeteo
