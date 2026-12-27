// SPDX-License-Identifier: GPL-3.0-only
// The packets of a La Crosse "IT+" outdoor sensor, to stand in for a missing one. They have nothing
// to do with POCSAG, see "Outdoor sensor" in specs/protocol.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "types.h"

namespace starmeteo {

constexpr size_t kSensorPacketBytes = 11;
constexpr int kNoHumidity = 106;  // what a sensor without a humidity probe sends

struct SensorReading {
    int id;                 // 0-63
    bool newBattery;        // real sensors set it for a while after the batteries are inserted
    int temperatureTenths;  // -400 to 599, in tenths of a degree Celsius
    int humidity;           // 0-100 %, or kNoHumidity
};

// Builds the complete transmission: preamble, sync word, reading, checksum, and a spare byte in case the
// radio stops slightly early. A 1 is the high tone.
Status encodeSensorPacket(const SensorReading& reading, std::vector<uint8_t>& bytes);

}  // namespace starmeteo
