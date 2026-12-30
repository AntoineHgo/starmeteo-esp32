// SPDX-License-Identifier: GPL-3.0-only
// Checks every wire between the ESP32-C6 and the RFM69CW, over and over, without transmitting:
// there is no transmit code here, and the power amplifiers are switched off.
//
//   pio run -e wiring_check -t upload && pio device monitor
#include <Arduino.h>
#include <SPI.h>

#include "pins.h"

namespace {

constexpr uint8_t kRegOpMode = 0x01;
constexpr uint8_t kRegFrfMsb = 0x07;
constexpr uint8_t kRegVersion = 0x10;
constexpr uint8_t kRegPaLevel = 0x11;
constexpr uint8_t kRegDioMapping1 = 0x25;
constexpr uint8_t kRegSyncValue1 = 0x2F;  // scratch register, unused outside packet handling

constexpr uint8_t kExpectedVersion = 0x24;
constexpr uint8_t kAmplifiersOff = 0x00;

// The only modes this program uses. Transmit mode is left out on purpose.
enum class Mode : uint8_t { Standby = 0x04, FrequencySynthesizer = 0x08 };

// In synthesizer mode, mapping 3 outputs "PLL locked" on DIO0 (bits 7-6) or DIO1 (bits 5-4).
constexpr uint8_t kPllLockOnDio0 = 0b11000000;
constexpr uint8_t kPllLockOnDio1 = 0b00110000;

constexpr uint32_t kFrf = static_cast<uint32_t>((466206250ULL << 19) / 32000000);

const SPISettings kSpi(1000000, MSBFIRST, SPI_MODE0);

uint8_t transfer(uint8_t address, uint8_t value) {
    SPI.beginTransaction(kSpi);
    digitalWrite(pins::kRadioNss, LOW);
    SPI.transfer(address);
    const uint8_t result = SPI.transfer(value);
    digitalWrite(pins::kRadioNss, HIGH);
    SPI.endTransaction();
    return result;
}

uint8_t readRegister(uint8_t address) { return transfer(address, 0); }
void writeRegister(uint8_t address, uint8_t value) { transfer(address | 0x80, value); }
void setMode(Mode mode) { writeRegister(kRegOpMode, static_cast<uint8_t>(mode)); }

void resetRadio() {
    digitalWrite(pins::kRadioReset, HIGH);
    delay(1);
    digitalWrite(pins::kRadioReset, LOW);
    delay(10);
    writeRegister(kRegPaLevel, kAmplifiersOff);
}

bool report(const char* name, bool ok, const char* hint) {
    Serial.printf("  %-5s %s%s%s\n", name, ok ? "ok" : "FAILED", ok ? "" : ": ", ok ? "" : hint);
    return ok;
}

bool checkSpi() {
    const uint8_t version = readRegister(kRegVersion);
    Serial.printf("  chip version 0x%02X, expected 0x%02X\n", version, kExpectedVersion);
    if (version != kExpectedVersion) {
        const char* hint = "unstable or swapped lines: check SCK, MOSI, MISO, and shorten the wires";
        if (version == 0x00) hint = "no answer: check 3.3V, GND, NSS, SCK and MISO";
        if (version == 0xFF) hint = "MISO stuck high: check MISO, NSS and RESET";
        return report("SPI", false, hint);
    }
    int errors = 0;
    for (int i = 0; i < 2000; ++i) {
        const uint8_t pattern = static_cast<uint8_t>(i * 37 + 1);
        writeRegister(kRegSyncValue1, pattern);
        if (readRegister(kRegSyncValue1) != pattern) ++errors;
    }
    Serial.printf("  %d errors in 2000 write/read cycles\n", errors);
    return report("SPI", errors == 0,
                  errors == 2000 ? "reads work but writes do not: check MOSI"
                                 : "intermittent: check contacts, GND and the 100 nF capacitor");
}

bool checkReset() {
    writeRegister(kRegSyncValue1, 0xA5);
    const bool written = readRegister(kRegSyncValue1) == 0xA5;
    resetRadio();
    return report("RESET", written && readRegister(kRegSyncValue1) != 0xA5,
                  "the chip did not reset: check RESET");
}

// Reads both DIO pins while the "PLL locked" signal is routed as given.
void readDio(uint8_t mapping, bool& dio0, bool& dio1) {
    writeRegister(kRegDioMapping1, mapping);
    delay(2);
    dio0 = digitalRead(pins::kRadioDio0);
    dio1 = digitalRead(pins::kRadioDio1);
}

bool checkDio() {
    for (int i = 0; i < 3; ++i) {
        writeRegister(kRegFrfMsb + i, static_cast<uint8_t>(kFrf >> (16 - 8 * i)));
    }
    setMode(Mode::FrequencySynthesizer);
    delay(5);
    bool first0, first1, second0, second1;
    readDio(kPllLockOnDio0, first0, first1);
    readDio(kPllLockOnDio1, second0, second1);
    setMode(Mode::Standby);

    if (!first0 && first1 && second0 && !second1) {
        return report("DIO", false, "DIO0 and DIO1 are swapped");
    }
    const bool dio0 = report("DIO0", first0 && !second0, "check DIO0 (module pin 9)");
    const bool dio1 = report("DIO1", second1 && !first1,
                             "check DIO1 (module pin 11; pin 10 next to DIO0 is DIO2)");
    return dio0 && dio1;
}

}  // namespace

void setup() {
    Serial.begin(115200);
    // Core 3.x ignores digitalWrite() on a pin that is not an output yet, so pinMode() goes first.
    pinMode(pins::kRadioNss, OUTPUT);
    digitalWrite(pins::kRadioNss, HIGH);
    pinMode(pins::kRadioReset, OUTPUT);
    digitalWrite(pins::kRadioReset, LOW);
    // Pull-downs, so an unconnected wire reads as low instead of floating.
    pinMode(pins::kRadioDio0, INPUT_PULLDOWN);
    pinMode(pins::kRadioDio1, INPUT_PULLDOWN);
    SPI.begin(pins::kRadioSck, pins::kRadioMiso, pins::kRadioMosi);
    delay(20);
}

void loop() {
    static unsigned round = 0;
    Serial.printf("\nRFM69CW wiring check #%u (nothing is transmitted)\n", ++round);
    resetRadio();
    // The other checks go through SPI and mean nothing if it fails.
    bool ok = checkSpi();
    if (ok) {
        const bool reset = checkReset();
        const bool dio = checkDio();
        ok = reset && dio;
    }
    Serial.println(ok ? "=> ALL GOOD" : "=> NOT YET");
    delay(3000);
}
