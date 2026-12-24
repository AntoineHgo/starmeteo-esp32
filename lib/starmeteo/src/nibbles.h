// SPDX-License-Identifier: GPL-3.0-only
// Presentation layer: nibbles packed into 6-bit characters.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace starmeteo {

// Character carrying a 6-bit value (upstream protocol.md, "Niveau présentation").
char encodeSixBits(uint8_t value);

class NibbleWriter {
public:
    // Appends the `width` low bits of `value`, most significant first.
    void bits(uint32_t value, unsigned width);
    void nibble(uint8_t value) { bits(value, 4); }
    void byte(uint8_t value) { bits(value, 8); }
    // Pads with zero bits up to the next nibble boundary.
    void align();

    // Complete nibbles written so far.
    size_t size() const { return bitCount_ / 4; }

    // Sum of the nibbles in [first, size()), starting at 7, modulo 256. Append it as one nibble
    // or two depending on the field.
    uint8_t checksum(size_t first) const;

    // Packs into characters. As upstream does, an incomplete last character is dropped, which
    // costs most frames their constant trailing nibble.
    std::string toMessage() const;

private:
    std::vector<uint8_t> nibbles_;
    size_t bitCount_ = 0;
};

}  // namespace starmeteo
