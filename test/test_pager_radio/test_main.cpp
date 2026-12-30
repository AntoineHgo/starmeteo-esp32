// SPDX-License-Identifier: GPL-3.0-only
// Runs the radio driver against a simulated RFM69.
#include <unity.h>

#include <cstring>
#include <string>
#include <vector>

#include "fake_rf69.h"
#include "frames.h"
#include "outdoor_sensor.h"
#include "pager_radio.h"
#include "pocsag.h"

using Frame = std::vector<uint8_t>;

void setUp() {}
void tearDown() {}

namespace {

constexpr uint64_t kMsPerHour = 3600000;

struct Bench {
    explicit Bench(uint64_t startMs = 1000)
        : chip(startMs),
          module(&chip, FakeRf69::kNss, FakeRf69::kDio0, FakeRf69::kReset, FakeRf69::kDio1),
          radio(&module, log) {
        std::memset(&log, 0xA5, sizeof(log));  // as after a power-up
    }

    void begin() {
        TEST_ASSERT_EQUAL_STRING("ok", toString(radio.begin()));
        waitMs(4001);
        chip.clearLog();
    }
    void waitMs(uint64_t ms) { chip.advanceUs(ms * 1000); }

    FakeRf69 chip;
    Module module;
    AirtimeLog log;
    PagerRadio radio;
};

void assertStatus(RadioStatus expected, RadioStatus actual) {
    TEST_ASSERT_EQUAL_STRING(toString(expected), toString(actual));
}

void assertStopped(const FakeRf69& chip) {
    TEST_ASSERT_FALSE(chip.transmitting());
    TEST_ASSERT_EQUAL_HEX8(0x04, chip.reg(0x01));
    TEST_ASSERT_EQUAL_HEX8(0x00, chip.reg(0x11));
    TEST_ASSERT_EQUAL_HEX8(0x00, chip.reg(0x3B));
}

// The whole frame, and at most the filler byte after it.
void assertSent(const Frame& frame, const FakeRf69& chip) {
    TEST_ASSERT_GREATER_OR_EQUAL(frame.size(), chip.sent.size());
    TEST_ASSERT_LESS_OR_EQUAL(frame.size() + 1, chip.sent.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(frame.data(), chip.sent.data(), frame.size());
}

Frame pocsag(const std::string& message) {
    Frame frame;
    TEST_ASSERT_EQUAL(starmeteo::Status::Ok, starmeteo::buildPocsag(message, frame));
    return frame;
}

starmeteo::Forecast sampleForecast() {
    starmeteo::Forecast forecast;
    forecast.firstDay = {2026, 12, 24};
    for (size_t i = 0; i < forecast.days.size(); ++i) {
        const int n = static_cast<int>(i);
        const uint8_t icon = static_cast<uint8_t>(i + 1);
        forecast.days[i] = {n - 3, n + 7, {{icon, icon, icon, icon, icon}}, icon};
    }
    return forecast;
}

std::vector<Frame> realFrames() {
    const starmeteo::Forecast forecast = sampleForecast();
    const int department = 31;
    std::string time, longForecast, shortForecast;
    TEST_ASSERT_EQUAL(starmeteo::Status::Ok,
                      starmeteo::encodeTime({forecast.firstDay, 18, 0}, &department, 1, time));
    TEST_ASSERT_EQUAL(starmeteo::Status::Ok, starmeteo::encodeForecastLong(forecast, forecast.firstDay,
                                                               department, 0, longForecast));
    TEST_ASSERT_EQUAL(starmeteo::Status::Ok, starmeteo::encodeForecastShort(forecast, forecast.firstDay,
                                                                department, 0, shortForecast));
    return {pocsag(starmeteo::encodeWakeUp()), pocsag(time), pocsag(longForecast),
            pocsag(shortForecast)};
}

Frame counting(size_t size) {
    Frame frame(size);
    for (size_t i = 0; i < size; ++i) frame[i] = static_cast<uint8_t>(i * 7 + 1);
    return frame;
}

void test_begin_configures_without_transmitting() {
    Bench b;
    assertStatus(RadioStatus::Ok, b.radio.begin());
    TEST_ASSERT_EQUAL(0, b.chip.transmissions);
    assertStopped(b.chip);
    // Values worked out by hand from specs/toolchain.md and the datasheet.
    const std::vector<std::pair<uint8_t, uint8_t>> expected = {
        {0x02, 0x00}, {0x03, 0x68}, {0x04, 0x2B}, {0x05, 0x00}, {0x06, 0x4A}, {0x07, 0x74},
        {0x08, 0x8D}, {0x09, 0x33}, {0x12, 0x09}, {0x13, 0x1A}, {0x2C, 0x00}, {0x2D, 0x00},
        {0x2E, 0x00}, {0x37, 0x00}, {0x38, 0x00}, {0x3C, 0xB0}, {0x3D, 0x02}, {0x5A, 0x55},
        {0x5C, 0x70}};
    for (const auto& r : expected) TEST_ASSERT_EQUAL_HEX8(r.second, b.chip.reg(r.first));
    for (const RegisterReading& r : b.radio.readRegisters()) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(r.expected, r.actual, r.name);
    }
}

void test_begin_reports_a_missing_radio() {
    for (int value : {0x00, 0xFF}) {
        Bench b;
        b.chip.deadSpiValue = value;
        assertStatus(RadioStatus::ChipNotFound, b.radio.begin());
        assertStatus(RadioStatus::NotReady, b.radio.send(counting(10), Output::OnAir).status);
        assertStatus(RadioStatus::NotReady, b.radio.testFailsafe().status);
        assertStatus(RadioStatus::NotReady, b.radio.checkLimits(10));
        TEST_ASSERT_EQUAL(0, b.chip.transmissions);
    }
}

void test_real_frames_go_out_complete() {
    const size_t sizes[] = {172, 172, 308, 240};
    size_t index = 0;
    for (const Frame& frame : realFrames()) {
        TEST_ASSERT_EQUAL(sizes[index++], frame.size());
        for (Output output : {Output::DryRun, Output::OnAir}) {
            for (bool autoModesWork : {true, false}) {
                Bench b;
                b.chip.autoModesWork = autoModesWork;
                b.begin();
                const SendResult result = b.radio.send(frame, output);
                assertStatus(RadioStatus::Ok, result.status);
                assertSent(frame, b.chip);
                assertStopped(b.chip);
                TEST_ASSERT_EQUAL(1, b.chip.transmissions);
                TEST_ASSERT_EQUAL(0, b.chip.resets);
                const uint32_t expectedUs = frame.size() * 8 * 10000 / 12;
                TEST_ASSERT_UINT32_WITHIN(expectedUs / 100, expectedUs, result.durationUs);
                // On air no longer than the frame plus the filler.
                TEST_ASSERT_LESS_OR_EQUAL((frame.size() + 1) * 6667000ULL, b.chip.transmitNs);
            }
        }
    }
}

void test_every_length_goes_out_complete() {
    for (size_t size = 1; size <= PagerRadio::kMaxFrameBytes; ++size) {
        Bench b;
        b.begin();
        const Frame frame = counting(size);
        assertStatus(RadioStatus::Ok, b.radio.send(frame, Output::DryRun).status);
        assertSent(frame, b.chip);
    }
}

void test_power_level() {
    Bench b;
    b.begin();
    b.radio.send(counting(172), Output::DryRun);
    TEST_ASSERT_EQUAL(0, b.chip.poweredNs);
    TEST_ASSERT_GREATER_THAN(0, b.chip.transmitNs);
    b.radio.testFailsafe();
    TEST_ASSERT_EQUAL(0, b.chip.poweredNs);

    b.chip.clearLog();
    b.radio.send(counting(172), Output::OnAir);
    TEST_ASSERT_EQUAL(1, b.chip.powerLevels.size());
    TEST_ASSERT_EQUAL_HEX8(0x80, *b.chip.powerLevels.begin());
}

void test_bad_lengths() {
    Bench b;
    b.begin();
    assertStatus(RadioStatus::BadLength, b.radio.send({}, Output::OnAir).status);
    assertStatus(RadioStatus::BadLength, b.radio.send(counting(309), Output::OnAir).status);
    TEST_ASSERT_EQUAL(0, b.chip.transmissions);
}

void test_wrong_register_blocks_sending() {
    Bench reference;
    reference.begin();
    for (const RegisterReading& r : reference.radio.readRegisters()) {
        Bench b;
        b.begin();
        b.chip.stuckRegisters[r.address] = r.expected ^ 0x01;
        // OpMode, PaLevel: these also prevent the driver from confirming that the radio stopped.
        const bool critical = r.address == 0x01 || r.address == 0x11;
        assertStatus(critical ? RadioStatus::CannotStop : RadioStatus::RegisterMismatch,
                     b.radio.send(counting(20), Output::OnAir).status);
        TEST_ASSERT_EQUAL_MESSAGE(0, b.chip.transmissions, r.name);
        Bench atBoot;
        atBoot.chip.stuckRegisters[r.address] = r.expected ^ 0x01;
        TEST_ASSERT_TRUE_MESSAGE(atBoot.radio.begin() != RadioStatus::Ok, r.name);
        TEST_ASSERT_EQUAL(0, atBoot.chip.transmissions);
    }
}

void test_power_register_that_does_not_take_the_value() {
    // Reads 0x00, so the setup passes, but never confirms 0x80.
    Bench b;
    b.begin();
    b.chip.stuckRegisters[0x11] = 0x00;
    assertStatus(RadioStatus::RegisterMismatch, b.radio.send(counting(20), Output::OnAir).status);
    TEST_ASSERT_EQUAL(0, b.chip.transmissions);
    assertStopped(b.chip);
}

void test_failsafe_that_does_not_arm() {
    Bench b;
    b.begin();
    b.chip.stuckRegisters[0x3B] = 0x00;
    assertStatus(RadioStatus::RegisterMismatch, b.radio.send(counting(20), Output::OnAir).status);
    TEST_ASSERT_EQUAL(0, b.chip.transmissions);
    assertStopped(b.chip);
}

void test_registers_are_restored_before_every_frame() {
    // As after a supply glitch: the chip is back to its defaults, PA0 at full power.
    Bench b;
    b.begin();
    b.chip.digitalWrite(FakeRf69::kReset, 1);
    b.waitMs(10);
    TEST_ASSERT_EQUAL_HEX8(0x9F, b.chip.reg(0x11));
    const Frame frame = counting(172);
    assertStatus(RadioStatus::Ok, b.radio.send(frame, Output::OnAir).status);
    assertSent(frame, b.chip);
    TEST_ASSERT_EQUAL(1, b.chip.powerLevels.size());
    TEST_ASSERT_EQUAL_HEX8(0x80, *b.chip.powerLevels.begin());
}

void checkGap(uint64_t startMs) {
    Bench b(startMs);
    b.begin();
    assertStatus(RadioStatus::Ok, b.radio.send(counting(172), Output::OnAir).status);
    b.waitMs(3990);
    assertStatus(RadioStatus::TooSoon, b.radio.send(counting(172), Output::OnAir).status);
    TEST_ASSERT_EQUAL(1, b.chip.transmissions);
    b.waitMs(20);
    assertStatus(RadioStatus::Ok, b.radio.send(counting(172), Output::OnAir).status);
}

void checkHourlyLimit(uint64_t startMs) {
    Bench b(startMs);
    b.begin();
    int frames = 0;
    // One hour from the end of the first frame.
    const uint64_t windowEndNs = b.chip.nowNs() + kMsPerHour * 1000000;
    while (b.chip.nowNs() < windowEndNs) {
        if (b.radio.send(counting(308), Output::OnAir).status == RadioStatus::Ok) ++frames;
        b.waitMs(4001);
    }
    TEST_ASSERT_EQUAL(9, frames);  // 9 x 2.06 s fit in 20 s, 10 do not
    TEST_ASSERT_LESS_OR_EQUAL(20000000000ULL, b.chip.poweredNs);
    // The oldest frames expire, so sending works again.
    b.waitMs(10000);
    assertStatus(RadioStatus::Ok, b.radio.send(counting(308), Output::OnAir).status);
}

constexpr uint64_t kMillisWrap = 1ULL << 32;

void test_gap_between_frames() {
    checkGap(1000);
    checkGap(kMillisWrap - 3000);
}

void test_hourly_airtime() {
    checkHourlyLimit(1000);
    checkHourlyLimit(kMillisWrap - 30000);
    checkHourlyLimit(kMillisWrap - kMsPerHour / 2);
}

void test_gap_after_boot() {
    Bench b;
    assertStatus(RadioStatus::Ok, b.radio.begin());
    assertStatus(RadioStatus::TooSoon, b.radio.send(counting(9), Output::OnAir).status);
    assertStatus(RadioStatus::Ok, b.radio.begin());
    b.waitMs(4001);
    assertStatus(RadioStatus::Ok, b.radio.send(counting(9), Output::OnAir).status);
}

void test_hourly_limit_survives_reboots() {
    // The board crashes in the middle of every frame, then sends again as soon as it can.
    struct Crash {};
    Bench b;
    int transmissions = 0;
    for (int i = 0; i < 500; ++i) {
        b.chip.onDelay = nullptr;
        b.chip.restartClock();
        PagerRadio radio(&b.module, b.log);
        assertStatus(RadioStatus::Ok, radio.begin());
        b.waitMs(4001);
        b.chip.onDelay = [](FakeRf69& chip) {
            if (chip.transmitting()) throw Crash();
        };
        try {
            assertStatus(RadioStatus::AirtimeLimit, radio.send(counting(308), Output::OnAir).status);
        } catch (const Crash&) {
            ++transmissions;
            b.waitMs(3000);  // until the watchdog fires
        }
    }
    TEST_ASSERT_EQUAL(8, transmissions);
    TEST_ASSERT_LESS_OR_EQUAL(20000000000ULL, b.chip.poweredNs);
    // One hour after the last reboot, it works again.
    b.chip.onDelay = nullptr;
    PagerRadio radio(&b.module, b.log);
    assertStatus(RadioStatus::Ok, radio.begin());
    b.waitMs(kMsPerHour - 10000);
    assertStatus(RadioStatus::AirtimeLimit, radio.send(counting(308), Output::OnAir).status);
    b.waitMs(10000);
    assertStatus(RadioStatus::Ok, radio.send(counting(308), Output::OnAir).status);
}

void test_clock_restart_does_not_expire_the_log() {
    Bench b;
    b.begin();
    b.waitMs(100000);
    assertStatus(RadioStatus::Ok, b.radio.send(counting(308), Output::OnAir).status);
    // After the reboot, the logged time is in the future.
    b.chip.restartClock();
    PagerRadio radio(&b.module, b.log);
    assertStatus(RadioStatus::Ok, radio.begin());
    b.waitMs(4001);
    assertStatus(RadioStatus::Ok, radio.send(counting(308), Output::OnAir).status);
    TEST_ASSERT_EQUAL(2, b.log.count);
}

void test_corrupt_airtime_log() {
    for (int fill : {0x00, 0xA5, 0xFF}) {
        Bench b;
        std::memset(&b.log, fill, sizeof(b.log));
        b.begin();
        TEST_ASSERT_EQUAL(0, b.log.count);
        assertStatus(RadioStatus::Ok, b.radio.send(counting(308), Output::OnAir).status);
        TEST_ASSERT_EQUAL(1, b.log.count);
    }
    // One wrong bit in a log that otherwise looks fine.
    Bench b;
    b.begin();
    assertStatus(RadioStatus::Ok, b.radio.send(counting(308), Output::OnAir).status);
    b.log.entries[0].durationMs ^= 0x400;
    PagerRadio radio(&b.module, b.log);
    assertStatus(RadioStatus::Ok, radio.begin());
    TEST_ASSERT_EQUAL(0, b.log.count);
}

void test_many_short_frames_do_not_overflow_the_history() {
    Bench b;
    b.begin();
    int frames = 0;
    for (int i = 0; i < 100; ++i) {
        if (b.radio.send(counting(1), Output::OnAir).status == RadioStatus::Ok) ++frames;
        b.waitMs(4001);
    }
    TEST_ASSERT_EQUAL(32, frames);
}

void test_limits_count_failed_frames_but_not_dry_runs() {
    Bench b;
    b.begin();
    for (int i = 0; i < 20; ++i) {
        assertStatus(RadioStatus::Ok, b.radio.send(counting(308), Output::DryRun).status);
    }
    b.chip.onDelay = [](FakeRf69& chip) { chip.overfillFifo(); };
    assertStatus(RadioStatus::Overrun, b.radio.send(counting(308), Output::OnAir).status);
    b.chip.onDelay = nullptr;
    assertStatus(RadioStatus::TooSoon, b.radio.send(counting(308), Output::OnAir).status);
}

// Runs `fault` once, `afterMs` into the frame.
SendResult sendWithFault(Bench& b, uint32_t afterMs, std::function<void(FakeRf69&)> fault) {
    const uint64_t startNs = b.chip.nowNs();
    bool done = false;
    b.chip.onDelay = [=](FakeRf69& chip) mutable {
        if (done || !chip.transmitting() || chip.nowNs() - startNs < afterMs * 1000000ULL) return;
        done = true;
        fault(chip);
    };
    const SendResult result = b.radio.send(counting(308), Output::OnAir);
    b.chip.onDelay = nullptr;
    return result;
}

void test_late_feeding() {
    for (bool autoModesWork : {true, false}) {
        for (uint32_t pauseMs : {320, 440, 1000, 5000}) {
            Bench b;
            b.chip.autoModesWork = autoModesWork;
            b.begin();
            const SendResult result = sendWithFault(
                b, 500, [=](FakeRf69& chip) { chip.advanceUs(pauseMs * 1000); });
            // The longest one is also past the end of the frame.
            assertStatus(pauseMs == 5000 ? RadioStatus::Timeout : RadioStatus::Underrun,
                         result.status);
            assertStopped(b.chip);
        }
        // A pause that the FIFO can absorb.
        Bench b;
        b.chip.autoModesWork = autoModesWork;
        b.begin();
        const SendResult result =
            sendWithFault(b, 500, [](FakeRf69& chip) { chip.advanceUs(300000); });
        assertStatus(RadioStatus::Ok, result.status);
        assertSent(counting(308), b.chip);
        TEST_ASSERT_GREATER_THAN(300000, result.longestPollUs);
    }
}

void test_two_pauses_in_a_row() {
    // The first one nearly empties the FIFO. The second one hits just before the refill.
    for (bool autoModesWork : {true, false}) {
        Bench b;
        b.chip.autoModesWork = autoModesWork;
        b.begin();
        const SendResult result = sendWithFault(b, 500, [](FakeRf69& chip) {
            chip.advanceUs(300000);
            chip.onFifoWrite = [](FakeRf69& c) {
                c.onFifoWrite = nullptr;
                c.advanceUs(250000);
            };
        });
        assertStatus(RadioStatus::Underrun, result.status);
        assertStopped(b.chip);
    }
}

void test_corrupted_write_that_starts_the_transmitter() {
    for (bool atBoot : {true, false}) {
        Bench b;
        if (!atBoot) b.begin();
        b.chip.onWrite = [](FakeRf69& chip, uint8_t address) {
            // During our setup, not RadioLib's: only ours turns the amplifiers off.
            if (address != 0x11 || chip.reg(0x11) != 0) return;
            chip.onWrite = nullptr;
            chip.injectWrite(0x01, 0x0C);
        };
        assertStatus(RadioStatus::RegisterMismatch,
                     atBoot ? b.radio.begin() : b.radio.send(counting(20), Output::OnAir).status);
        assertStopped(b.chip);
    }
}

void test_power_is_checked_last() {
    // The radio falls back to PA0 at full power once everything else is set.
    for (Output output : {Output::DryRun, Output::OnAir}) {
        Bench b;
        b.begin();
        b.chip.onWrite = [](FakeRf69& chip, uint8_t address) {
            if (address == 0x11 && chip.reg(0x3B) != 0) chip.injectWrite(0x11, 0x9F);
        };
        assertStatus(RadioStatus::RegisterMismatch, b.radio.send(counting(20), output).status);
        TEST_ASSERT_EQUAL(0, b.chip.transmissions);
        assertStopped(b.chip);
    }
}

void test_radio_stops_by_itself_if_the_firmware_hangs() {
    Bench b;
    b.begin();
    sendWithFault(b, 500, [](FakeRf69& chip) {
        chip.clearLog();
        chip.advanceUs(60000000);
        TEST_ASSERT_LESS_THAN(450000000ULL, chip.poweredNs);
    });
}

void test_fifo_overrun() {
    Bench b;
    b.begin();
    const SendResult result =
        sendWithFault(b, 500, [](FakeRf69& chip) { chip.overfillFifo(); });
    assertStatus(RadioStatus::Overrun, result.status);
    assertStopped(b.chip);
}

void test_fifo_that_never_drains() {
    for (uint8_t flags : {0x40, 0x60}) {
        Bench b;
        b.begin();
        b.chip.stuckRegisters[0x28] = flags;
        const SendResult result = b.radio.send(counting(60), Output::OnAir);
        assertStatus(RadioStatus::Timeout, result.status);
        assertStopped(b.chip);
        // 61 bytes last 407 ms.
        TEST_ASSERT_UINT32_WITHIN(50000, 450000, result.durationUs);
    }
}

void test_frame_that_ends_early() {
    // Every byte has been written by then, but the last ones never go out.
    Bench b;
    b.begin();
    const SendResult result = sendWithFault(b, 1900, [](FakeRf69& chip) { chip.setFifo(0); });
    assertStatus(RadioStatus::Underrun, result.status);
    assertStopped(b.chip);

    // Just one byte missing.
    b.waitMs(4001);
    b.chip.clearLog();
    const SendResult oneByte = sendWithFault(b, 1900, [](FakeRf69& chip) {
        // 309 bytes with the filler. One more is in the shift register.
        chip.setFifo(309 - chip.sent.size() - 1 - 1);
    });
    assertStatus(RadioStatus::Underrun, oneByte.status);
}

void test_leftovers_in_the_fifo_are_not_sent() {
    Bench b;
    b.begin();
    b.chip.setFifo(5);
    const Frame frame = counting(50);
    assertStatus(RadioStatus::Ok, b.radio.send(frame, Output::OnAir).status);
    assertSent(frame, b.chip);
}

void test_spi_failure_while_sending() {
    // The driver can no longer talk to the radio, but the RESET wire still stops it.
    for (int value : {0x00, 0xFF}) {
        for (uint32_t afterMs : {100, 1000, 1900}) {
            Bench b;
            b.begin();
            const SendResult result =
                sendWithFault(b, afterMs, [=](FakeRf69& chip) { chip.deadSpiValue = value; });
            assertStatus(RadioStatus::CannotStop, result.status);
            TEST_ASSERT_FALSE(b.chip.transmitting());
            TEST_ASSERT_LESS_THAN((afterMs + 50) * 1000000ULL, b.chip.poweredNs);
            // Nothing more until begin() succeeds.
            b.chip.deadSpiValue = -1;
            b.waitMs(10000);
            assertStatus(RadioStatus::NotReady, b.radio.send(counting(9), Output::OnAir).status);
            assertStatus(RadioStatus::Ok, b.radio.begin());
        }
    }
}

void test_radio_that_ignores_standby_is_reset() {
    Bench b;
    b.begin();
    b.chip.ignoresStandby = true;
    assertStatus(RadioStatus::Ok, b.radio.send(counting(172), Output::OnAir).status);
    assertStopped(b.chip);

    b.chip.ignoresStandby = true;
    b.chip.resetWorks = false;
    b.waitMs(4001);
    assertStatus(RadioStatus::CannotStop, b.radio.send(counting(172), Output::OnAir).status);
    TEST_ASSERT_EQUAL_HEX8(0x00, b.chip.reg(0x11));  // still transmitting, but amplifiers off
    assertStatus(RadioStatus::NotReady, b.radio.send(counting(172), Output::OnAir).status);
}

void test_failsafe_report() {
    for (bool autoModesWork : {true, false}) {
        Bench b;
        b.chip.autoModesWork = autoModesWork;
        b.begin();
        const FailsafeResult result = b.radio.testFailsafe();
        assertStatus(RadioStatus::Ok, result.status);
        TEST_ASSERT_EQUAL(autoModesWork, result.stoppedByItself);
        TEST_ASSERT_UINT32_WITHIN(8000, 63 * 6667, result.emptyAfterUs);
        TEST_ASSERT_EQUAL(0, b.chip.poweredNs);
        assertStopped(b.chip);
    }
}

Frame sensorPacket() {
    Frame packet;
    TEST_ASSERT_EQUAL(starmeteo::Status::Ok, starmeteo::encodeSensorPacket({26, true, 241, 34}, packet));
    return packet;
}

const SensorChannel kSensorChannels[] = {SensorChannel::Low, SensorChannel::Centre,
                                         SensorChannel::High};
constexpr uint32_t kSensorPacketUs = 9185;

void test_sensor_packets_go_out_complete() {
    for (SensorChannel channel : kSensorChannels) {
        for (Output output : {Output::DryRun, Output::OnAir}) {
            for (bool autoModesWork : {true, false}) {
                Bench b;
                b.chip.autoModesWork = autoModesWork;
                b.begin();
                const SendResult result = b.radio.sendSensorPacket(sensorPacket(), channel, output);
                assertStatus(RadioStatus::Ok, result.status);
                TEST_ASSERT_EQUAL(1, b.chip.transmissions);
                TEST_ASSERT_EQUAL(0, b.chip.resets);
                assertStopped(b.chip);
                // The next poll may come 1 ms after the end, or one byte.
                TEST_ASSERT_GREATER_OR_EQUAL(11, b.chip.sent.size());
                TEST_ASSERT_LESS_OR_EQUAL(12, b.chip.sent.size());
                TEST_ASSERT_EQUAL_HEX8_ARRAY(sensorPacket().data(), b.chip.sent.data(), 11);
                TEST_ASSERT_UINT32_WITHIN(1200, kSensorPacketUs + 500, result.durationUs);
                TEST_ASSERT_LESS_THAN((kSensorPacketUs + 1600) * 1000ULL, b.chip.transmitNs);
                if (output == Output::DryRun) {
                    TEST_ASSERT_EQUAL(0, b.chip.poweredNs);
                } else {
                    TEST_ASSERT_EQUAL(1, b.chip.powerLevels.size());
                    TEST_ASSERT_EQUAL_HEX8(0x80, *b.chip.powerLevels.begin());
                }
            }
        }
    }
}

void test_sensor_registers() {
    // Worked out by hand from specs/protocol.md and the datasheet.
    const std::vector<std::pair<uint8_t, uint8_t>> expected = {
        {0x02, 0x00}, {0x03, 0x0D}, {0x04, 0x0D}, {0x05, 0x01}, {0x06, 0x48},
        {0x13, 0x1A}, {0x2E, 0x00}, {0x37, 0x00}, {0x5A, 0x55}, {0x07, 0xD9}};
    const uint8_t frfMid[] = {0x10, 0x13, 0x15};
    const uint8_t frfLsb[] = {0xA3, 0x33, 0xC2};
    for (int i = 0; i < 3; ++i) {
        Bench b;
        b.begin();
        bool checked = false;
        b.chip.onDelay = [&](FakeRf69& chip) {
            if (!chip.transmitting()) return;
            checked = true;
            TEST_ASSERT_EQUAL_HEX8(frfMid[i], chip.reg(0x08));
            TEST_ASSERT_EQUAL_HEX8(frfLsb[i], chip.reg(0x09));
            for (const auto& r : expected) TEST_ASSERT_EQUAL_HEX8(r.second, chip.reg(r.first));
        };
        assertStatus(RadioStatus::Ok,
                     b.radio.sendSensorPacket(sensorPacket(), kSensorChannels[i], Output::OnAir).status);
        TEST_ASSERT_TRUE(checked);
        b.chip.onDelay = nullptr;
        for (const RegisterReading& r : b.radio.readRegisters()) {
            TEST_ASSERT_EQUAL_HEX8_MESSAGE(r.expected, r.actual, r.name);
        }
    }
}

void test_pager_frames_after_sensor_packets() {
    Bench b;
    b.begin();
    for (SensorChannel channel : kSensorChannels) {
        assertStatus(RadioStatus::Ok,
                     b.radio.sendSensorPacket(sensorPacket(), channel, Output::OnAir).status);
        b.waitMs(4001);
        b.chip.clearLog();
        bool checked = false;
        b.chip.onDelay = [&](FakeRf69& chip) {
            if (!chip.transmitting()) return;
            checked = true;
            const uint8_t expected[] = {0x68, 0x2B, 0x00, 0x4A, 0x74, 0x8D, 0x33};
            for (uint8_t j = 0; j < 7; ++j) TEST_ASSERT_EQUAL_HEX8(expected[j], chip.reg(0x03 + j));
        };
        assertStatus(RadioStatus::Ok, b.radio.send(counting(172), Output::OnAir).status);
        b.chip.onDelay = nullptr;
        TEST_ASSERT_TRUE(checked);
        assertSent(counting(172), b.chip);
        TEST_ASSERT_EQUAL_HEX8(0x80, *b.chip.powerLevels.begin());
    }
    // The failsafe test is about pager frames too.
    b.radio.sendSensorPacket(sensorPacket(), SensorChannel::Low, Output::DryRun);
    TEST_ASSERT_UINT32_WITHIN(8000, 63 * 6667, b.radio.testFailsafe().emptyAfterUs);
}

void test_sensor_gap() {
    for (uint64_t startMs : {uint64_t{1000}, kMillisWrap - 5000}) {
        Bench b(startMs);
        assertStatus(RadioStatus::Ok, b.radio.begin());
        const auto send = [&](SensorChannel channel) {
            return b.radio.sendSensorPacket(sensorPacket(), channel, Output::OnAir).status;
        };
        // After a boot, and whatever the channel. begin() does not reset the gap.
        assertStatus(RadioStatus::TooSoon, send(SensorChannel::Low));
        b.waitMs(1750);
        assertStatus(RadioStatus::TooSoon, send(SensorChannel::Low));
        b.waitMs(151);
        assertStatus(RadioStatus::Ok, send(SensorChannel::Low));
        assertStatus(RadioStatus::Ok, b.radio.begin());
        b.waitMs(1750);
        assertStatus(RadioStatus::TooSoon, send(SensorChannel::Centre));
        b.waitMs(151);
        assertStatus(RadioStatus::Ok, send(SensorChannel::Centre));
        TEST_ASSERT_EQUAL(2, b.chip.transmissions);
    }
}

void test_sensor_duty_cycle() {
    // Asks as often as it can for an hour, and even crashes and reboots after each packet.
    for (bool reboots : {false, true}) {
        Bench b;
        b.begin();
        const uint64_t startNs = b.chip.nowNs();
        while (b.chip.nowNs() - startNs < kMsPerHour * 1000000) {
            PagerRadio radio(&b.module, b.log);
            if (reboots) {
                b.chip.restartClock();
                assertStatus(RadioStatus::Ok, radio.begin());
            }
            PagerRadio& used = reboots ? radio : b.radio;
            while (used.sendSensorPacket(sensorPacket(), SensorChannel::Centre, Output::OnAir).status !=
                   RadioStatus::Ok) {
                b.waitMs(1);
            }
        }
        TEST_ASSERT_GREATER_THAN(1000, b.chip.transmissions);
        TEST_ASSERT_LESS_THAN(kMsPerHour * 1000000 / 166, b.chip.poweredNs);  // 0.6 %
    }
}

void test_sensor_and_pager_limits_are_separate() {
    Bench b;
    b.begin();
    assertStatus(RadioStatus::Ok, b.radio.send(counting(308), Output::OnAir).status);
    TEST_ASSERT_EQUAL(1, b.log.count);
    const AirtimeLog before = b.log;
    // Sensor packets may follow a pager frame, but do not make its gap shorter or longer.
    assertStatus(RadioStatus::Ok,
                 b.radio.sendSensorPacket(sensorPacket(), SensorChannel::Low, Output::OnAir).status);
    b.waitMs(2000);
    assertStatus(RadioStatus::Ok,
                 b.radio.sendSensorPacket(sensorPacket(), SensorChannel::Centre, Output::OnAir).status);
    TEST_ASSERT_EQUAL_MEMORY(&before, &b.log, sizeof(before));
    b.waitMs(1900);
    assertStatus(RadioStatus::TooSoon, b.radio.send(counting(308), Output::OnAir).status);
    b.waitMs(100);
    assertStatus(RadioStatus::Ok, b.radio.send(counting(308), Output::OnAir).status);
    // The other way round, a pager frame does not give the right to send a sensor packet earlier.
    b.waitMs(5000);
    assertStatus(RadioStatus::Ok,
                 b.radio.sendSensorPacket(sensorPacket(), SensorChannel::Low, Output::OnAir).status);
    assertStatus(RadioStatus::Ok, b.radio.send(counting(9), Output::OnAir).status);
    assertStatus(RadioStatus::TooSoon,
                 b.radio.sendSensorPacket(sensorPacket(), SensorChannel::Low, Output::OnAir).status);
}

void test_sensor_packets_that_are_refused() {
    Bench b;
    assertStatus(RadioStatus::NotReady,
                 b.radio.sendSensorPacket(sensorPacket(), SensorChannel::Low, Output::OnAir).status);
    b.begin();
    for (size_t size : {0, 12, 172}) {
        assertStatus(RadioStatus::BadLength,
                     b.radio.sendSensorPacket(counting(size), SensorChannel::Low, Output::OnAir).status);
    }
    TEST_ASSERT_EQUAL(0, b.chip.transmissions);
    // A wrong value in any register, including those that depend on the signal.
    assertStatus(RadioStatus::Ok,
                 b.radio.sendSensorPacket(sensorPacket(), SensorChannel::Centre, Output::DryRun).status);
    for (const RegisterReading& r : b.radio.readRegisters()) {
        Bench faulty;
        faulty.begin();
        faulty.chip.stuckRegisters[r.address] = r.expected ^ 0x01;
        const bool critical = r.address == 0x01 || r.address == 0x11;
        assertStatus(
            critical ? RadioStatus::CannotStop : RadioStatus::RegisterMismatch,
            faulty.radio.sendSensorPacket(sensorPacket(), SensorChannel::Centre, Output::OnAir).status);
        TEST_ASSERT_EQUAL_MESSAGE(0, faulty.chip.transmissions, r.name);
    }
}

void test_interruption_at_the_end_of_a_sensor_packet() {
    // Another task may run for a few milliseconds. That is no reason to give up.
    Bench b;
    b.begin();
    int polls = 0;
    b.chip.onDelay = [&](FakeRf69& chip) {
        if (++polls == 8) chip.advanceUs(4000);
    };
    assertStatus(RadioStatus::Ok,
                 b.radio.sendSensorPacket(sensorPacket(), SensorChannel::Centre, Output::OnAir).status);
    TEST_ASSERT_LESS_THAN(11000000ULL, b.chip.poweredNs);
}

void test_faults_during_a_sensor_packet() {
    for (SensorChannel channel : kSensorChannels) {
        const auto sendWith = [&](Bench& b, std::function<void(FakeRf69&)> fault) {
            b.begin();
            bool done = false;
            b.chip.onDelay = [=](FakeRf69& chip) mutable {
                if (done || !chip.transmitting()) return;
                done = true;
                fault(chip);
            };
            const RadioStatus status =
                b.radio.sendSensorPacket(sensorPacket(), channel, Output::OnAir).status;
            b.chip.onDelay = nullptr;
            return status;
        };
        Bench overrun;
        assertStatus(RadioStatus::Overrun,
                     sendWith(overrun, [](FakeRf69& chip) { chip.overfillFifo(); }));
        assertStopped(overrun.chip);

        // A failed packet counts for the gap too.
        assertStatus(RadioStatus::TooSoon,
                     overrun.radio.sendSensorPacket(sensorPacket(), channel, Output::OnAir).status);

        Bench early;
        assertStatus(RadioStatus::Underrun,
                     sendWith(early, [](FakeRf69& chip) { chip.setFifo(0); }));
        assertStopped(early.chip);

        Bench hung;
        assertStatus(RadioStatus::Timeout, sendWith(hung, [](FakeRf69& chip) {
                         chip.advanceUs(3000000);
                         TEST_ASSERT_LESS_THAN(11000000ULL, chip.poweredNs);
                     }));
        assertStopped(hung.chip);

        Bench endless;
        endless.begin();
        endless.chip.stuckRegisters[0x28] = 0x40;
        endless.chip.autoModesWork = false;
        assertStatus(RadioStatus::Timeout,
                     endless.radio.sendSensorPacket(sensorPacket(), channel, Output::OnAir).status);
        assertStopped(endless.chip);
        TEST_ASSERT_LESS_THAN(20000000ULL, endless.chip.poweredNs);

        Bench dead;
        assertStatus(RadioStatus::CannotStop,
                     sendWith(dead, [](FakeRf69& chip) { chip.deadSpiValue = 0; }));
        TEST_ASSERT_FALSE(dead.chip.transmitting());
        dead.chip.deadSpiValue = -1;
        dead.waitMs(10000);
        // Tells the firmware not to use up an attempt.
        assertStatus(RadioStatus::NotReady, dead.radio.checkLimits(172));
        assertStatus(RadioStatus::NotReady,
                     dead.radio.sendSensorPacket(sensorPacket(), channel, Output::OnAir).status);
    }
}

}  // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_begin_configures_without_transmitting);
    RUN_TEST(test_begin_reports_a_missing_radio);
    RUN_TEST(test_real_frames_go_out_complete);
    RUN_TEST(test_every_length_goes_out_complete);
    RUN_TEST(test_power_level);
    RUN_TEST(test_bad_lengths);
    RUN_TEST(test_wrong_register_blocks_sending);
    RUN_TEST(test_power_register_that_does_not_take_the_value);
    RUN_TEST(test_failsafe_that_does_not_arm);
    RUN_TEST(test_registers_are_restored_before_every_frame);
    RUN_TEST(test_gap_between_frames);
    RUN_TEST(test_hourly_airtime);
    RUN_TEST(test_gap_after_boot);
    RUN_TEST(test_hourly_limit_survives_reboots);
    RUN_TEST(test_clock_restart_does_not_expire_the_log);
    RUN_TEST(test_corrupt_airtime_log);
    RUN_TEST(test_many_short_frames_do_not_overflow_the_history);
    RUN_TEST(test_limits_count_failed_frames_but_not_dry_runs);
    RUN_TEST(test_late_feeding);
    RUN_TEST(test_two_pauses_in_a_row);
    RUN_TEST(test_corrupted_write_that_starts_the_transmitter);
    RUN_TEST(test_power_is_checked_last);
    RUN_TEST(test_radio_stops_by_itself_if_the_firmware_hangs);
    RUN_TEST(test_fifo_overrun);
    RUN_TEST(test_fifo_that_never_drains);
    RUN_TEST(test_frame_that_ends_early);
    RUN_TEST(test_leftovers_in_the_fifo_are_not_sent);
    RUN_TEST(test_spi_failure_while_sending);
    RUN_TEST(test_radio_that_ignores_standby_is_reset);
    RUN_TEST(test_failsafe_report);
    RUN_TEST(test_sensor_packets_go_out_complete);
    RUN_TEST(test_sensor_registers);
    RUN_TEST(test_pager_frames_after_sensor_packets);
    RUN_TEST(test_sensor_gap);
    RUN_TEST(test_sensor_duty_cycle);
    RUN_TEST(test_sensor_and_pager_limits_are_separate);
    RUN_TEST(test_sensor_packets_that_are_refused);
    RUN_TEST(test_interruption_at_the_end_of_a_sensor_packet);
    RUN_TEST(test_faults_during_a_sensor_packet);
    return UNITY_END();
}
