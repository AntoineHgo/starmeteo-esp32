// SPDX-License-Identifier: GPL-3.0-only
// Byte-for-byte comparison with CelebWeather's encoder. See tools/golden/.
#include <unity.h>

#include <cstdio>
#include <string>
#include <vector>

#include "forecast.h"
#include "frames.h"
#include "golden_vectors.h"
#include "pocsag.h"

using namespace starmeteo;

void setUp() {}
void tearDown() {}

namespace {

constexpr Date kToday{2026, 12, 24};

void assertPocsag(const char* expectedHex, const std::string& message) {
    std::vector<uint8_t> bytes;
    TEST_ASSERT_TRUE(Status::Ok == buildPocsag(message, bytes));
    std::string hex;
    for (uint8_t byte : bytes) {
        char digits[3];
        std::snprintf(digits, sizeof(digits), "%02X", byte);
        hex += digits;
    }
    TEST_ASSERT_EQUAL_STRING(expectedHex, hex.c_str());
}

void test_time() {
    for (const golden::Time& t : golden::kTimes) {
        std::string message;
        TEST_ASSERT_TRUE(Status::Ok == encodeTime({{t.year, t.month, t.day}, t.hour, t.minute},
                                                  &t.department, 1, message));
        TEST_ASSERT_EQUAL_STRING(t.message, message.c_str());
        assertPocsag(t.pocsag, message);
    }
}

void test_long_forecast() {
    for (const golden::Forecast& g : golden::kForecasts) {
        // Upstream starts from 6-hour periods, we start from hourly values.
        std::vector<HourlySample> samples;
        for (int i = 0; i < 24 * 6; ++i) {
            const golden::Period& p = g.periods[i / 6];
            samples.push_back({{kToday.year, kToday.month, kToday.day + i / 24}, i % 24,
                               i % 2 == 0 ? p.low : p.high, p.rain, p.weatherCode});
        }
        Forecast forecast;
        TEST_ASSERT_TRUE(Status::Ok ==
                         buildForecast(samples.data(), samples.size(), kToday, forecast));
        // Two intended differences: upstream uses day icons for the evening and sends the low
        // temperature first.
        for (size_t d = 0; d < kForecastDays; ++d) {
            iconFor(g.periods[4 * d + 3].weatherCode, false, forecast.days[d].icons[4]);
        }
        std::string message;
        TEST_ASSERT_TRUE(Status::Ok ==
                         encodeForecastLong(forecast, kToday, g.department, g.alert, message,
                                            TemperatureOrder::LowFirst));
        TEST_ASSERT_EQUAL_STRING(g.message, message.c_str());
        assertPocsag(g.pocsag, message);
    }
}

void test_wake_up() {
    TEST_ASSERT_EQUAL_STRING(golden::kWakeUps[0].message, encodeWakeUp().c_str());
    assertPocsag(golden::kWakeUps[0].pocsag, encodeWakeUp());
}

void test_icons() {
    for (const golden::Icon& g : golden::kIcons) {
        uint8_t icon = 0xFF;
        TEST_ASSERT_TRUE(iconFor(g.weatherCode, false, icon));
        TEST_ASSERT_EQUAL_HEX8(g.day, icon);
        TEST_ASSERT_TRUE(iconFor(g.weatherCode, true, icon));
        TEST_ASSERT_EQUAL_HEX8(g.night, icon);
    }
}

void test_rain_levels() {
    for (int i = 0; i <= 200; ++i) {
        TEST_ASSERT_EQUAL_UINT8(golden::kRainLevels[i], rainLevel(static_cast<float>(i) / 2));
    }
}

}  // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_time);
    RUN_TEST(test_long_forecast);
    RUN_TEST(test_wake_up);
    RUN_TEST(test_icons);
    RUN_TEST(test_rain_levels);
    return UNITY_END();
}
