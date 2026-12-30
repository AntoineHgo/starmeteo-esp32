// SPDX-License-Identifier: GPL-3.0-only
// Outdoor sensor packets, compared with what real sensors sent.
#include <unity.h>

#include <vector>

#include "outdoor_sensor.h"

using namespace starmeteo;

void setUp() {}
void tearDown() {}

namespace {

void assertPacket(const std::vector<uint8_t>& data, const SensorReading& reading) {
    std::vector<uint8_t> expected = {0xAA, 0xAA, 0xAA, 0x2D, 0xD4};
    expected.insert(expected.end(), data.begin(), data.end());
    expected.push_back(0xAA);
    std::vector<uint8_t> actual;
    TEST_ASSERT_EQUAL_STRING("ok", toString(encodeSensorPacket(reading, actual)));
    TEST_ASSERT_EQUAL(kSensorPacketBytes, actual.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected.data(), actual.data(), expected.size());
}

// Demodulated from the recordings in github.com/merbanan/rtl_433_tests,
// tests/lacrosse/tx29-it_tx35dth-it. The readings are those that rtl_433 gives for them.
void test_recorded_packets() {
    assertPacket({0x92, 0x84, 0x48, 0x6A, 0xEC}, {10, false, 48, kNoHumidity});
    assertPacket({0x93, 0xC4, 0x01, 0x6A, 0xCF}, {15, false, 1, kNoHumidity});
    assertPacket({0x92, 0xA6, 0x38, 0x6A, 0x22}, {10, true, 238, kNoHumidity});
    assertPacket({0x96, 0xA6, 0x41, 0x22, 0x50}, {26, true, 241, 34});
}

// Example in the README of LaCrosseITPlusReader.
void test_documented_packet() {
    assertPacket({0x98, 0x45, 0x40, 0x6A, 0xA1}, {33, false, 140, kNoHumidity});
}

// Everything but the checksum, worked out by hand.
void test_negative_temperatures_and_limits() {
    const struct {
        SensorReading reading;
        std::vector<uint8_t> data;
    } cases[] = {
        {{0, false, -400, 0}, {0x90, 0x00, 0x00, 0x00}},
        {{0, false, -1, 50}, {0x90, 0x03, 0x99, 0x32}},
        {{1, false, -123, 100}, {0x90, 0x42, 0x77, 0x64}},
        {{63, true, 599, 99}, {0x9F, 0xE9, 0x99, 0x63}},
    };
    for (const auto& c : cases) {
        std::vector<uint8_t> bytes;
        TEST_ASSERT_EQUAL_STRING("ok", toString(encodeSensorPacket(c.reading, bytes)));
        TEST_ASSERT_EQUAL_HEX8_ARRAY(c.data.data(), bytes.data() + 5, c.data.size());
    }
}

void test_bad_input() {
    const struct {
        SensorReading reading;
        Status status;
    } cases[] = {
        {{-1, false, 0, 50}, Status::BadSensorId},
        {{64, false, 0, 50}, Status::BadSensorId},
        {{0, false, -401, 50}, Status::BadTemperature},
        {{0, false, 600, 50}, Status::BadTemperature},
        {{0, false, 0, -1}, Status::BadHumidity},
        {{0, false, 0, 101}, Status::BadHumidity},
        {{0, false, 0, 107}, Status::BadHumidity},
    };
    for (const auto& c : cases) {
        std::vector<uint8_t> bytes = {1, 2, 3};
        TEST_ASSERT_EQUAL_STRING(toString(c.status), toString(encodeSensorPacket(c.reading, bytes)));
        TEST_ASSERT_TRUE(bytes.empty());
    }
}

}  // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_recorded_packets);
    RUN_TEST(test_documented_packet);
    RUN_TEST(test_negative_temperatures_and_limits);
    RUN_TEST(test_bad_input);
    return UNITY_END();
}
