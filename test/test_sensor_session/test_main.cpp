// SPDX-License-Identifier: GPL-3.0-only
// When the simulated outdoor sensor may send, and when it must not.
#include <unity.h>

#include <cstring>
#include <vector>

#include "sensor_session.h"

void setUp() {}
void tearDown() {}

namespace {

AttemptLog powerUp() {
    AttemptLog log;
    std::memset(&log, 0xA5, sizeof(log));
    return log;
}

struct Sent {
    uint64_t atMs;
    SensorChannel channel;
    Output output;
};

// Asks every 10 ms, as the firmware does.
std::vector<Sent> run(SensorSession& session, uint64_t fromMs, uint64_t toMs) {
    std::vector<Sent> sent;
    for (uint64_t now = fromMs; now < toMs; now += 10) {
        if (const auto packet = session.due(now)) sent.push_back({now, packet->channel, packet->output});
    }
    return sent;
}

void test_nothing_before_start() {
    AttemptLog log = powerUp();
    SensorSession session(log);
    TEST_ASSERT_FALSE(session.isRunning(0));
    TEST_ASSERT_EQUAL(0, run(session, 0, 60000).size());
    TEST_ASSERT_EQUAL(0, session.sessions());
}

void test_channels_take_turns() {
    AttemptLog log = powerUp();
    SensorSession session(log);
    for (Output output : {Output::DryRun, Output::OnAir}) {
        TEST_ASSERT_TRUE(session.start(output, 5003));
        const std::vector<Sent> sent = run(session, 5003, 5003 + 20000);
        TEST_ASSERT_EQUAL(9, sent.size());
        for (size_t i = 0; i < sent.size(); ++i) {
            TEST_ASSERT_EQUAL(5003 + 2000 * (i + 1), sent[i].atMs);
            const SensorChannel order[] = {SensorChannel::Centre, SensorChannel::Low,
                                           SensorChannel::Centre, SensorChannel::High};
            TEST_ASSERT_TRUE(sent[i].channel == order[i % 4]);
            TEST_ASSERT_TRUE(sent[i].output == output);
        }
    }
}

void test_session_ends_by_itself() {
    AttemptLog log = powerUp();
    SensorSession session(log);
    session.start(Output::OnAir, 1000);
    const uint64_t endMs = 1000 + 20 * 60 * 1000;
    TEST_ASSERT_TRUE(session.isRunning(endMs - 1));
    TEST_ASSERT_FALSE(session.isRunning(endMs));
    TEST_ASSERT_EQUAL(599, run(session, 1000, endMs + 3600000).size());
}

void test_stop() {
    AttemptLog log = powerUp();
    SensorSession session(log);
    session.start(Output::OnAir, 0);
    TEST_ASSERT_EQUAL(4, run(session, 0, 9000).size());
    session.stop();
    TEST_ASSERT_FALSE(session.isRunning(9000));
    TEST_ASSERT_EQUAL(0, run(session, 9000, 60000).size());
}

void test_a_pause_keeps_the_rhythm() {
    AttemptLog log = powerUp();
    SensorSession session(log);
    session.start(Output::OnAir, 0);
    TEST_ASSERT_EQUAL(4, run(session, 0, 9000).size());
    // Busy with a pager sequence until the middle of a slot.
    const std::vector<Sent> sent = run(session, 22700, 27000);
    TEST_ASSERT_EQUAL(2, sent.size());
    TEST_ASSERT_EQUAL(24000, sent[0].atMs);
    TEST_ASSERT_TRUE(sent[0].channel == SensorChannel::High);  // slot 12
    TEST_ASSERT_EQUAL(26000, sent[1].atMs);
    TEST_ASSERT_TRUE(sent[1].channel == SensorChannel::Centre);
}

void test_number_of_sessions_on_air() {
    AttemptLog log = powerUp();
    for (uint32_t i = 1; i <= 3; ++i) {
        SensorSession session(log);  // as after a reboot
        TEST_ASSERT_TRUE(session.start(Output::DryRun, 0));
        TEST_ASSERT_TRUE(session.start(Output::OnAir, 0));
        TEST_ASSERT_EQUAL(i, session.sessions());
    }
    SensorSession session(log);
    session.start(Output::DryRun, 0);
    TEST_ASSERT_FALSE(session.start(Output::OnAir, 0));
    TEST_ASSERT_FALSE(session.isRunning(0));
    TEST_ASSERT_EQUAL(0, run(session, 0, 60000).size());
    TEST_ASSERT_EQUAL(3, session.sessions());
    TEST_ASSERT_TRUE(session.start(Output::DryRun, 0));
}

void test_unreadable_count() {
    AttemptLog log = AttemptLog::usedUp();
    TEST_ASSERT_TRUE(log.isValid());
    TEST_ASSERT_FALSE(powerUp().isValid());
    SensorSession session(log);
    TEST_ASSERT_FALSE(session.start(Output::OnAir, 0));
    OneShot shot(log);
    TEST_ASSERT_FALSE(shot.arm(Output::OnAir, 0));
    TEST_ASSERT_TRUE(shot.arm(Output::DryRun, 0));
}

}  // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_nothing_before_start);
    RUN_TEST(test_channels_take_turns);
    RUN_TEST(test_session_ends_by_itself);
    RUN_TEST(test_stop);
    RUN_TEST(test_a_pause_keeps_the_rhythm);
    RUN_TEST(test_number_of_sessions_on_air);
    RUN_TEST(test_unreadable_count);
    return UNITY_END();
}
