// SPDX-License-Identifier: GPL-3.0-only
// ESP32-C6-DevKitC-1 to RFM69CW. Rationale and wiring steps: specs/hardware.md.
#pragma once

#include <cstdint>

namespace pins {

constexpr uint8_t kRadioNss = 18;
constexpr uint8_t kRadioMosi = 19;
constexpr uint8_t kRadioMiso = 20;
constexpr uint8_t kRadioSck = 21;
constexpr uint8_t kRadioReset = 22;  // active high
constexpr uint8_t kRadioDio0 = 23;
constexpr uint8_t kRadioDio1 = 2;

constexpr uint8_t kBootButton = 9;  // active low, on the board

}  // namespace pins
