// SPDX-License-Identifier: GPL-3.0-only
// Firmware for the first tests on the station: a serial console, and the BOOT button to send one
// test sequence that was armed from the console. It can also stand in for the outdoor sensor. Only
// two functions can transmit on air: sendSequence(), with what OneShot::fire() returns, and
// sendSensorPacket(), with what SensorSession::due() returns.
#include <Arduino.h>
#include <Preferences.h>
#include <RadioLib.h>
#include <SPI.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "frames.h"
#include "one_shot.h"
#include "outdoor_sensor.h"
#include "pager_radio.h"
#include "pins.h"
#include "pocsag.h"
#include "sensor_session.h"
#include "test_forecast.h"

namespace {

// Longer than any frame, which takes at most 2.3 s including its timeout.
constexpr uint32_t kWatchdogMs = 3000;
constexpr int kDepartment = 31;

Module radioModule(pins::kRadioNss, pins::kRadioDio0, pins::kRadioReset, pins::kRadioDio1, SPI);
RTC_NOINIT_ATTR AirtimeLog airtimeLog;  // survives a crash or a reset, but not a power cut
PagerRadio radio(&radioModule, airtimeLog);

// Silence between two frames, slightly more than the driver requires.
constexpr uint32_t kGapMs = PagerRadio::kMinGapMs + 20;
constexpr size_t kMaxLine = 64;
constexpr int64_t kSecondsPerDay = 86400;

// Kept in flash, so that neither a power cut nor the RST button resets what has been used.
constexpr char kAttemptsKey[] = "attempts";
constexpr char kSessionsKey[] = "sessions";
Preferences preferences;
bool preferencesOpen = false;
AttemptLog attemptLog{};
OneShot oneShot(attemptLog);
AttemptLog sessionLog{};
SensorSession sensorSession(sessionLog);
ButtonPress bootButton;

struct Sequence {
    bool isLong;         // 0x0, otherwise 0x4
    time_t startTime;    // local time given when arming, as if it were UTC
    uint64_t startMs;    // when it was given
};
Sequence sequence;

// Each channel has its own values, so the station's screen tells which one it receives.
constexpr starmeteo::SensorReading readingFor(SensorChannel channel) {
    switch (channel) {
        case SensorChannel::Low: return {10, true, 123, 45};
        case SensorChannel::High: return {42, true, 316, 89};
        default: return {26, true, 234, 67};
    }
}

struct NamedFrame {
    const char* name;
    std::vector<uint8_t> bytes;
};

void loadLog(const char* key, AttemptLog& log) {
    if (!preferencesOpen || !preferences.isKey(key)) return;
    if (preferences.getBytes(key, &log, sizeof(log)) == sizeof(log) && log.isValid()) return;
    log = AttemptLog::usedUp();
    Serial.printf("the count of %s is unreadable: nothing more on air\n", key);
}

bool saveLog(const char* key, const AttemptLog& log) {
    return preferencesOpen && preferences.putBytes(key, &log, sizeof(log)) == sizeof(log);
}

uint64_t nowMs() { return static_cast<uint64_t>(esp_timer_get_time()) / 1000; }

void stopEverything() {
    oneShot.disarm();
    sensorSession.stop();
}

bool setUpRadio() {
    const RadioStatus status = radio.begin();
    Serial.printf("radio setup: %s\n", toString(status));
    if (status != RadioStatus::Ok) stopEverything();
    return status == RadioStatus::Ok;
}

void check() {
    setUpRadio();
    int wrong = 0;
    for (const RegisterReading& r : radio.readRegisters()) {
        const bool ok = r.actual == r.expected;
        if (!ok) ++wrong;
        Serial.printf("  0x%02X %-14s 0x%02X expected 0x%02X %s\n", r.address, r.name, r.actual,
                      r.expected, ok ? "ok" : "WRONG");
    }
    Serial.printf("=> %d wrong\n", wrong);
}

bool sendFrame(const NamedFrame& frame, Output output) {
    esp_task_wdt_reset();
    const SendResult result = radio.send(frame.bytes, output);
    esp_task_wdt_reset();
    Serial.printf("  %s: %s, %u bytes in %.1f ms, expected %.1f ms, longest poll %.1f ms\n",
                  frame.name, toString(result.status), static_cast<unsigned>(frame.bytes.size()),
                  result.durationUs / 1000.0, frame.bytes.size() * 8 / 1.2,
                  result.longestPollUs / 1000.0);
    return result.status == RadioStatus::Ok;
}

// Builds the three frames of a sequence that starts now. Returns false if any of them is invalid.
bool buildSequence(std::vector<NamedFrame>& frames) {
    using namespace starmeteo;
    // The time frame leaves after the wake-up frame and one gap.
    constexpr uint64_t kTimeFrameDelayMs = 1150 + kGapMs;
    const uint64_t elapsedMs = nowMs() - sequence.startMs + kTimeFrameDelayMs;
    const DateTime time = toFrameTime(sequence.startTime + static_cast<time_t>(elapsedMs / 1000));

    std::string timeMessage, forecastMessage;
    const Forecast forecast = testForecast(time.date);
    Status status = encodeTime(time, &kDepartment, 1, timeMessage);
    if (status == Status::Ok) {
        const auto encode = sequence.isLong ? encodeForecastLong : encodeForecastShort;
        status = encode(forecast, time.date, kDepartment, 0, forecastMessage, kTemperatureOrder);
    }
    frames = {{"0xE", {}}, {"0xF", {}}, {sequence.isLong ? "0x0" : "0x4", {}}};
    const std::string messages[] = {encodeWakeUp(), timeMessage, forecastMessage};
    for (size_t i = 0; i < frames.size() && status == Status::Ok; ++i) {
        status = buildPocsag(messages[i], frames[i].bytes);
    }
    Serial.printf("  %04d-%02d-%02d %02d:%02d, encoder: %s\n", time.date.year, time.date.month,
                  time.date.day, time.hour, time.minute, toString(status));
    return status == Status::Ok;
}

void sendSequence() {
    if (!oneShot.isArmed(nowMs())) {
        Serial.println("BOOT pressed, but nothing is armed");
        return;
    }
    std::vector<NamedFrame> frames;
    if (!buildSequence(frames)) {
        oneShot.disarm();
        return;
    }
    // Checked first, so that a press that comes too early does not use up an attempt.
    const RadioStatus limits = radio.checkLimits(frames[0].bytes.size());
    if (limits != RadioStatus::Ok) {
        Serial.printf("not now: %s. Still armed.\n", toString(limits));
        return;
    }
    const std::optional<Output> output = oneShot.fire(nowMs());
    if (!output) return;
    if (*output == Output::OnAir) {
        if (!saveLog(kAttemptsKey, attemptLog)) {
            Serial.println("=> CANCELLED: the attempt could not be saved");
            return;
        }
        Serial.printf("ON AIR, attempt %u of %u\n", static_cast<unsigned>(oneShot.attempts()),
                      static_cast<unsigned>(OneShot::kMaxAttempts));
    } else {
        Serial.println("dry run, amplifiers off");
    }
    for (size_t i = 0; i < frames.size(); ++i) {
        for (uint32_t waited = 0; i > 0 && waited < kGapMs; waited += 20) {
            delay(20);
            esp_task_wdt_reset();
        }
        if (!sendFrame(frames[i], *output)) {
            stopEverything();
            Serial.println("=> FAILED, the rest is cancelled");
            return;
        }
    }
    Serial.println("=> sequence complete");
}

// Arguments: air|dry long|short YYYY-MM-DD HH:MM:SS
void arm(const char* arguments) {
    oneShot.disarm();
    char output[4] = "", length[6] = "", dateText[11] = "", timeText[9] = "", end = 0;
    int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    // Every digit is required: with one missing, the time would be wrong but still valid.
    const bool complete = std::sscanf(arguments, "%3s %5s %10s %8s %c", output, length, dateText,
                                      timeText, &end) == 4 &&
                          std::strlen(dateText) == 10 && std::strlen(timeText) == 8 &&
                          std::sscanf(dateText, "%4d-%2d-%2d", &year, &month, &day) == 3 &&
                          std::sscanf(timeText, "%2d:%2d:%2d", &hour, &minute, &second) == 3;
    const std::string outputName = output;
    const std::string lengthName = length;
    const starmeteo::DateTime time{{year, month, day}, hour, minute};
    if (!complete || (outputName != "air" && outputName != "dry") ||
        (lengthName != "long" && lengthName != "short") || !isValid(time) || second < 0 ||
        second > 59) {
        Serial.println("usage: arm air|dry long|short YYYY-MM-DD HH:MM:SS");
        return;
    }
    if (!setUpRadio()) return;
    sequence.isLong = lengthName == "long";
    sequence.startTime = static_cast<time_t>(starmeteo::dayNumber(time.date) * kSecondsPerDay +
                                             hour * 3600 + minute * 60 + second);
    sequence.startMs = nowMs();
    std::vector<NamedFrame> frames;
    if (!buildSequence(frames)) return;
    // 0x4 has only four days, and no rain.
    for (size_t i = 0; i < (sequence.isLong ? starmeteo::kForecastDays : 4); ++i) {
        const TestDay& d = kTestDays[i];
        Serial.printf("  %3d / %2d C, %s", d.low, d.high, d.description);
        if (sequence.isLong) Serial.printf(", rain %.0f %%", d.rainPercent);
        Serial.println();
    }
    const bool onAir = outputName == "air";
    if (!oneShot.arm(onAir ? Output::OnAir : Output::DryRun, nowMs())) {
        Serial.println("=> REFUSED: no attempt left");
        return;
    }
    Serial.printf("=> armed %s for 10 minutes, %u of %u attempts used. Press BOOT to send.\n",
                  onAir ? "ON AIR" : "dry", static_cast<unsigned>(oneShot.attempts()),
                  static_cast<unsigned>(OneShot::kMaxAttempts));
}

// Argument: air|dry|stop
void sensor(const String& argument) {
    sensorSession.stop();
    if (argument == "stop") {
        Serial.println("sensor stopped");
        return;
    }
    if (argument != "air" && argument != "dry") {
        Serial.println("usage: sensor air|dry|stop");
        return;
    }
    if (!setUpRadio()) return;
    const bool onAir = argument == "air";
    if (!sensorSession.start(onAir ? Output::OnAir : Output::DryRun, nowMs())) {
        Serial.println("=> REFUSED: no session left");
        return;
    }
    if (onAir && !saveLog(kSessionsKey, sessionLog)) {
        sensorSession.stop();
        Serial.println("=> CANCELLED: the session could not be saved");
        return;
    }
    Serial.printf("=> sensor started %s for 20 minutes, %u of %u sessions used\n",
                  onAir ? "ON AIR" : "dry", static_cast<unsigned>(sensorSession.sessions()),
                  static_cast<unsigned>(SensorSession::kMaxSessions));
}

void sendSensorPacket(const SensorSession::Packet& due) {
    std::vector<uint8_t> packet;
    const starmeteo::Status status = starmeteo::encodeSensorPacket(readingFor(due.channel), packet);
    if (status != starmeteo::Status::Ok) {
        stopEverything();
        Serial.printf("=> sensor STOPPED: %s\n", toString(status));
        return;
    }
    const uint64_t startMs = nowMs();
    const SendResult result = radio.sendSensorPacket(packet, due.channel, due.output);
    Serial.printf("  %llu ms, sensor %s %s: %s, %.2f ms\n", static_cast<unsigned long long>(startMs),
                  toString(due.channel), due.output == Output::OnAir ? "on air" : "dry",
                  toString(result.status), result.durationUs / 1000.0);
    if (result.status != RadioStatus::Ok) {
        stopEverything();
        Serial.println("=> sensor STOPPED, nothing is armed any more");
    }
}

void failsafe() {
    const FailsafeResult result = radio.testFailsafe();
    Serial.printf("failsafe test, amplifiers off: %s\n", toString(result.status));
    if (result.status != RadioStatus::Ok) return;
    Serial.printf("  FIFO empty after %.1f ms, RegIrqFlags1 = 0x%02X\n",
                  result.emptyAfterUs / 1000.0, result.irqFlags1);
    Serial.println(result.stoppedByItself ? "=> the radio stopped by itself"
                                          : "=> the radio KEPT transmitting");
}

void run(const String& command) {
    if (command == "check") {
        stopEverything();
        check();
    } else if (command == "failsafe") {
        stopEverything();
        failsafe();
    } else if (command.startsWith("arm ")) {
        arm(command.c_str() + 4);
    } else if (command == "disarm") {
        oneShot.disarm();
        Serial.println(sensorSession.isRunning(nowMs()) ? "disarmed, the sensor still runs" : "disarmed");
    } else if (command.startsWith("sensor ")) {
        sensor(command.substring(7));
    } else {
        Serial.println("commands: check, failsafe, arm, disarm, sensor");
    }
}

// An `arm` typed during a sequence would be handled late, and set the clock wrong. Only a request to
// stop the sensor is still honoured.
void dropInput(String& line) {
    bool dropped = line.length() > 0;
    while (Serial.available()) {
        const char c = static_cast<char>(Serial.read());
        dropped = true;
        if (c != '\n' && c != '\r') {
            if (line.length() <= kMaxLine) line += c;
            continue;
        }
        if (line == "sensor stop") sensor("stop");
        line = "";
    }
    line = "";
    if (dropped) Serial.println("anything else typed during the sequence was ignored");
}

}  // namespace

void setup() {
    // First of all: if the board rebooted in the middle of a frame, the radio may still be
    // transmitting.
    pinMode(pins::kRadioReset, OUTPUT);
    digitalWrite(pins::kRadioReset, HIGH);
    delay(1);
    digitalWrite(pins::kRadioReset, LOW);
    delay(10);

    // Reboots the board if a frame, or anything else in loop(), hangs.
    const esp_task_wdt_config_t watchdog = {
        .timeout_ms = kWatchdogMs, .idle_core_mask = 0, .trigger_panic = true};
    ESP_ERROR_CHECK(esp_task_wdt_reconfigure(&watchdog));
    enableLoopWDT();

    // toFrameTime() must not shift the local time given to `arm`.
    setenv("TZ", "UTC0", 1);
    tzset();
    pinMode(pins::kBootButton, INPUT_PULLUP);

    preferencesOpen = preferences.begin("station-test", false);
    Serial.begin(115200);
    loadLog(kAttemptsKey, attemptLog);
    loadLog(kSessionsKey, sessionLog);
    SPI.begin(pins::kRadioSck, pins::kRadioMiso, pins::kRadioMosi);
    setUpRadio();
}

void loop() {
    static String line;
    static bool wasArmed = false;
    static bool sensorWasRunning = false;
    while (Serial.available()) {
        const char c = static_cast<char>(Serial.read());
        if (c != '\n' && c != '\r') {
            if (line.length() <= kMaxLine) line += c;
        } else if (line.length() > 0) {
            esp_task_wdt_reset();
            run(line.length() <= kMaxLine ? line : String("too long"));
            line = "";
        }
    }
    if (bootButton.update(digitalRead(pins::kBootButton) == LOW, nowMs())) {
        sendSequence();
        dropInput(line);
    }

    if (const auto due = sensorSession.due(nowMs())) sendSensorPacket(*due);
    const bool sensorRuns = sensorSession.isRunning(nowMs());
    if (sensorWasRunning && !sensorRuns) Serial.println("sensor no longer running");
    sensorWasRunning = sensorRuns;

    const bool armed = oneShot.isArmed(nowMs());
    if (wasArmed && !armed) Serial.println("no longer armed");
    wasArmed = armed;
    delay(10);
}
