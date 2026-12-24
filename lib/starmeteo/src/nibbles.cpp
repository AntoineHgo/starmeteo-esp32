// SPDX-License-Identifier: GPL-3.0-only
// The character table comes from CelebWeather, Copyright (C) Olivier Sannier (GPL-3.0),
// https://github.com/obones/CelebWeather, itself based on rf-tools by Jean-François DEL NERO.
#include "nibbles.h"

namespace starmeteo {

char encodeSixBits(uint8_t value) {
    value &= 0x3F;
    if (value == 3) return 's';
    if (value == 32) return 'p';
    if (value >= 59) return static_cast<char>('k' + (value - 59));
    return static_cast<char>(' ' + value);
}

void NibbleWriter::bits(uint32_t value, unsigned width) {
    while (width-- > 0) {
        if (bitCount_ % 4 == 0) nibbles_.push_back(0);
        const uint8_t bit = (value >> width) & 1u;
        nibbles_.back() |= static_cast<uint8_t>(bit << (3 - bitCount_ % 4));
        ++bitCount_;
    }
}

void NibbleWriter::align() {
    while (bitCount_ % 4 != 0) bits(0, 1);
}

uint8_t NibbleWriter::checksum(size_t first) const {
    uint8_t sum = 7;
    for (size_t i = first; i < size(); ++i) sum = static_cast<uint8_t>(sum + nibbles_[i]);
    return sum;
}

std::string NibbleWriter::toMessage() const {
    std::string message;
    for (size_t bit = 0; bit + 6 <= bitCount_; bit += 6) {
        uint8_t value = 0;
        for (size_t i = bit; i < bit + 6; ++i) {
            value = static_cast<uint8_t>((value << 1) | ((nibbles_[i / 4] >> (3 - i % 4)) & 1));
        }
        message += encodeSixBits(value);
    }
    return message;
}

}  // namespace starmeteo
