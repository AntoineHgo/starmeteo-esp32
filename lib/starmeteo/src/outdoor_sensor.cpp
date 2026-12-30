// SPDX-License-Identifier: GPL-3.0-only
#include "outdoor_sensor.h"

#include <iterator>

namespace starmeteo {
namespace {

// CRC-8, polynomial x^8 + x^5 + x^4 + 1, initial value 0.
uint8_t crc8(const uint8_t* bytes, size_t count) {
    uint8_t crc = 0;
    for (size_t i = 0; i < count; ++i) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = static_cast<uint8_t>((crc << 1) ^ (crc & 0x80 ? 0x31 : 0));
        }
    }
    return crc;
}

}  // namespace

Status encodeSensorPacket(const SensorReading& reading, std::vector<uint8_t>& bytes) {
    bytes.clear();
    if (reading.id < 0 || reading.id > 63) return Status::BadSensorId;
    if (reading.temperatureTenths < -400 || reading.temperatureTenths > 599) {
        return Status::BadTemperature;
    }
    if (reading.humidity != kNoHumidity && (reading.humidity < 0 || reading.humidity > 100)) {
        return Status::BadHumidity;
    }

    // Start nibble 9, id on 6 bits, new-battery bit, unused bit, then three decimal digits.
    const int shifted = reading.temperatureTenths + 400;
    const uint8_t data[] = {
        static_cast<uint8_t>(0x90 | reading.id >> 2),
        static_cast<uint8_t>((reading.id & 3) << 6 | (reading.newBattery ? 0x20 : 0) |
                             shifted / 100),
        static_cast<uint8_t>((shifted / 10 % 10) << 4 | shifted % 10),
        static_cast<uint8_t>(reading.humidity),  // the high bit would mean a weak battery
    };
    bytes = {0xAA, 0xAA, 0xAA, 0x2D, 0xD4};
    bytes.insert(bytes.end(), std::begin(data), std::end(data));
    bytes.push_back(crc8(data, sizeof(data)));
    bytes.push_back(0xAA);
    return Status::Ok;
}

}  // namespace starmeteo
