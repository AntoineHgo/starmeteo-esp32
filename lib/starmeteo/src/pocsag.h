// SPDX-License-Identifier: GPL-3.0-only
// Network layer: standard POCSAG, alphanumeric, to the station's address.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "types.h"

namespace starmeteo {

constexpr uint32_t kPocsagAddress = 25176;
constexpr uint8_t kPocsagFunction = 3;
constexpr size_t kPreambleBytes = 104;  // 832 bits as upstream, the standard requires 576
constexpr size_t kMaxMessageLength = 91;

// Builds the complete transmission, ready for the RFM69 FIFO in packet mode. Bytes are already
// inverted: the radio sends a 1 on the high tone, POCSAG wants it on the low one.
Status buildPocsag(const std::string& message, std::vector<uint8_t>& bytes);

}  // namespace starmeteo
