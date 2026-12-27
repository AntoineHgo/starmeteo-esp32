// SPDX-License-Identifier: GPL-3.0-only
// What the two tasks share. The radio task owns the radio, the button and the LED, and never waits for
// the network. The network task owns the Wi-Fi, the downloads and the web page.
#pragma once

#include <Arduino.h>

#include <atomic>
#include <ctime>
#include <deque>
#include <mutex>
#include <string>

#include "sequence.h"

// Older data than this is reported on the LED and on the web page.
constexpr time_t kOldDataSeconds = 3 * 3600;

constexpr char kTimezone[] = "CET-1CEST,M3.5.0,M10.5.0/3";

struct Event {
    time_t at;  // 0 when the clock was not set
    std::string text;
};

class State {
public:
    // Set by one task and read by the other.
    std::atomic<bool> setupRequested{false};
    std::atomic<bool> downloadRequested{false};
    std::atomic<bool> restartRequested{false};
    std::atomic<bool> inSetup{false};
    std::atomic<bool> wifiConnected{false};
    std::atomic<bool> radioFailed{false};
    std::atomic<uint32_t> networkAliveMs{0};  // last sign of life of the network task

    WeatherData weather() {
        const std::lock_guard<std::mutex> lock(mutex_);
        return weather_;
    }
    time_t forecastAt() {
        const std::lock_guard<std::mutex> lock(mutex_);
        return weather_.samplesAt;
    }
    time_t alertsAt() {
        const std::lock_guard<std::mutex> lock(mutex_);
        return weather_.alertsAt;
    }
    void setForecast(std::vector<starmeteo::HourlySample>&& samples, time_t at) {
        const std::lock_guard<std::mutex> lock(mutex_);
        weather_.samples = std::move(samples);
        weather_.samplesAt = at;
    }
    void setAlerts(std::vector<AlertPeriod>&& alerts, time_t at) {
        const std::lock_guard<std::mutex> lock(mutex_);
        weather_.alerts = std::move(alerts);
        weather_.alertsAt = at;
    }

    // Goes to the serial console and to the web page. Never log a password or a key.
    void log(const char* format, ...) __attribute__((format(printf, 2, 3)));
    std::deque<Event> events() {
        const std::lock_guard<std::mutex> lock(mutex_);
        return events_;
    }

private:
    static constexpr size_t kMaxEvents = 40;

    std::mutex mutex_;
    WeatherData weather_;
    std::deque<Event> events_;
};

extern State state;

// Local time as text, or "--" when the clock was not set.
std::string formatTime(time_t time, const char* format = "%d/%m %H:%M:%S");
