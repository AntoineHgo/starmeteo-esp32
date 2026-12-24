// SPDX-License-Identifier: GPL-3.0-only
// Library rules, from upstream doc/protocol.md. Expected values are worked out by hand.
#include <unity.h>

#include <cmath>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>

#include "forecast.h"
#include "frames.h"
#include "nibbles.h"
#include "pocsag.h"
#include "types.h"

using namespace starmeteo;

void setUp() {}
void tearDown() {}

#define ASSERT_STATUS(expected, actual) \
    TEST_ASSERT_EQUAL_STRING(toString(expected), toString(actual))

namespace {

constexpr Date kToday{2026, 12, 24};

// Inverse of the character table, written from the spec rather than from the library.
std::vector<int> nibblesOf(const std::string& message) {
    std::vector<int> bits;
    for (char c : message) {
        int value = c - 32;
        if (c == 's') value = 3;
        else if (c == 'p') value = 32;
        else if (c >= 'k') value = c - 'k' + 59;
        for (int i = 5; i >= 0; --i) bits.push_back((value >> i) & 1);
    }
    std::vector<int> nibbles;
    for (size_t i = 0; i + 4 <= bits.size(); i += 4) {
        nibbles.push_back(bits[i] * 8 + bits[i + 1] * 4 + bits[i + 2] * 2 + bits[i + 3]);
    }
    return nibbles;
}

void assertNibbles(const std::vector<int>& expected, const std::vector<int>& actual, size_t from) {
    TEST_ASSERT_TRUE(actual.size() >= from + expected.size());
    TEST_ASSERT_EQUAL_INT_ARRAY(expected.data(), actual.data() + from, expected.size());
}

Forecast simpleForecast() {
    Forecast f{};
    f.firstDay = kToday;
    for (size_t d = 0; d < kForecastDays; ++d) {
        f.days[d] = {-3, 12, {{0x47, 0x18, 0x00, 0x02, 0x5A}}, static_cast<uint8_t>(d + 1)};
    }
    return f;
}

Date plusDays(Date date, int days) {  // stays within the month, enough for these tests
    date.day += days;
    return date;
}

// Six days of hourly samples. Every 6-hour slot has its own code and temperature.
std::vector<HourlySample> hourlySamples() {
    static const int codes[] = {0, 3, 61, 95};
    std::vector<HourlySample> samples;
    for (int d = 0; d < 6; ++d) {
        for (int h = 0; h < 24; ++h) {
            const int slot = h / 6;
            samples.push_back({plusDays(kToday, d), h, static_cast<float>(10 * d + 2 * slot),
                               static_cast<float>(h == 23 ? 10 * d : 0), codes[slot]});
        }
    }
    return samples;
}

Status build(const std::vector<HourlySample>& samples, Forecast& out) {
    return buildForecast(samples.data(), samples.size(), kToday, out);
}

DateTime frameTimeIn(const char* timezone, time_t now) {
    setenv("TZ", timezone, 1);
    tzset();
    return toFrameTime(now);
}

void assertDateTime(int y, int mo, int d, int h, int mi, const DateTime& actual) {
    TEST_ASSERT_EQUAL_INT(y, actual.date.year);
    TEST_ASSERT_EQUAL_INT(mo, actual.date.month);
    TEST_ASSERT_EQUAL_INT(d, actual.date.day);
    TEST_ASSERT_EQUAL_INT(h, actual.hour);
    TEST_ASSERT_EQUAL_INT(mi, actual.minute);
}

constexpr char kParis[] = "CET-1CEST,M3.5.0,M10.5.0/3";

// --- Presentation layer ---

void test_character_table() {
    for (int value = 0; value < 64; ++value) {
        char expected = static_cast<char>(32 + value);
        if (value == 3) expected = 's';
        if (value == 32) expected = 'p';
        if (value == 59) expected = 'k';
        if (value == 60) expected = 'l';
        if (value == 61) expected = 'm';
        if (value == 62) expected = 'n';
        if (value == 63) expected = 'o';
        TEST_ASSERT_EQUAL_CHAR(expected, encodeSixBits(static_cast<uint8_t>(value)));
    }
}

void test_nibbles_pack_into_characters() {
    NibbleWriter w;  // 1111 0010 1100 -> 111100 101100 -> 60, 44
    w.nibble(0xF);
    w.byte(0x2C);
    TEST_ASSERT_EQUAL_STRING("lL", w.toMessage().c_str());
}

void test_incomplete_last_character_is_dropped() {
    NibbleWriter w;
    w.byte(0xF2);
    TEST_ASSERT_EQUAL_STRING("l", w.toMessage().c_str());
}

void test_align_pads_with_zeros() {
    NibbleWriter w;
    w.bits(1, 1);
    w.align();
    w.align();
    TEST_ASSERT_EQUAL_size_t(1, w.size());
    TEST_ASSERT_EQUAL_UINT8(7 + 8, w.checksum(0));
}

void test_checksum_starts_at_7_and_wraps() {
    NibbleWriter w;
    TEST_ASSERT_EQUAL_UINT8(7, w.checksum(0));
    w.nibble(5);
    for (int i = 0; i < 17; ++i) w.nibble(0xF);
    TEST_ASSERT_EQUAL_UINT8((7 + 5 + 17 * 15) % 256, w.checksum(0));
    TEST_ASSERT_EQUAL_UINT8((7 + 17 * 15) % 256, w.checksum(1));
}

// --- Time frame ---

void assertTimeNibbles(int hour, int minute, const std::vector<int>& expected) {
    const int department = 31;
    std::string message;
    ASSERT_STATUS(Status::Ok, encodeTime({kToday, hour, minute}, &department, 1, message));
    assertNibbles(expected, nibblesOf(message), 1);
}

void test_hour_encoding() {
    assertTimeNibbles(0, 5, {0, 0, 5});
    assertTimeNibbles(9, 59, {9, 5, 9});
    assertTimeNibbles(10, 0, {0, 10, 0});
    assertTimeNibbles(19, 59, {9, 15, 9});
    assertTimeNibbles(20, 0, {10, 0, 0});
    assertTimeNibbles(23, 41, {13, 4, 1});
}

void test_time_frame_layout() {
    const int department = 31;
    std::string message;
    ASSERT_STATUS(Status::Ok, encodeTime({kToday, 12, 26}, &department, 1, message));
    TEST_ASSERT_EQUAL_size_t(14, message.size());
    // Day 24 = 10 0100, year 26 = 011010 -> 1001 0001 1010. Checksum 7+15+2+12+6+12+9+1+10 = 74.
    // Interval 01100, count 00001, department 0011111, padding 000 -> 6 0 4 F 8.
    // Second checksum: 7+6+0+4+15+8+5 = 45 = 0x2D. The final 0xD does not fit.
    const std::vector<int> expected{0xF, 2, 12, 6, 12, 9, 1, 10, 74 % 16, 0, 0,
                                    0,   6, 0,  4, 15, 8, 5, 2,  13,      2};
    const std::vector<int> actual = nibblesOf(message);
    TEST_ASSERT_EQUAL_size_t(expected.size(), actual.size());
    assertNibbles(expected, actual, 0);
}

void test_time_frame_rejects_bad_input() {
    const int good = 31;
    std::string message = "previous";
    const Date badDates[] = {{1999, 12, 31}, {2064, 1, 1},  {2026, 0, 1},  {2026, 13, 1},
                             {2026, 4, 31},  {2026, 2, 29}, {2026, 1, 0}, {2028, 2, 30}};
    for (const Date& date : badDates) {
        ASSERT_STATUS(Status::BadDate, encodeTime({date, 0, 0}, &good, 1, message));
        TEST_ASSERT_TRUE(message.empty());
    }
    ASSERT_STATUS(Status::Ok, encodeTime({{2028, 2, 29}, 0, 0}, &good, 1, message));
    ASSERT_STATUS(Status::BadDate, encodeTime({kToday, 24, 0}, &good, 1, message));
    ASSERT_STATUS(Status::BadDate, encodeTime({kToday, 0, 60}, &good, 1, message));
    ASSERT_STATUS(Status::BadDate, encodeTime({kToday, -1, 0}, &good, 1, message));

    const int zero = 0, tooHigh = 96, wouldNarrowTo31 = 287;
    ASSERT_STATUS(Status::BadDepartment, encodeTime({kToday, 0, 0}, &zero, 1, message));
    ASSERT_STATUS(Status::BadDepartment, encodeTime({kToday, 0, 0}, &tooHigh, 1, message));
    ASSERT_STATUS(Status::BadDepartment,
                  encodeTime({kToday, 0, 0}, &wouldNarrowTo31, 1, message));
    ASSERT_STATUS(Status::BadDepartment, encodeTime({kToday, 0, 0}, &good, 0, message));
    const std::vector<int> many(32, 31);
    ASSERT_STATUS(Status::BadDepartment, encodeTime({kToday, 0, 0}, many.data(), 32, message));
    ASSERT_STATUS(Status::Ok, encodeTime({kToday, 0, 0}, many.data(), 31, message));
}

void test_frame_time_rounds_to_the_nearest_minute() {
    // 2027-01-01 00:00:00 in Paris is 2026-12-31 23:00:00 UTC.
    const time_t newYear = 1798758000;
    assertDateTime(2027, 1, 1, 0, 0, frameTimeIn(kParis, newYear));
    assertDateTime(2026, 12, 31, 23, 59, frameTimeIn(kParis, newYear - 30));
    assertDateTime(2027, 1, 1, 0, 0, frameTimeIn(kParis, newYear - 29));
    assertDateTime(2027, 1, 1, 0, 0, frameTimeIn(kParis, newYear + 30));
    assertDateTime(2027, 1, 1, 0, 1, frameTimeIn(kParis, newYear + 31));
}

void test_frame_time_follows_dst() {
    const time_t spring = 1774746000;  // 2026-03-29 01:00:00 UTC
    assertDateTime(2026, 3, 29, 1, 59, frameTimeIn(kParis, spring - 60));
    assertDateTime(2026, 3, 29, 3, 0, frameTimeIn(kParis, spring));
    const time_t autumn = 1792890000;  // 2026-10-25 01:00:00 UTC
    assertDateTime(2026, 10, 25, 2, 59, frameTimeIn(kParis, autumn - 60));
    assertDateTime(2026, 10, 25, 2, 0, frameTimeIn(kParis, autumn));
}

void test_day_number() {
    TEST_ASSERT_EQUAL_INT32(0, dayNumber({1970, 1, 1}));
    TEST_ASSERT_EQUAL_INT32(11016, dayNumber({2000, 2, 29}));
    TEST_ASSERT_EQUAL_INT32(1, dayNumber({2027, 1, 1}) - dayNumber({2026, 12, 31}));
    TEST_ASSERT_EQUAL_INT32(2, dayNumber({2028, 3, 1}) - dayNumber({2028, 2, 28}));
}

// --- Forecast frames ---

void test_long_forecast_layout() {
    std::string message;
    ASSERT_STATUS(Status::Ok, encodeForecastLong(simpleForecast(), kToday, 31, 0, message,
                                                 TemperatureOrder::HighFirst));
    TEST_ASSERT_EQUAL_size_t(86, message.size());
    const std::vector<int> n = nibblesOf(message);
    assertNibbles({0, 1, 15, 0, 4, (7 + 1 + 15 + 4) % 16}, n, 0);
    // High 12 + 40 = 52, low -3 + 40 = 37, then the icons. Checksum: 7, temperature nibbles 17,
    // icon nibbles 37.
    const std::vector<int> day{5, 2, 3, 7, 4, 7, 1, 8, 0, 0, 0, 2, 5, 10, (7 + 17 + 37) % 16};
    for (int d = 0; d < 6; ++d) assertNibbles(day, n, 6 + 15 * d);
    for (int d = 0; d < 6; ++d) assertNibbles({3, 12, d + 1, 6, 14}, n, 96 + 5 * d);
    // 6 * (3+12+6+14) + (1+...+6) + 7 = 238 = 0xEE, then 0x0. The final 0xB does not fit.
    assertNibbles({14, 14, 0}, n, 126);
    TEST_ASSERT_EQUAL_size_t(129, n.size());
}

void test_short_forecast_layout() {
    std::string longMessage, shortMessage;
    ASSERT_STATUS(Status::Ok, encodeForecastLong(simpleForecast(), kToday, 31, 0, longMessage));
    ASSERT_STATUS(Status::Ok, encodeForecastShort(simpleForecast(), kToday, 31, 0, shortMessage));
    TEST_ASSERT_EQUAL_size_t(44, shortMessage.size());
    const std::vector<int> n = nibblesOf(shortMessage);
    assertNibbles({4, 1, 15, 0, 4, (7 + 4 + 1 + 15 + 4) % 16}, n, 0);
    // Same first four days as the long frame, which start at character 4.
    TEST_ASSERT_EQUAL_STRING(longMessage.substr(4, 40).c_str(), shortMessage.substr(4).c_str());
}

void test_temperature_order_setting() {
    std::string message;
    encodeForecastLong(simpleForecast(), kToday, 31, 0, message, TemperatureOrder::HighFirst);
    assertNibbles({5, 2, 3, 7}, nibblesOf(message), 6);
    encodeForecastLong(simpleForecast(), kToday, 31, 0, message, TemperatureOrder::LowFirst);
    assertNibbles({3, 7, 5, 2}, nibblesOf(message), 6);
}

void test_storm_alert_bits() {
    std::string message;
    for (int alert = 0; alert <= 3; ++alert) {
        ASSERT_STATUS(Status::Ok, encodeForecastLong(simpleForecast(), kToday, 31, alert, message));
        TEST_ASSERT_EQUAL_INT(alert * 4, nibblesOf(message)[3]);
    }
    for (int alert : {-1, 4, 256}) {
        ASSERT_STATUS(Status::BadStormAlert,
                      encodeForecastLong(simpleForecast(), kToday, 31, alert, message));
    }
}

void test_forecast_must_start_today() {
    std::string message = "previous";
    ASSERT_STATUS(Status::StaleForecast,
                  encodeForecastLong(simpleForecast(), plusDays(kToday, 1), 31, 0, message));
    TEST_ASSERT_TRUE(message.empty());
    message = "previous";
    ASSERT_STATUS(Status::StaleForecast,
                  encodeForecastShort(simpleForecast(), plusDays(kToday, 1), 31, 0, message));
    TEST_ASSERT_TRUE(message.empty());
    ASSERT_STATUS(Status::BadDate,
                  encodeForecastLong(simpleForecast(), {2026, 12, 32}, 31, 0, message));
}

void test_forecast_frames_reject_bad_input() {
    std::string message;
    ASSERT_STATUS(Status::BadDepartment, encodeForecastLong(simpleForecast(), kToday, 0, 0, message));
    ASSERT_STATUS(Status::BadDepartment, encodeForecastLong(simpleForecast(), kToday, 96, 0, message));
    ASSERT_STATUS(Status::BadDepartment, encodeForecastLong(simpleForecast(), kToday, 287, 0, message));

    Forecast f = simpleForecast();
    f.days[5].tempMin = 13;  // above the maximum
    ASSERT_STATUS(Status::BadTemperature, encodeForecastLong(f, kToday, 31, 0, message));
    f = simpleForecast();
    f.days[0].tempMax = 60;
    ASSERT_STATUS(Status::BadTemperature, encodeForecastLong(f, kToday, 31, 0, message));
    f = simpleForecast();
    f.days[0].tempMin = -41;
    ASSERT_STATUS(Status::BadTemperature, encodeForecastLong(f, kToday, 31, 0, message));
    f = simpleForecast();
    f.days[0].rainLevel = 15;
    ASSERT_STATUS(Status::BadRain, encodeForecastLong(f, kToday, 31, 0, message));
}

void test_wake_up_frame() {
    // EA07, checksum 7+14+10+0+7 = 38 = 0x26. The final 0xB does not fit.
    TEST_ASSERT_EQUAL_STRING("Zp<F", encodeWakeUp().c_str());
}

// --- Hourly data ---

void test_build_forecast_puts_each_slot_in_its_place() {
    Forecast f;
    ASSERT_STATUS(Status::Ok, build(hourlySamples(), f));
    TEST_ASSERT_TRUE(f.firstDay == kToday);
    for (int d = 0; d < 6; ++d) {
        const DayForecast& day = f.days[d];
        TEST_ASSERT_EQUAL_INT(10 * d, day.tempMin);
        TEST_ASSERT_EQUAL_INT(d == 5 ? 56 : 10 * d + 6, day.tempMax);
        // Codes 0, 3, 61, 95: thunderstorm for the day, night icons for the first and last slots.
        const uint8_t icons[] = {0x0A, 0x18, 0x03, 0x04, 0x1D};
        TEST_ASSERT_EQUAL_HEX8_ARRAY(icons, day.icons.data(), 5);
        const uint8_t levels[] = {0, 2, 3, 5, 6, 7};  // 0, 10, 20, 30, 40, 50 %
        TEST_ASSERT_EQUAL_UINT8(levels[d], day.rainLevel);
    }
}

void test_build_forecast_uses_the_middle_hour_for_icons() {
    std::vector<HourlySample> samples = hourlySamples();
    for (HourlySample& s : samples) s.weatherCode = s.hour % 6 == 3 ? 2 : 95;
    Forecast f;
    ASSERT_STATUS(Status::Ok, build(samples, f));
    TEST_ASSERT_EQUAL_HEX8(0x02, f.days[0].icons[0]);
    TEST_ASSERT_EQUAL_HEX8(0x19, f.days[0].icons[1]);
}

void test_build_forecast_day_boundaries() {
    // An extreme at 23:00 belongs to that day, one at 00:00 to the next.
    std::vector<HourlySample> samples = hourlySamples();
    for (HourlySample& s : samples) s.temperature = 10;
    samples[23].temperature = 20;
    samples[24].temperature = 0;
    Forecast f;
    ASSERT_STATUS(Status::Ok, build(samples, f));
    TEST_ASSERT_EQUAL_INT(10, f.days[0].tempMin);
    TEST_ASSERT_EQUAL_INT(20, f.days[0].tempMax);
    TEST_ASSERT_EQUAL_INT(0, f.days[1].tempMin);
    TEST_ASSERT_EQUAL_INT(10, f.days[1].tempMax);
}

void test_build_forecast_rounds_outwards_and_clamps() {
    std::vector<HourlySample> samples = hourlySamples();
    for (HourlySample& s : samples) s.temperature = -0.5f;
    samples[0].temperature = -3.2f;
    samples[1].temperature = 4.1f;
    samples[24].temperature = -48.0f;
    samples[25].temperature = 72.0f;
    Forecast f;
    ASSERT_STATUS(Status::Ok, build(samples, f));
    TEST_ASSERT_EQUAL_INT(-4, f.days[0].tempMin);
    TEST_ASSERT_EQUAL_INT(5, f.days[0].tempMax);
    TEST_ASSERT_EQUAL_INT(-40, f.days[1].tempMin);
    TEST_ASSERT_EQUAL_INT(59, f.days[1].tempMax);
    TEST_ASSERT_EQUAL_INT(-1, f.days[2].tempMin);
    TEST_ASSERT_EQUAL_INT(0, f.days[2].tempMax);
}

void test_build_forecast_ignores_other_days_and_order() {
    std::vector<HourlySample> samples = hourlySamples();
    samples.insert(samples.begin(), {plusDays(kToday, -1), 23, NAN, NAN, kMissingWeatherCode});
    samples.push_back({plusDays(kToday, 6), 0, NAN, NAN, kMissingWeatherCode});
    const std::vector<HourlySample> reversed(samples.rbegin(), samples.rend());
    Forecast a, b;
    ASSERT_STATUS(Status::Ok, build(samples, a));
    ASSERT_STATUS(Status::Ok, build(reversed, b));
    std::string messageA, messageB;
    encodeForecastLong(a, kToday, 31, 0, messageA);
    encodeForecastLong(b, kToday, 31, 0, messageB);
    TEST_ASSERT_EQUAL_STRING(messageA.c_str(), messageB.c_str());
}

void test_build_forecast_across_new_year() {
    const Date dates[] = {{2026, 12, 29}, {2026, 12, 30}, {2026, 12, 31},
                          {2027, 1, 1},   {2027, 1, 2},   {2027, 1, 3}};
    std::vector<HourlySample> samples = hourlySamples();
    for (size_t i = 0; i < samples.size(); ++i) samples[i].date = dates[i / 24];
    Forecast f;
    ASSERT_STATUS(Status::Ok, buildForecast(samples.data(), samples.size(), dates[0], f));
    for (int d = 0; d < 6; ++d) TEST_ASSERT_EQUAL_INT(10 * d, f.days[d].tempMin);
}

void test_build_forecast_for_tomorrow_needs_a_seventh_day() {
    // The 00:00 transmission uses data fetched the evening before.
    std::vector<HourlySample> samples = hourlySamples();
    const Date tomorrow = plusDays(kToday, 1);
    Forecast f;
    ASSERT_STATUS(Status::IncompleteForecast,
                  buildForecast(samples.data(), samples.size(), tomorrow, f));
    for (int h = 0; h < 24; ++h) samples.push_back({plusDays(kToday, 6), h, 20.0f, 0.0f, 0});
    ASSERT_STATUS(Status::Ok, buildForecast(samples.data(), samples.size(), tomorrow, f));
    TEST_ASSERT_TRUE(f.firstDay == tomorrow);
    TEST_ASSERT_EQUAL_INT(10, f.days[0].tempMin);
    TEST_ASSERT_EQUAL_INT(20, f.days[5].tempMin);
}

void test_build_forecast_rejects_unfilled_samples() {
    std::vector<HourlySample> samples;
    for (int i = 0; i < 24 * 6; ++i) {
        HourlySample sample{};
        sample.date = plusDays(kToday, i / 24);
        sample.hour = i % 24;
        samples.push_back(sample);
    }
    Forecast f;
    ASSERT_STATUS(Status::BadTemperature, build(samples, f));
    for (HourlySample& s : samples) s.temperature = 10;
    ASSERT_STATUS(Status::BadRain, build(samples, f));
    for (HourlySample& s : samples) s.rainProbability = 0;
    ASSERT_STATUS(Status::BadWeatherCode, build(samples, f));
}

void test_build_forecast_clears_output_on_error() {
    std::vector<HourlySample> samples = hourlySamples();
    Forecast f;
    ASSERT_STATUS(Status::Ok, build(samples, f));
    samples.pop_back();
    ASSERT_STATUS(Status::IncompleteForecast, build(samples, f));
    TEST_ASSERT_EQUAL_INT(0, f.firstDay.year);
}

void test_build_forecast_rejects_bad_samples() {
    const std::vector<HourlySample> good = hourlySamples();
    Forecast f;
    const auto with = [&](auto change) {
        std::vector<HourlySample> samples = good;
        change(samples[143]);  // very last hour
        return build(samples, f);
    };
    ASSERT_STATUS(Status::BadTemperature, with([](HourlySample& s) { s.temperature = NAN; }));
    ASSERT_STATUS(Status::BadTemperature, with([](HourlySample& s) { s.temperature = INFINITY; }));
    ASSERT_STATUS(Status::BadRain, with([](HourlySample& s) { s.rainProbability = NAN; }));
    ASSERT_STATUS(Status::BadRain, with([](HourlySample& s) { s.rainProbability = -1; }));
    ASSERT_STATUS(Status::BadRain, with([](HourlySample& s) { s.rainProbability = 100.5f; }));
    ASSERT_STATUS(Status::BadWeatherCode,
                  with([](HourlySample& s) { s.weatherCode = kMissingWeatherCode; }));
    ASSERT_STATUS(Status::BadWeatherCode, with([](HourlySample& s) { s.weatherCode = 4; }));
    ASSERT_STATUS(Status::BadDate, with([](HourlySample& s) { s.hour = 24; }));
    ASSERT_STATUS(Status::BadDate, with([](HourlySample& s) { s.date = {2026, 12, 32}; }));
    ASSERT_STATUS(Status::IncompleteForecast, with([](HourlySample& s) { s.hour = 22; }));
    ASSERT_STATUS(Status::IncompleteForecast, buildForecast(good.data(), 120, kToday, f));
    ASSERT_STATUS(Status::IncompleteForecast, buildForecast(nullptr, 0, kToday, f));
    ASSERT_STATUS(Status::BadDate, buildForecast(good.data(), good.size(), {2026, 2, 30}, f));
}

void test_rain_levels() {
    const float percents[] = {0, 5, 10, 20, 25, 30, 40, 50, 60, 70, 75, 80, 90, 95, 98};
    for (uint8_t level = 0; level <= 14; ++level) {
        TEST_ASSERT_EQUAL_UINT8(level, rainLevel(percents[level]));
    }
    TEST_ASSERT_EQUAL_UINT8(14, rainLevel(100));
}

// --- POCSAG ---

uint32_t wordAt(const std::vector<uint8_t>& bytes, size_t index) {
    uint32_t word = 0;
    for (size_t i = 0; i < 4; ++i) word = word << 8 | static_cast<uint8_t>(~bytes[index + i]);
    return word;
}

void test_pocsag_structure() {
    std::vector<uint8_t> bytes;
    ASSERT_STATUS(Status::Ok, buildPocsag("Zp<F", bytes));
    TEST_ASSERT_EQUAL_size_t(104 + 68, bytes.size());
    // Inverted: a preamble of 1010... leaves as 0101...
    for (size_t i = 0; i < 104; ++i) TEST_ASSERT_EQUAL_HEX8(0x55, bytes[i]);
    TEST_ASSERT_EQUAL_HEX32(0x7CD215D8, wordAt(bytes, 104));
    // Address 25176 / 8 = 3147 in bits 30-13, function 3 in bits 12-11.
    TEST_ASSERT_EQUAL_HEX32(3147u << 13 | 3u << 11, wordAt(bytes, 108) & 0xFFFFF800);
    TEST_ASSERT_EQUAL_HEX32(0x80000000, wordAt(bytes, 112) & 0x80000000);
    TEST_ASSERT_EQUAL_HEX32(0x80000000, wordAt(bytes, 116) & 0x80000000);
    for (size_t i = 120; i < bytes.size(); i += 4) {
        TEST_ASSERT_EQUAL_HEX32(0x7A89C197, wordAt(bytes, i));
    }
}

void test_pocsag_batch_counts() {
    const struct { size_t characters, batches; } cases[] = {
        {1, 1}, {4, 1}, {14, 1}, {40, 1}, {41, 2}, {44, 2}, {85, 2}, {86, 3}, {91, 3}};
    for (const auto& c : cases) {
        std::vector<uint8_t> bytes;
        ASSERT_STATUS(Status::Ok, buildPocsag(std::string(c.characters, 'A'), bytes));
        TEST_ASSERT_EQUAL_size_t(104 + 68 * c.batches, bytes.size());
    }
}

void test_pocsag_rejects_bad_messages() {
    std::vector<uint8_t> bytes{1, 2, 3};
    ASSERT_STATUS(Status::BadMessage, buildPocsag("", bytes));
    TEST_ASSERT_TRUE(bytes.empty());
    ASSERT_STATUS(Status::BadMessage, buildPocsag(std::string(92, 'A'), bytes));
    ASSERT_STATUS(Status::BadMessage, buildPocsag("\xE9", bytes));
}

}  // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_character_table);
    RUN_TEST(test_nibbles_pack_into_characters);
    RUN_TEST(test_incomplete_last_character_is_dropped);
    RUN_TEST(test_align_pads_with_zeros);
    RUN_TEST(test_checksum_starts_at_7_and_wraps);
    RUN_TEST(test_hour_encoding);
    RUN_TEST(test_time_frame_layout);
    RUN_TEST(test_time_frame_rejects_bad_input);
    RUN_TEST(test_frame_time_rounds_to_the_nearest_minute);
    RUN_TEST(test_frame_time_follows_dst);
    RUN_TEST(test_day_number);
    RUN_TEST(test_long_forecast_layout);
    RUN_TEST(test_short_forecast_layout);
    RUN_TEST(test_temperature_order_setting);
    RUN_TEST(test_storm_alert_bits);
    RUN_TEST(test_forecast_must_start_today);
    RUN_TEST(test_forecast_frames_reject_bad_input);
    RUN_TEST(test_wake_up_frame);
    RUN_TEST(test_build_forecast_puts_each_slot_in_its_place);
    RUN_TEST(test_build_forecast_uses_the_middle_hour_for_icons);
    RUN_TEST(test_build_forecast_day_boundaries);
    RUN_TEST(test_build_forecast_rounds_outwards_and_clamps);
    RUN_TEST(test_build_forecast_ignores_other_days_and_order);
    RUN_TEST(test_build_forecast_across_new_year);
    RUN_TEST(test_build_forecast_for_tomorrow_needs_a_seventh_day);
    RUN_TEST(test_build_forecast_rejects_unfilled_samples);
    RUN_TEST(test_build_forecast_clears_output_on_error);
    RUN_TEST(test_build_forecast_rejects_bad_samples);
    RUN_TEST(test_rain_levels);
    RUN_TEST(test_pocsag_structure);
    RUN_TEST(test_pocsag_batch_counts);
    RUN_TEST(test_pocsag_rejects_bad_messages);
    return UNITY_END();
}
