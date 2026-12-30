// SPDX-License-Identifier: GPL-3.0-only
// Firmware. For now, only a serial console that exercises the radio with its amplifiers off:
// nothing here transmits on air.
#include <Arduino.h>
#include <RadioLib.h>
#include <SPI.h>
#include <esp_task_wdt.h>

#include <string>
#include <vector>

#include "frames.h"
#include "pager_radio.h"
#include "pins.h"
#include "pocsag.h"

namespace {

// Longer than any frame, which takes at most 2.3 s including its timeout.
constexpr uint32_t kWatchdogMs = 3000;
constexpr int kDepartment = 31;

Module radioModule(pins::kRadioNss, pins::kRadioDio0, pins::kRadioReset, pins::kRadioDio1, SPI);
RTC_NOINIT_ATTR AirtimeLog airtimeLog;  // survives a crash or a reset, but not a power cut
PagerRadio radio(&radioModule, airtimeLog);

void setUpRadio() {
    const RadioStatus status = radio.begin();
    Serial.printf("radio setup: %s\n", toString(status));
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

void dryRun(const char* name, const std::string& message) {
    std::vector<uint8_t> frame;
    const starmeteo::Status status = starmeteo::buildPocsag(message, frame);
    if (status != starmeteo::Status::Ok) {
        Serial.printf("  %s: %s\n", name, starmeteo::toString(status));
        return;
    }
    esp_task_wdt_reset();
    const SendResult result = radio.send(frame, Output::DryRun);
    Serial.printf("  %s: %s, %u bytes in %.1f ms, expected %.1f ms, longest poll %.1f ms of %.0f\n",
                  name, toString(result.status), static_cast<unsigned>(frame.size()),
                  result.durationUs / 1000.0, frame.size() * 8 / 1.2, result.longestPollUs / 1000.0,
                  PagerRadio::kMaxPollUs / 1000.0);
}

void dryRunAll() {
    using namespace starmeteo;
    Forecast forecast;
    forecast.firstDay = {2026, 12, 24};
    for (size_t i = 0; i < forecast.days.size(); ++i) {
        const int n = static_cast<int>(i);
        const uint8_t icon = static_cast<uint8_t>(i + 1);
        forecast.days[i] = {n - 3, n + 7, {{icon, icon, icon, icon, icon}}, icon};
    }
    std::string timeMessage, forecastMessage;
    const Status time = encodeTime({forecast.firstDay, 18, 0}, &kDepartment, 1, timeMessage);
    const Status days =
        encodeForecastLong(forecast, forecast.firstDay, kDepartment, 0, forecastMessage);
    if (time != Status::Ok || days != Status::Ok) {
        Serial.printf("  encoder: %s, %s\n", toString(time), toString(days));
        return;
    }
    Serial.println("dry run, amplifiers off");
    dryRun("0xE", encodeWakeUp());
    dryRun("0xF", timeMessage);
    dryRun("0x0", forecastMessage);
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
        check();
    } else if (command == "dry") {
        dryRunAll();
    } else if (command == "failsafe") {
        failsafe();
    } else {
        Serial.println("commands: check, dry, failsafe (nothing is sent on air)");
    }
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

    Serial.begin(115200);
    SPI.begin(pins::kRadioSck, pins::kRadioMiso, pins::kRadioMosi);
    setUpRadio();
}

void loop() {
    static String line;
    while (Serial.available()) {
        const char c = static_cast<char>(Serial.read());
        if (c != '\n' && c != '\r') {
            if (line.length() < 32) line += c;
        } else if (line.length() > 0) {
            esp_task_wdt_reset();
            run(line);
            line = "";
        }
    }
    delay(10);
}
