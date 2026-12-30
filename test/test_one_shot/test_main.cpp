// SPDX-License-Identifier: GPL-3.0-only
// When the firmware may send a test sequence, and when it must not.
#include <unity.h>

#include <cstring>

#include "one_shot.h"

void setUp() {}
void tearDown() {}

namespace {

constexpr uint64_t kMinute = 60 * 1000;

AttemptLog powerUp(int fill = 0xA5) {
    AttemptLog log;
    std::memset(&log, fill, sizeof(log));
    return log;
}

void assertNothing(const std::optional<Output>& output) { TEST_ASSERT_FALSE(output.has_value()); }
void assertOutput(Output expected, const std::optional<Output>& output) {
    TEST_ASSERT_TRUE(output.has_value());
    TEST_ASSERT_TRUE(expected == *output);
}

void test_nothing_without_arming() {
    AttemptLog log = powerUp();
    OneShot shot(log);
    for (uint64_t now : {0ULL, 1000ULL, 1ULL << 32}) {
        TEST_ASSERT_FALSE(shot.isArmed(now));
        assertNothing(shot.fire(now));
    }
    TEST_ASSERT_EQUAL(0, shot.attempts());
}

void test_once_per_arming_with_the_armed_output() {
    AttemptLog log = powerUp();
    OneShot shot(log);
    for (Output output : {Output::DryRun, Output::OnAir}) {
        TEST_ASSERT_TRUE(shot.arm(output, 1000));
        TEST_ASSERT_TRUE(shot.isArmed(2000));
        assertOutput(output, shot.fire(2000));
        TEST_ASSERT_FALSE(shot.isArmed(2001));
        assertNothing(shot.fire(2001));
    }
    // The last arming wins.
    shot.arm(Output::OnAir, 3000);
    shot.arm(Output::DryRun, 3001);
    assertOutput(Output::DryRun, shot.fire(3002));
}

void test_disarm() {
    AttemptLog log = powerUp();
    OneShot shot(log);
    shot.arm(Output::OnAir, 1000);
    shot.disarm();
    TEST_ASSERT_FALSE(shot.isArmed(1001));
    assertNothing(shot.fire(1001));
}

void test_arming_expires() {
    // The second start time makes a 32-bit counter wrap around while armed.
    for (uint64_t start : {uint64_t{1000}, (uint64_t{1} << 32) - kMinute}) {
        AttemptLog log = powerUp();
        OneShot shot(log);
        shot.arm(Output::OnAir, start);
        TEST_ASSERT_TRUE(shot.isArmed(start + 10 * kMinute - 1));
        TEST_ASSERT_FALSE(shot.isArmed(start + 10 * kMinute));
        // Also when a 32-bit counter would be back in the armed period.
        TEST_ASSERT_FALSE(shot.isArmed(start + (uint64_t{1} << 32) + 1));
        assertNothing(shot.fire(start + 10 * kMinute));
        TEST_ASSERT_EQUAL(0, shot.attempts());

        shot.arm(Output::OnAir, start);
        assertOutput(Output::OnAir, shot.fire(start + 10 * kMinute - 1));
    }
}

void test_reboot_disarms_but_keeps_the_count() {
    AttemptLog log = powerUp();
    {
        OneShot shot(log);
        shot.arm(Output::OnAir, 1000);
        shot.fire(1001);
        shot.arm(Output::OnAir, 2000);
    }
    OneShot shot(log);
    TEST_ASSERT_FALSE(shot.isArmed(2001));
    assertNothing(shot.fire(2001));
    TEST_ASSERT_EQUAL(1, shot.attempts());
}

void test_four_attempts_on_air() {
    for (int fill : {0x00, 0xA5, 0xFF}) {
        AttemptLog log = powerUp(fill);
        for (uint32_t i = 0; i < 4; ++i) {
            OneShot shot(log);  // rebooted every time
            TEST_ASSERT_EQUAL(i, shot.attempts());
            TEST_ASSERT_TRUE(shot.arm(Output::OnAir, 1000));
            assertOutput(Output::OnAir, shot.fire(1001));
        }
        OneShot shot(log);
        // A refused arming also cancels the previous one.
        TEST_ASSERT_TRUE(shot.arm(Output::DryRun, 1000));
        TEST_ASSERT_FALSE(shot.arm(Output::OnAir, 1000));
        assertNothing(shot.fire(1001));
        TEST_ASSERT_EQUAL(4, shot.attempts());
        // Dry runs still work.
        TEST_ASSERT_TRUE(shot.arm(Output::DryRun, 1000));
        assertOutput(Output::DryRun, shot.fire(1001));
    }
}

void test_dry_runs_are_not_counted() {
    AttemptLog log = powerUp();
    OneShot shot(log);
    for (int i = 0; i < 10; ++i) {
        shot.arm(Output::DryRun, 1000);
        shot.fire(1001);
    }
    TEST_ASSERT_EQUAL(0, shot.attempts());
}

// Runs the button for a while and counts the presses.
int hold(ButtonPress& button, bool pressed, uint64_t& now, int ms) {
    int presses = 0;
    for (int i = 0; i < ms; i += 10, now += 10) presses += button.update(pressed, now);
    return presses;
}

void test_button() {
    ButtonPress button;
    uint64_t now = 0;
    TEST_ASSERT_EQUAL(0, hold(button, false, now, 200));
    TEST_ASSERT_EQUAL(1, hold(button, true, now, 5000));
    TEST_ASSERT_EQUAL(0, hold(button, false, now, 200));
    TEST_ASSERT_EQUAL(1, hold(button, true, now, 200));
    TEST_ASSERT_EQUAL(0, hold(button, false, now, 200));
    // Glitches shorter than 30 ms.
    for (int i = 0; i < 20; ++i) {
        TEST_ASSERT_EQUAL(0, hold(button, true, now, 20));
        TEST_ASSERT_EQUAL(0, hold(button, false, now, 20));
    }
}

void test_button_held_since_boot() {
    ButtonPress button;
    uint64_t now = 0;
    TEST_ASSERT_EQUAL(0, hold(button, true, now, 60000));
    TEST_ASSERT_EQUAL(0, hold(button, false, now, 100));
    TEST_ASSERT_EQUAL(1, hold(button, true, now, 100));
}

}  // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_nothing_without_arming);
    RUN_TEST(test_once_per_arming_with_the_armed_output);
    RUN_TEST(test_disarm);
    RUN_TEST(test_arming_expires);
    RUN_TEST(test_reboot_disarms_but_keeps_the_count);
    RUN_TEST(test_four_attempts_on_air);
    RUN_TEST(test_dry_runs_are_not_counted);
    RUN_TEST(test_button);
    RUN_TEST(test_button_held_since_boot);
    return UNITY_END();
}
