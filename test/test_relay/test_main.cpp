// SPDX-License-Identifier: GPL-3.0-only
// When the relay transmits and downloads, what it sends, and the settings it accepts.
#include <unity.h>

#include <cstdlib>
#include <ctime>
#include <map>
#include <string>
#include <vector>

#include "button.h"
#include "frames.h"
#include "pocsag.h"
#include "schedule.h"
#include "sequence.h"
#include "settings.h"

using namespace starmeteo;

void setUp() {
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
}
void tearDown() {}

#define ASSERT_STATUS(expected, actual) \
    TEST_ASSERT_EQUAL_STRING(toString(expected), toString(actual))

namespace {

constexpr uint32_t kGapMs = 4020;

time_t local(int year, int month, int day, int hour, int minute, int second = 0) {
    std::tm t{};
    t.tm_year = year - 1900;
    t.tm_mon = month - 1;
    t.tm_mday = day;
    t.tm_hour = hour;
    t.tm_min = minute;
    t.tm_sec = second;
    t.tm_isdst = -1;
    return std::mktime(&t);
}

std::string format(time_t time) {
    char text[32];
    std::tm t{};
    localtime_r(&time, &t);
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &t);
    return text;
}

#define ASSERT_TIME(expected, actual) \
    TEST_ASSERT_EQUAL_STRING(format(expected).c_str(), format(actual).c_str())

// Every hour of seven days. The temperature tells the day: `day` degrees at night, plus 10 at noon.
std::vector<HourlySample> weekFrom(const Date& first) {
    std::vector<HourlySample> samples;
    for (int d = 0; d < 7; ++d) {
        const time_t noon = local(first.year, first.month, first.day + d, 12, 0);
        std::tm t{};
        localtime_r(&noon, &t);
        for (int hour = 0; hour < 24; ++hour) {
            HourlySample s;
            s.date = {t.tm_year + 1900, t.tm_mon + 1, t.tm_mday};
            s.hour = hour;
            s.temperature = static_cast<float>(d + (hour == 12 ? 10 : 0));
            s.rainProbability = static_cast<float>(10 * d);
            s.weatherCode = d;  // 0 to 3 are valid, the others are fixed below
            if (d > 3) s.weatherCode = 61;
            samples.push_back(s);
        }
    }
    return samples;
}

// The transmission schedule ------------------------------------------------------------------------

void test_a_whole_year() {
    // Asks every 7 s, from one New Year to after the next one, across both clock changes.
    TransmitSchedule schedule;
    std::map<std::string, int> perDay;
    int total = 0;
    for (time_t now = local(2026, 12, 31, 12, 30); now < local(2028, 1, 2, 0, 0); now += 7) {
        const auto planned = schedule.due(now);
        if (!planned) continue;
        schedule.markSent(*planned);
        TEST_ASSERT_LESS_THAN(7, now - *planned);
        std::tm t{};
        localtime_r(&*planned, &t);
        TEST_ASSERT_EQUAL(0, t.tm_hour % 6);
        TEST_ASSERT_EQUAL(1, t.tm_min);
        TEST_ASSERT_EQUAL(0, t.tm_sec);
        ++perDay[format(*planned).substr(0, 10)];
        ++total;
    }
    TEST_ASSERT_EQUAL(1 + 366 * 4, total);  // 31 December at 18 h, then 2027 and 1 January 2028
    for (const auto& day : perDay) {
        TEST_ASSERT_EQUAL_MESSAGE(day.first == "2026-12-31" ? 1 : 4, day.second, day.first.c_str());
    }
}

void test_only_during_the_window() {
    const TransmitSchedule schedule;
    const time_t planned = local(2027, 1, 5, 6, 1);
    TEST_ASSERT_FALSE(schedule.due(planned - 1).has_value());
    for (int late : {0, 1, 90}) ASSERT_TIME(planned, schedule.due(planned + late).value_or(0));
    TEST_ASSERT_FALSE(schedule.due(planned + 91).has_value());
}

void test_never_twice() {
    const time_t planned = local(2027, 1, 5, 6, 1);
    TransmitSchedule schedule;
    schedule.markSent(planned);
    TEST_ASSERT_FALSE(schedule.due(planned + 5).has_value());
    // After a reboot, with the value from flash.
    TEST_ASSERT_FALSE(TransmitSchedule(planned).due(planned + 30).has_value());
    // The clock goes back a little, then a lot.
    TEST_ASSERT_FALSE(TransmitSchedule(planned).due(planned - 6 * 3600 + 10).has_value());
    TEST_ASSERT_TRUE(TransmitSchedule(planned).due(planned + 6 * 3600).has_value());
    // A saved time from a clock that was years ahead must not block everything.
    TEST_ASSERT_TRUE(TransmitSchedule(planned + 40000000).due(planned).has_value());
}

void test_waits_for_a_missing_forecast() {
    const time_t planned = local(2027, 1, 5, 18, 1);
    const TransmitSchedule schedule;
    TEST_ASSERT_TRUE(schedule.due(planned, true).has_value());
    TEST_ASSERT_FALSE(schedule.due(planned, false).has_value());
    TEST_ASSERT_FALSE(schedule.due(planned + 59, false).has_value());
    ASSERT_TIME(planned, schedule.due(planned + 60, false).value_or(0));
    ASSERT_TIME(planned, schedule.due(planned + 90, false).value_or(0));
    TEST_ASSERT_FALSE(schedule.due(planned + 91, false).has_value());
}

void test_nothing_before_the_clock_is_set() {
    const TransmitSchedule schedule;
    // The board starts in 1970, at midnight UTC, which is 01:00 here.
    for (time_t now = 0; now < 86400; now += 30) {
        TEST_ASSERT_FALSE(schedule.due(now).has_value());
        TEST_ASSERT_FALSE(DownloadSchedule(20).due(now));
    }
}

void test_next_transmission() {
    ASSERT_TIME(local(2027, 1, 5, 6, 1), TransmitSchedule::next(local(2027, 1, 5, 0, 1)));
    ASSERT_TIME(local(2027, 1, 5, 0, 1), TransmitSchedule::next(local(2027, 1, 5, 0, 0, 59)));
    ASSERT_TIME(local(2027, 1, 1, 0, 1), TransmitSchedule::next(local(2026, 12, 31, 18, 1)));
    // Clock changes: 28 March and 31 October 2027.
    ASSERT_TIME(local(2027, 3, 28, 6, 1), TransmitSchedule::next(local(2027, 3, 28, 1, 59)));
    ASSERT_TIME(local(2027, 10, 31, 6, 1), TransmitSchedule::next(local(2027, 10, 31, 1, 59)));
}

// Downloads ----------------------------------------------------------------------------------------

void test_downloads_stay_away_from_transmissions() {
    for (int hour : {0, 6, 12, 18}) {
        const time_t planned = local(2027, 1, 5, hour, 1);
        TEST_ASSERT_TRUE(TransmitSchedule::mayDownload(planned - 181));
        for (int s = -180; s <= 120; ++s) TEST_ASSERT_FALSE(TransmitSchedule::mayDownload(planned + s));
        TEST_ASSERT_TRUE(TransmitSchedule::mayDownload(planned + 121));
        DownloadSchedule downloads(25);
        TEST_ASSERT_TRUE(downloads.due(planned));  // nothing to send yet, so it can't wait
        downloads.failed(planned - 60);
        TEST_ASSERT_TRUE(downloads.due(planned));
        downloads.succeeded(planned - 3600);
        TEST_ASSERT_FALSE(downloads.due(planned));
        TEST_ASSERT_FALSE(downloads.due(planned + 120));
        TEST_ASSERT_TRUE(downloads.due(planned + 121));
    }
}

void test_hourly_downloads() {
    DownloadSchedule downloads(25);
    const time_t start = local(2027, 1, 5, 14, 3, 20);
    TEST_ASSERT_TRUE(downloads.due(start));
    downloads.succeeded(start + 4);
    TEST_ASSERT_FALSE(downloads.due(local(2027, 1, 5, 14, 24, 59)));
    TEST_ASSERT_TRUE(downloads.due(local(2027, 1, 5, 14, 25)));
    downloads.succeeded(local(2027, 1, 5, 14, 25, 10));
    TEST_ASSERT_FALSE(downloads.due(local(2027, 1, 5, 15, 24, 59)));
    TEST_ASSERT_TRUE(downloads.due(local(2027, 1, 5, 15, 25)));
}

void test_downloads_after_a_clock_correction() {
    DownloadSchedule downloads(25);
    downloads.succeeded(local(2028, 1, 5, 14, 25));  // a year ahead
    TEST_ASSERT_TRUE(downloads.due(local(2027, 1, 5, 14, 30)));
    downloads.succeeded(local(2027, 1, 5, 14, 25));  // the longest normal wait
    TEST_ASSERT_FALSE(downloads.due(local(2027, 1, 5, 14, 25)));
}

void test_downloads_after_failures() {
    DownloadSchedule downloads(25);
    time_t now = local(2027, 1, 5, 14, 30);
    for (int delay : {60, 300, 900, 900}) {
        downloads.failed(now);
        TEST_ASSERT_FALSE(downloads.due(now + delay - 1));
        now += delay;
        TEST_ASSERT_TRUE(downloads.due(now));
    }
    downloads.succeeded(now);
    downloads.failed(now);  // starts again from the shortest delay
    TEST_ASSERT_TRUE(downloads.due(now + 60));
}

// Sequences ----------------------------------------------------------------------------------------

std::vector<uint8_t> pocsag(const std::string& message) {
    std::vector<uint8_t> bytes;
    ASSERT_STATUS(Status::Ok, buildPocsag(message, bytes));
    return bytes;
}

std::vector<uint8_t> forecastFrame(const WeatherData& weather, const Date& today, int stormAlert) {
    Forecast forecast;
    std::string message;
    ASSERT_STATUS(Status::Ok,
                  buildForecast(weather.samples.data(), weather.samples.size(), today, forecast));
    ASSERT_STATUS(Status::Ok, encodeForecastLong(forecast, today, 31, stormAlert, message));
    return pocsag(message);
}

std::vector<uint8_t> timeFrame(const DateTime& time) {
    const int department = 31;
    std::string message;
    ASSERT_STATUS(Status::Ok, encodeTime(time, &department, 1, message));
    return pocsag(message);
}

WeatherData weatherAt(time_t downloadedAt, const Date& first) {
    WeatherData weather;
    weather.samples = weekFrom(first);
    weather.samplesAt = weather.alertsAt = downloadedAt;
    return weather;
}

void test_complete_sequence() {
    const WeatherData weather = weatherAt(local(2027, 1, 5, 11, 25), {2027, 1, 5});
    Sequence sequence;
    ASSERT_STATUS(Status::Ok,
                  buildSequence(weather, 31, local(2027, 1, 5, 12, 1), kGapMs, sequence));
    TEST_ASSERT_EQUAL(3, sequence.frames.size());
    ASSERT_STATUS(Status::Ok, sequence.forecastStatus);
    TEST_ASSERT_EQUAL_STRING("0xE", sequence.frames[0].name);
    TEST_ASSERT_TRUE(sequence.frames[0].bytes == pocsag(encodeWakeUp()));
    TEST_ASSERT_TRUE(sequence.frames[1].bytes == timeFrame({{2027, 1, 5}, 12, 1}));
    TEST_ASSERT_TRUE(sequence.frames[2].bytes == forecastFrame(weather, {2027, 1, 5}, 0));
    TEST_ASSERT_FALSE(sequence.stormAlert);
}

void test_midnight_uses_the_new_day() {
    // Downloaded the day before, for the 00:01 transmission.
    const WeatherData weather = weatherAt(local(2026, 12, 31, 23, 25), {2026, 12, 31});
    Sequence sequence;
    ASSERT_STATUS(Status::Ok, buildSequence(weather, 31, local(2027, 1, 1, 0, 1), kGapMs, sequence));
    ASSERT_STATUS(Status::Ok, sequence.forecastStatus);
    TEST_ASSERT_TRUE(sequence.frames[1].bytes == timeFrame({{2027, 1, 1}, 0, 1}));
    TEST_ASSERT_TRUE(sequence.frames[2].bytes == forecastFrame(weather, {2027, 1, 1}, 0));

    // A sequence started by hand just before midnight: each frame has the date at which it leaves.
    ASSERT_STATUS(Status::Ok,
                  buildSequence(weather, 31, local(2026, 12, 31, 23, 59, 51), kGapMs, sequence));
    TEST_ASSERT_TRUE(sequence.frames[2].bytes == forecastFrame(weather, {2027, 1, 1}, 0));
}

void test_time_is_sent_without_a_forecast() {
    const time_t now = local(2027, 1, 5, 12, 1);
    WeatherData missing;
    WeatherData old = weatherAt(now - kMaxForecastAge - 3600, {2027, 1, 4});
    WeatherData incomplete = weatherAt(now - 600, {2027, 1, 5});
    incomplete.samples[30].temperature = NAN;
    const struct {
        const WeatherData& weather;
        Status status;
    } cases[] = {{missing, Status::IncompleteForecast},
                 {old, Status::StaleForecast},
                 {incomplete, Status::BadTemperature}};
    for (const auto& c : cases) {
        Sequence sequence;
        ASSERT_STATUS(Status::Ok, buildSequence(c.weather, 31, now, kGapMs, sequence));
        ASSERT_STATUS(c.status, sequence.forecastStatus);
        TEST_ASSERT_EQUAL(2, sequence.frames.size());
        TEST_ASSERT_TRUE(sequence.frames[1].bytes == timeFrame({{2027, 1, 5}, 12, 1}));
    }
    // Just young enough.
    Sequence sequence;
    ASSERT_STATUS(Status::Ok, buildSequence(weatherAt(now - 23 * 3600, {2027, 1, 4}), 31, now, kGapMs,
                                            sequence));
    ASSERT_STATUS(Status::Ok, sequence.forecastStatus);
}

void test_bad_department_sends_nothing() {
    Sequence sequence;
    ASSERT_STATUS(Status::BadDepartment,
                  buildSequence({}, 0, local(2027, 1, 5, 12, 1), kGapMs, sequence));
    TEST_ASSERT_EQUAL(0, sequence.frames.size());
}

void test_storm_alert_covers_the_next_six_hours() {
    const time_t now = local(2027, 1, 5, 12, 1);
    const time_t hour = 3600;
    const struct {
        time_t begin, end;
        bool alert;
    } cases[] = {
        {now - 5 * hour, now, false},          {now - 5 * hour, now + hour, true},
        {now + 5 * hour, now + 9 * hour, true}, {now + 6 * hour + 60, now + 9 * hour, false},
        {now - hour, now + 20 * hour, true},
    };
    for (const auto& c : cases) {
        WeatherData weather = weatherAt(now - 600, {2027, 1, 5});
        weather.alerts = {{0, 1}, {c.begin, c.end}};
        Sequence sequence;
        ASSERT_STATUS(Status::Ok, buildSequence(weather, 31, now, kGapMs, sequence));
        TEST_ASSERT_EQUAL(c.alert, sequence.stormAlert);
        TEST_ASSERT_TRUE(sequence.frames[2].bytes ==
                         forecastFrame(weather, {2027, 1, 5}, c.alert ? 1 : 0));
    }
}

void test_alert_limits() {
    const std::vector<AlertPeriod> alerts{{100, 200}};
    TEST_ASSERT_FALSE(alertBetween(alerts, 200, 300));
    TEST_ASSERT_TRUE(alertBetween(alerts, 199, 300));
    TEST_ASSERT_TRUE(alertBetween(alerts, 50, 101));
    TEST_ASSERT_FALSE(alertBetween(alerts, 50, 100));
    TEST_ASSERT_FALSE(alertBetween({}, 0, 1000));
}

void test_forecast_must_cover_tomorrow_too() {
    const std::vector<HourlySample> week = weekFrom({2027, 1, 5});
    ASSERT_STATUS(Status::Ok, checkForecast(week, local(2027, 1, 5, 15, 0)));
    ASSERT_STATUS(Status::Ok, checkForecast(week, local(2027, 1, 5, 23, 59)));
    ASSERT_STATUS(Status::IncompleteForecast, checkForecast(week, local(2027, 1, 6, 0, 1)));
    ASSERT_STATUS(Status::IncompleteForecast, checkForecast({}, local(2027, 1, 5, 15, 0)));
    // On the day of a clock change.
    ASSERT_STATUS(Status::Ok, checkForecast(weekFrom({2027, 3, 28}), local(2027, 3, 28, 0, 30)));
    ASSERT_STATUS(Status::Ok, checkForecast(weekFrom({2027, 10, 31}), local(2027, 10, 31, 23, 30)));
}

// Settings -----------------------------------------------------------------------------------------

SettingsForm goodForm() { return {"Maison", "correct horse", "48.8534", "2.3488", "75", "", false}; }

void test_good_settings() {
    Settings s;
    TEST_ASSERT_NULL(parseSettings(goodForm(), s));
    TEST_ASSERT_EQUAL_STRING("Maison", s.ssid.c_str());
    TEST_ASSERT_EQUAL_STRING("correct horse", s.password.c_str());
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 48.85, s.latitude);  // rounded
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 2.35, s.longitude);
    TEST_ASSERT_EQUAL(75, s.department);
    TEST_ASSERT_TRUE(isValid(s));

    SettingsForm form = goodForm();
    form.latitude = " 43,6 ";
    form.longitude = "-1,449";
    form.department = "05";
    form.password = "";
    form.alertKey = " " + std::string(3000, 'k') + "\r\n";
    TEST_ASSERT_NULL(parseSettings(form, s));
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 43.6, s.latitude);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, -1.45, s.longitude);
    TEST_ASSERT_EQUAL(5, s.department);
    TEST_ASSERT_EQUAL(3000, s.alertKey.size());
}

void test_bad_settings() {
    const auto refuse = [](std::string SettingsForm::*field, const std::string& value) {
        SettingsForm form = goodForm();
        form.*field = value;
        Settings s;
        s.ssid = "before";
        TEST_ASSERT_NOT_NULL_MESSAGE(parseSettings(form, s), value.c_str());
        TEST_ASSERT_EQUAL_STRING("before", s.ssid.c_str());
    };
    refuse(&SettingsForm::ssid, "");
    refuse(&SettingsForm::ssid, std::string(33, 'a'));
    refuse(&SettingsForm::password, "short");
    refuse(&SettingsForm::password, std::string(64, 'a'));
    for (const char* text : {"", "abc", "48.8.5", "48-8", "nan", "1e3", "40.9", "51.6", "2.3488", "-"}) {
        refuse(&SettingsForm::latitude, text);
    }
    for (const char* text : {"", "48.8534", "-5.6", "10.1"}) refuse(&SettingsForm::longitude, text);
    for (const char* text : {"", "0", "96", "2A", "-1", "31.5", "99999999999", "971"}) {
        refuse(&SettingsForm::department, text);
    }
    refuse(&SettingsForm::alertKey, "two words");
    refuse(&SettingsForm::alertKey, "line\nbreak");
    refuse(&SettingsForm::alertKey, std::string(3501, 'a'));
    TEST_ASSERT_FALSE(isValid(Settings{}));
}

void test_empty_secrets_are_kept() {
    SettingsForm form = goodForm();
    form.alertKey = "key";
    Settings s;
    TEST_ASSERT_NULL(parseSettings(form, s));
    form.password = form.alertKey = "";
    TEST_ASSERT_NULL(parseSettings(form, s));
    TEST_ASSERT_EQUAL_STRING("correct horse", s.password.c_str());
    TEST_ASSERT_EQUAL_STRING("key", s.alertKey.c_str());
    // The password belongs to one network. An empty one then means an open network.
    form.ssid = "Autre";
    TEST_ASSERT_NULL(parseSettings(form, s));
    TEST_ASSERT_EQUAL_STRING("", s.password.c_str());
    TEST_ASSERT_EQUAL_STRING("key", s.alertKey.c_str());
    form.removeAlertKey = true;
    TEST_ASSERT_NULL(parseSettings(form, s));
    TEST_ASSERT_EQUAL_STRING("", s.alertKey.c_str());
}

// Button -------------------------------------------------------------------------------------------

struct Presses {
    int shortOnes = 0, longOnes = 0;
};

// Holds the button for the given durations, with 200 ms between them, and polls every 10 ms.
Presses press(Button& button, std::initializer_list<int> durationsMs, uint64_t& now) {
    Presses presses;
    const auto hold = [&](bool pressed, int ms) {
        for (int t = 0; t < ms; t += 10, now += 10) {
            const ButtonEvent event = button.update(pressed, now);
            if (event == ButtonEvent::ShortPress) ++presses.shortOnes;
            if (event == ButtonEvent::LongPress) ++presses.longOnes;
        }
    };
    hold(false, 200);
    for (int duration : durationsMs) {
        hold(true, duration);
        hold(false, 200);
    }
    return presses;
}

void test_button() {
    Button button;
    uint64_t now = 0;
    const Presses presses = press(button, {20, 100, 4900, 5100, 20000, 60}, now);
    TEST_ASSERT_EQUAL(3, presses.shortOnes);
    TEST_ASSERT_EQUAL(2, presses.longOnes);

    // Held since boot.
    Button held;
    for (now = 0; now < 20000; now += 10) {
        TEST_ASSERT_TRUE(held.update(true, now) == ButtonEvent::None);
    }
    TEST_ASSERT_EQUAL(1, press(held, {100}, now).shortOnes);

    // Pressed, then the caller is busy.
    for (int i = 0; i < 10; ++i, now += 10) held.update(true, now);
    held.ignoreUntilReleased();
    now += 12000;
    for (int i = 0; i < 1000; ++i, now += 10) {
        TEST_ASSERT_TRUE(held.update(true, now) == ButtonEvent::None);
    }
    TEST_ASSERT_EQUAL(0, press(held, {}, now).shortOnes);
    TEST_ASSERT_EQUAL(1, press(held, {100}, now).shortOnes);

    // Pressed while the caller was busy, and still held afterwards.
    held.ignoreUntilReleased();
    for (int i = 0; i < 1000; ++i, now += 10) {
        TEST_ASSERT_TRUE(held.update(true, now) == ButtonEvent::None);
    }
    TEST_ASSERT_EQUAL(0, press(held, {}, now).shortOnes);
}

}  // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_whole_year);
    RUN_TEST(test_only_during_the_window);
    RUN_TEST(test_never_twice);
    RUN_TEST(test_waits_for_a_missing_forecast);
    RUN_TEST(test_nothing_before_the_clock_is_set);
    RUN_TEST(test_next_transmission);
    RUN_TEST(test_downloads_stay_away_from_transmissions);
    RUN_TEST(test_hourly_downloads);
    RUN_TEST(test_downloads_after_a_clock_correction);
    RUN_TEST(test_downloads_after_failures);
    RUN_TEST(test_complete_sequence);
    RUN_TEST(test_midnight_uses_the_new_day);
    RUN_TEST(test_time_is_sent_without_a_forecast);
    RUN_TEST(test_bad_department_sends_nothing);
    RUN_TEST(test_storm_alert_covers_the_next_six_hours);
    RUN_TEST(test_alert_limits);
    RUN_TEST(test_forecast_must_cover_tomorrow_too);
    RUN_TEST(test_good_settings);
    RUN_TEST(test_bad_settings);
    RUN_TEST(test_empty_secrets_are_kept);
    RUN_TEST(test_button);
    return UNITY_END();
}
