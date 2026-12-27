// SPDX-License-Identifier: GPL-3.0-only
// The relay: sends the forecast to the station four times a day. For now it only ever makes dry runs,
// with the radio's amplifiers off. Going on air needs a successful test on the station and a new
// approval, see specs/regulatory.md.
#include <Arduino.h>
#include <RadioLib.h>
#include <SPI.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include <string>

#include "button.h"
#include "network.h"
#include "pager_radio.h"
#include "pins.h"
#include "schedule.h"
#include "sequence.h"
#include "settings.h"
#include "state.h"
#include "storage.h"

namespace {

// Longer than any frame, which takes at most 2.3 s including its timeout.
constexpr uint32_t kWatchdogMs = 3000;
// Silence between two frames, slightly more than the driver requires.
constexpr uint32_t kGapMs = PagerRadio::kMinGapMs + 20;
constexpr uint32_t kNetworkHungMs = 10 * 60 * 1000;

Module radioModule(pins::kRadioNss, pins::kRadioDio0, pins::kRadioReset, pins::kRadioDio1, SPI);
RTC_NOINIT_ATTR AirtimeLog airtimeLog;  // survives a crash or a reset, but not a power cut
PagerRadio radio(&radioModule, airtimeLog);
TransmitSchedule schedule;
Button button;
int department = 0;  // 0 until the setup is done
bool wantsAlerts = false;

uint64_t nowMs() { return static_cast<uint64_t>(esp_timer_get_time()) / 1000; }

bool setUpRadio() {
    const RadioStatus status = radio.begin();
    state.radioFailed = status != RadioStatus::Ok;
    if (status != RadioStatus::Ok) state.log("Radio : %s", toString(status));
    return status == RadioStatus::Ok;
}

void wait(uint32_t ms) {
    const uint64_t startMs = nowMs();
    while (nowMs() - startMs < ms) {
        delay(10);
        esp_task_wdt_reset();
    }
}

void runSequence(const char* reason) {
    if (department == 0 || !isClockSet(time(nullptr))) {
        state.log("Envoi impossible : %s", department == 0 ? "réglages manquants" : "heure inconnue");
        return;
    }
    if (!setUpRadio()) return;
    // The radio also wants silence after a boot or a previous sequence. Before building the frames,
    // because they contain the time. Dry runs wait too, so that they behave like the real ones.
    while (radio.checkLimits(0) == RadioStatus::TooSoon) wait(10);
    Sequence sequence;
    const starmeteo::Status status =
        buildSequence(state.weather(), department, time(nullptr), kGapMs, sequence);
    if (status != starmeteo::Status::Ok) {
        state.log("Envoi impossible : %s", toString(status));
        return;
    }
    if (sequence.forecastStatus != starmeteo::Status::Ok) {
        state.log("Envoi de l'heure seule : %s", toString(sequence.forecastStatus));
    }
    for (size_t i = 0; i < sequence.frames.size(); ++i) {
        if (i > 0) wait(kGapMs);
        const Frame& frame = sequence.frames[i];
        esp_task_wdt_reset();
        const SendResult result = radio.send(frame.bytes, Output::DryRun);
        esp_task_wdt_reset();
        Serial.printf("  %s: %s, %u bytes in %.1f ms, longest poll %.1f ms\n", frame.name,
                      toString(result.status), static_cast<unsigned>(frame.bytes.size()),
                      result.durationUs / 1000.0, result.longestPollUs / 1000.0);
        if (result.status != RadioStatus::Ok) {
            state.radioFailed = true;
            state.log("Envoi (%s, à blanc) interrompu à %s : %s", reason, frame.name,
                      toString(result.status));
            return;
        }
    }
    state.log("Envoi (%s, à blanc) terminé : %u trames%s", reason,
              static_cast<unsigned>(sequence.frames.size()),
              sequence.stormAlert ? ", avis de tempête" : "");
}

void runScheduledSequence(time_t planned) {
    schedule.markSent(planned);
    // Before sending, so that a crash can't repeat it.
    if (!storage::saveLastSent(planned)) {
        state.log("Envoi annulé : écriture en mémoire impossible");
        return;
    }
    runSequence("programmé");
}

void updateLed() {
    static uint32_t shown = UINT32_MAX;
    const time_t now = time(nullptr);
    const auto isOld = [now](time_t at) { return at == 0 || now - at > kOldDataSeconds; };
    uint32_t colour = 0x000000;
    if (state.inSetup || department == 0) {
        colour = 0x00000C;  // blue
    } else if (state.radioFailed) {
        colour = 0x0C0000;  // red
    } else if (!state.wifiConnected || isOld(state.forecastAt()) ||
               (wantsAlerts && isOld(state.alertsAt()))) {
        colour = 0x0A0400;  // orange
    }
    if (colour == shown) return;
    shown = colour;
    rgbLedWrite(RGB_BUILTIN, colour >> 16, (colour >> 8) & 0xFF, colour & 0xFF);
}

void printStatus() {
    const time_t now = time(nullptr);
    Serial.printf("time %s, next %s, forecast %s, wifi %d, radio %s, heap %u, min %u, up %llu s\n",
                  formatTime(now).c_str(), formatTime(TransmitSchedule::next(now)).c_str(),
                  formatTime(state.forecastAt()).c_str(), state.wifiConnected.load(),
                  state.radioFailed ? "FAILED" : "ok", static_cast<unsigned>(ESP.getFreeHeap()),
                  static_cast<unsigned>(ESP.getMinFreeHeap()),
                  static_cast<unsigned long long>(nowMs() / 1000));
}

void runCommand(const std::string& command) {
    if (command == "status") {
        printStatus();
    } else if (command == "send") {
        runSequence("manuel");
    } else if (command == "download") {
        state.downloadRequested = true;
    } else if (command == "setup") {
        state.setupRequested = true;
    } else {
        Serial.println("commands: status, send (dry run), download, setup");
    }
}

void readSerial() {
    static std::string line;
    while (Serial.available()) {
        const char c = static_cast<char>(Serial.read());
        if (c != '\n' && c != '\r') {
            if (line.size() < 32) line += c;
        } else if (!line.empty()) {
            runCommand(line);
            line.clear();
        }
    }
}

const char* resetReason() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return "mise sous tension";
        case ESP_RST_SW: return "redémarrage demandé";
        case ESP_RST_PANIC: return "plantage";
        case ESP_RST_TASK_WDT:
        case ESP_RST_INT_WDT:
        case ESP_RST_WDT: return "blocage";
        case ESP_RST_BROWNOUT: return "tension trop basse";
        case ESP_RST_USB: return "port USB";
        default: return "autre";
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

    setenv("TZ", kTimezone, 1);  // the clock keeps running across a restart
    tzset();
    pinMode(pins::kBootButton, INPUT_PULLUP);
    Serial.begin(115200);
    state.log("Démarrage : %s", resetReason());
    schedule = TransmitSchedule(storage::loadLastSent());
    Settings settings;
    if (storage::loadSettings(settings)) {
        department = settings.department;
        wantsAlerts = !settings.alertKey.empty();
    }
    SPI.begin(pins::kRadioSck, pins::kRadioMiso, pins::kRadioMosi);
    setUpRadio();
    startNetwork();
}

void loop() {
    readSerial();
    const ButtonEvent event = button.update(digitalRead(pins::kBootButton) == LOW, nowMs());
    if (event == ButtonEvent::LongPress) state.setupRequested = true;
    if (event == ButtonEvent::ShortPress) {
        runSequence("manuel");
        button.ignoreUntilReleased();
    }
    if (department != 0) {
        const time_t now = time(nullptr);
        const time_t forecastAt = state.forecastAt();
        const bool haveForecast = forecastAt != 0 && now - forecastAt <= kMaxForecastAge;
        if (const auto planned = schedule.due(now, haveForecast)) {
            runScheduledSequence(*planned);
            button.ignoreUntilReleased();
        }
    }
    updateLed();

    // Read first: the network task may update it between the two, and the difference must not be negative.
    const uint32_t aliveMs = state.networkAliveMs;
    const bool hung = millis() - aliveMs > kNetworkHungMs;
    if (state.restartRequested || (hung && TransmitSchedule::mayDownload(time(nullptr)))) {
        if (hung) Serial.println("network task hung, restarting");
        delay(1000);
        ESP.restart();
    }
    delay(10);
}
