// SPDX-License-Identifier: GPL-3.0-only
// Re-encodes frames the original network sent on 11 August 2023, as recorded in CelebWeather's
// src/status.cpp (replayFrames). Some time frames there have a wrong checksum (e.g. "lK&$5Z",
// apparently edited by hand) and are not used.
#include <unity.h>

#include <string>

#include "frames.h"

using namespace starmeteo;

void setUp() {}
void tearDown() {}

namespace {

constexpr Date kDate{2023, 8, 11};

void test_time_with_sixteen_departments() {
    const int departments[] = {2,  10, 27, 28, 45, 51, 60, 75,
                               77, 78, 89, 91, 92, 93, 94, 95};
    std::string message;
    TEST_ASSERT_TRUE(Status::Ok == encodeTime({kDate, 12, 26}, departments, 16, message));
    // The recording stops one character short: our 32nd only holds the constant trailer.
    TEST_ASSERT_EQUAL_size_t(32, message.size());
    TEST_ASSERT_EQUAL_STRING("lL:$5R  9 $*-G%K-Y+FSK-NY=O7Q?,", message.substr(0, 31).c_str());

    TEST_ASSERT_TRUE(Status::Ok == encodeTime({kDate, 12, 46}, departments, 16, message));
    TEST_ASSERT_EQUAL_STRING("lN:$5T  9 $*-G%K-Y+FSK-NY=O7Q?,", message.substr(0, 31).c_str());
}

void test_short_forecast_department_75() {
    Forecast f{};
    f.firstDay = kDate;
    f.days[0] = {18, 28, {{0x0D, 0x18, 0x02, 0x47, 0x1D}}, 0};
    f.days[1] = {19, 26, {{0x0D, 0x1D, 0x0D, 0x01, 0x19}}, 0};
    f.days[2] = {16, 24, {{0x02, 0x99, 0x02, 0x02, 0x99}}, 0};
    f.days[3] = {16, 26, {{0x03, 0x19, 0x03, 0x03, 0x19}}, 0};
    std::string message;
    TEST_ASSERT_TRUE(Status::Ok == encodeForecastShort(f, kDate, 75, 0, message,
                                                       TemperatureOrder::HighFirst));
    TEST_ASSERT_EQUAL_STRING("1+!.:%p-& )''39ED-'0T!&49%8\"F0(\"F69E8s&0,s&;", message.c_str());
}

void test_long_forecast_department_51() {
    Forecast f{};
    f.firstDay = kDate;
    f.days[0] = {11, 31, {{0x47, 0x18, 0x00, 0x02, 0x5A}}, 0};
    f.days[1] = {18, 26, {{0x0D, 0x5A, 0x0D, 0x47, 0x19}}, 0};
    f.days[2] = {12, 24, {{0x02, 0x99, 0x02, 0x02, 0x99}}, 0};
    std::string message;
    TEST_ASSERT_TRUE(Status::Ok == encodeForecastLong(f, kDate, 51, 0, message,
                                                      TemperatureOrder::HighFirst));
    // The recording is cut in the fourth day. Header and three days are exactly 34 characters.
    TEST_ASSERT_EQUAL_STRING(" S!!<5%'&  \"6J9Ep-6pU'&>9%(\"F0(\"F2", message.substr(0, 34).c_str());
}

}  // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_time_with_sixteen_departments);
    RUN_TEST(test_short_forecast_department_75);
    RUN_TEST(test_long_forecast_department_51);
    return UNITY_END();
}
