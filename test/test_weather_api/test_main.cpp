// SPDX-License-Identifier: GPL-3.0-only
// The answers of Open-Meteo and of Météo-France.
#include <unity.h>

#include <cmath>
#include <string>
#include <vector>

#include "open_meteo_answer.h"
#include "weather_api.h"

using namespace starmeteo;

void setUp() {}
void tearDown() {}

namespace {

void assertStatus(ParseStatus expected, ParseStatus actual) {
    TEST_ASSERT_EQUAL_STRING(toString(expected), toString(actual));
}

std::string replaced(std::string text, const std::string& from, const std::string& to) {
    const size_t at = text.find(from);
    TEST_ASSERT_TRUE_MESSAGE(at != std::string::npos, from.c_str());
    return text.replace(at, from.size(), to);
}

ParseStatus parse(const std::string& json, std::vector<HourlySample>& samples) {
    return parseForecast(json.data(), json.size(), samples);
}

// Open-Meteo ---------------------------------------------------------------------------------------

void test_real_forecast() {
    std::vector<HourlySample> samples;
    assertStatus(ParseStatus::Ok, parse(kOpenMeteoAnswer, samples));
    TEST_ASSERT_EQUAL(7 * 24, samples.size());
    TEST_ASSERT_EQUAL(2026, samples.front().date.year);
    TEST_ASSERT_EQUAL(0, samples.front().hour);
    TEST_ASSERT_EQUAL(2027, samples.back().date.year);
    TEST_ASSERT_EQUAL(2, samples.back().date.day);
    TEST_ASSERT_EQUAL(23, samples.back().hour);

    // Minimum rounded down, maximum rounded up, computed separately from the same answer.
    Forecast forecast;
    TEST_ASSERT_EQUAL(static_cast<int>(Status::Ok),
                      static_cast<int>(buildForecast(samples.data(), samples.size(), {2026, 12, 27},
                                                     forecast)));
    const int lows[] = {8, 9, 7, 7, 4, 4}, highs[] = {12, 13, 11, 10, 8, 6};
    const float rain[] = {98, 13, 5, 95, 54, 61};
    for (int d = 0; d < 6; ++d) {
        TEST_ASSERT_EQUAL(lows[d], forecast.days[d].tempMin);
        TEST_ASSERT_EQUAL(highs[d], forecast.days[d].tempMax);
        TEST_ASSERT_EQUAL(rainLevel(rain[d]), forecast.days[d].rainLevel);
    }
    uint8_t icon = 0;
    iconFor(61, true, icon);
    TEST_ASSERT_EQUAL_HEX8(icon, forecast.days[0].icons[1]);
    iconFor(3, true, icon);
    TEST_ASSERT_EQUAL_HEX8(icon, forecast.days[0].icons[4]);
}

constexpr char kSmall[] =
    R"({"timezone":"Europe/Paris","hourly":{"time":["2027-01-05T00:00","2027-01-05T01:00"],)"
    R"("temperature_2m":[1.5,-2],"precipitation_probability":[0,100],"weather_code":[3,61]}})";

void test_null_values_stay_missing() {
    std::vector<HourlySample> samples;
    assertStatus(ParseStatus::Ok, parse(kSmall, samples));
    TEST_ASSERT_EQUAL_FLOAT(-2, samples[1].temperature);
    TEST_ASSERT_EQUAL_FLOAT(0, samples[0].rainProbability);
    TEST_ASSERT_EQUAL(61, samples[1].weatherCode);

    assertStatus(ParseStatus::Ok, parse(replaced(replaced(replaced(kSmall, "-2]", "null]"), "[0,", "[null,"),
                                                 "61]", "null]"),
                                        samples));
    TEST_ASSERT_TRUE(std::isnan(samples[1].temperature));
    TEST_ASSERT_TRUE(std::isnan(samples[0].rainProbability));
    TEST_ASSERT_EQUAL(kMissingWeatherCode, samples[1].weatherCode);
    TEST_ASSERT_EQUAL_FLOAT(1.5, samples[0].temperature);
}

void test_cut_off_forecast() {
    const std::string answer = kOpenMeteoAnswer;
    std::vector<HourlySample> samples(3);
    for (size_t length = 0; length < answer.size(); length += 97) {
        assertStatus(ParseStatus::BadJson, parse(answer.substr(0, length), samples));
        TEST_ASSERT_EQUAL(0, samples.size());
    }
}

void test_unexpected_forecasts() {
    const std::string bad[] = {
        R"({"error":true,"reason":"Too many requests"})",
        "{}",
        "[]",
        replaced(kSmall, "Europe/Paris", "GMT"),
        replaced(kSmall, "[1.5,-2]", "[1.5]"),
        replaced(kSmall, "[0,100]", "[0]"),
        replaced(kSmall, "[3,61]", "[3]"),
        replaced(kSmall, "\"weather_code\"", "\"weathercode\""),
        replaced(kSmall, "T01:00", "T01:30"),
        replaced(kSmall, "T01:00", "T24:00"),
        replaced(kSmall, "2027-01-05T01:00", "2027-02-30T01:00"),
        replaced(kSmall, "\"2027-01-05T01:00\"", "1799107200"),
    };
    for (const std::string& json : bad) {
        std::vector<HourlySample> samples(3);
        assertStatus(ParseStatus::BadContent, parse(json, samples));
        TEST_ASSERT_EQUAL(0, samples.size());
    }
    std::vector<HourlySample> samples;
    assertStatus(ParseStatus::BadJson, parse("<html>Bad gateway</html>", samples));
}

// Météo-France. Written from the official format description, not from a real answer ----------------

constexpr time_t kNow = 1799143200;    // 2027-01-05 10:00 UTC
constexpr time_t kFrom = 1799154000;   // 13:00 UTC
constexpr time_t kUntil = 1799172000;  // 18:00 UTC

std::string item(const std::string& begin, const std::string& end, const std::string& color) {
    return R"({"begin_time":")" + begin + R"(","end_time":")" + end + R"(","color_id":)" + color + "}";
}
const std::string kAfternoon = item("2027-01-05T13:00:00Z", "2027-01-05T18:00:00Z", "3");

std::string phenomenon(const std::string& id, const std::string& color, const std::string& items) {
    return R"({"phenomenon_id":)" + id + R"(,"phenomenon_max_color_id":)" + color +
           R"(,"timelaps_items":[)" + items + "]}";
}
std::string domain(const std::string& id, const std::string& phenomena) {
    return R"({"domain_id":")" + id + R"(","max_color_id":3,"phenomenon_items":[)" + phenomena + "]}";
}
std::string period(const std::string& name, const std::string& domains) {
    return R"({"echeance":")" + name + R"(","text_items":{"title":"a \"domain_ids\": [ ] \" b","text":["}"]},)" +
           R"("timelaps":{"domain_ids":[)" + domains + R"(]},"max_count_items":[{"color_id":2}]})";
}
std::string document(const std::string& periods) {
    return R"({"product":{"warning_type":"vigilance","periods":[)" + periods +
           R"(]},"meta":{"snapshot_id":"x"}})" + "\n";
}

ParseStatus parse(const std::string& json, int department, std::vector<AlertPeriod>& alerts) {
    size_t at = 0;
    return parseAlerts([&] { return at < json.size() ? static_cast<uint8_t>(json[at++]) : -1; },
                       department, kNow, alerts);
}

size_t countAlerts(const std::string& phenomena, int department = 31) {
    std::vector<AlertPeriod> alerts(5);
    const std::string json = document(period("J", domain("FRA", "") + "," + domain("31", phenomena) +
                                                      "," + domain("3110", "")));
    assertStatus(ParseStatus::Ok, parse(json, department, alerts));
    return alerts.size();
}

void test_which_warnings_count() {
    TEST_ASSERT_EQUAL(0, countAlerts(""));
    TEST_ASSERT_EQUAL(1, countAlerts(phenomenon("\"1\"", "3", kAfternoon)));
    TEST_ASSERT_EQUAL(1, countAlerts(phenomenon("\"3\"", "3", kAfternoon)));
    TEST_ASSERT_EQUAL(1, countAlerts(phenomenon("1", "\"3\"", kAfternoon)));  // either type
    for (const char* other : {"\"2\"", "\"4\"", "\"5\"", "\"6\"", "\"7\"", "\"8\"", "\"9\""}) {
        TEST_ASSERT_EQUAL(0, countAlerts(phenomenon(other, "4", kAfternoon)));
    }
    // Yellow, and the yellow part of an orange warning.
    const std::string yellow = item("2027-01-05T18:00:00Z", "2027-01-05T23:00:00Z", "2");
    TEST_ASSERT_EQUAL(0, countAlerts(phenomenon("\"1\"", "2", yellow)));
    TEST_ASSERT_EQUAL(1, countAlerts(phenomenon("\"1\"", "3", kAfternoon + "," + yellow)));
    TEST_ASSERT_EQUAL(0, countAlerts(phenomenon("\"1\"", "3", yellow)));
    const std::string red = item("2027-01-05T18:00:00Z", "2027-01-05T23:00:00Z", "4");
    TEST_ASSERT_EQUAL(2, countAlerts(phenomenon("\"1\"", "4", kAfternoon + "," + red)));
}

void test_other_departments_are_ignored() {
    std::vector<AlertPeriod> alerts;
    const std::string storm = phenomenon("\"1\"", "3", kAfternoon);
    const std::string json = document(period("J", domain("FRA", storm) + "," + domain("01", storm) + "," +
                                                      domain("31", "") + "," + domain("3110", storm)));
    assertStatus(ParseStatus::Ok, parse(json, 31, alerts));
    TEST_ASSERT_EQUAL(0, alerts.size());
    assertStatus(ParseStatus::Ok, parse(json, 1, alerts));
    TEST_ASSERT_EQUAL(1, alerts.size());
    assertStatus(ParseStatus::BadContent, parse(json, 32, alerts));
}

void test_warning_times() {
    std::vector<AlertPeriod> alerts;
    const std::string tomorrow = item("2027-01-06T13:00:00+00:00", "2027-01-06T18:00:00+00:00", "3");
    const std::string json =
        document(period("J", domain("31", phenomenon("\"1\"", "3", kAfternoon))) + ", " +
                 period("J1", domain("31", phenomenon("\"3\"", "3", tomorrow))));
    assertStatus(ParseStatus::Ok, parse(json, 31, alerts));
    TEST_ASSERT_EQUAL(2, alerts.size());
    TEST_ASSERT_EQUAL(kFrom, alerts[0].begin);
    TEST_ASSERT_EQUAL(kUntil, alerts[0].end);
    TEST_ASSERT_EQUAL(kFrom + 86400, alerts[1].begin);
    TEST_ASSERT_EQUAL(kUntil + 86400, alerts[1].end);

    // Without usable times, better to show the warning.
    for (const std::string& items :
         {std::string(), item("2027-01-05T13:00:00+01:00", "2027-01-05T18:00:00Z", "3"),
          item("soon", "later", "3")}) {
        const std::string untimed = document(period("J", domain("31", phenomenon("\"1\"", "3", items))));
        assertStatus(ParseStatus::Ok, parse(untimed, 31, alerts));
        TEST_ASSERT_EQUAL(1, alerts.size());
        TEST_ASSERT_EQUAL(kNow, alerts[0].begin);
        TEST_ASSERT_EQUAL(kNow + 86400, alerts[0].end);
    }
}

void test_cut_off_or_unexpected_warnings() {
    const std::string storm = domain("31", phenomenon("\"1\"", "3", kAfternoon));
    const std::string json = document(period("J", storm) + "," + period("J1", storm));
    std::vector<AlertPeriod> alerts;
    for (size_t length = 0; length < json.size() - 2; ++length) {
        alerts.resize(3);
        TEST_ASSERT_TRUE(parse(json.substr(0, length), 31, alerts) != ParseStatus::Ok);
        TEST_ASSERT_EQUAL(0, alerts.size());
    }
    // Two departments without a comma between them.
    const std::string broken = document(period("J", storm + domain("32", "")));
    TEST_ASSERT_TRUE(parse(broken, 31, alerts) == ParseStatus::BadJson);
    TEST_ASSERT_EQUAL(0, alerts.size());
    for (const char* bad : {"", "{}", R"({"fault":{"code":900901}})", "<html></html>", "[1,2]",
                            R"({"domain_ids":[]})", R"({"domain_ids":{"31":{}}})"}) {
        TEST_ASSERT_TRUE_MESSAGE(parse(std::string(bad), 31, alerts) != ParseStatus::Ok, bad);
    }
}

}  // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_real_forecast);
    RUN_TEST(test_null_values_stay_missing);
    RUN_TEST(test_cut_off_forecast);
    RUN_TEST(test_unexpected_forecasts);
    RUN_TEST(test_which_warnings_count);
    RUN_TEST(test_other_departments_are_ignored);
    RUN_TEST(test_warning_times);
    RUN_TEST(test_cut_off_or_unexpected_warnings);
    return UNITY_END();
}
