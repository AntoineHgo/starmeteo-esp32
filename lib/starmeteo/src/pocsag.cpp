// SPDX-License-Identifier: GPL-3.0-only
#include "pocsag.h"

namespace starmeteo {
namespace {

constexpr uint32_t kSyncWord = 0x7CD215D8;
constexpr uint32_t kIdleWord = 0x7A89C197;
constexpr size_t kWordsPerBatch = 16;
constexpr unsigned kDataBitsPerWord = 20;
constexpr unsigned kBitsPerChar = 7;

// Completes a codeword whose 21 data bits are in bits 31-11: BCH(31,21), then even parity.
uint32_t addCheckBits(uint32_t data) {
    constexpr uint32_t kGenerator = 0x769;  // x^10 + x^9 + x^8 + x^6 + x^5 + x^3 + 1
    uint32_t remainder = data;
    for (int bit = 31; bit >= 11; --bit) {
        if (remainder & (1u << bit)) remainder ^= kGenerator << (bit - 10);
    }
    const uint32_t word = data | remainder;
    uint32_t parity = 0;
    for (uint32_t rest = word; rest != 0; rest >>= 1) parity ^= rest & 1u;
    return word | parity;
}

}  // namespace

Status buildPocsag(const std::string& message, std::vector<uint8_t>& bytes) {
    bytes.clear();
    if (message.empty() || message.size() > kMaxMessageLength) return Status::BadMessage;
    for (char c : message) {
        if (static_cast<unsigned char>(c) > 0x7F) return Status::BadMessage;
    }

    // The address goes in the frame given by its 3 low bits, two codewords per frame.
    std::vector<uint32_t> words((kPocsagAddress & 7) * 2, kIdleWord);
    words.push_back(addCheckBits((kPocsagAddress >> 3) << 13 | uint32_t{kPocsagFunction} << 11));

    // 7-bit characters, least significant bit first, 20 bits per codeword.
    const size_t bitCount = message.size() * kBitsPerChar;
    for (size_t start = 0; start < bitCount; start += kDataBitsPerWord) {
        uint32_t data = 1u << 31;
        for (unsigned i = 0; i < kDataBitsPerWord && start + i < bitCount; ++i) {
            const size_t bit = start + i;
            const uint32_t value = (message[bit / kBitsPerChar] >> (bit % kBitsPerChar)) & 1;
            data |= value << (30 - i);
        }
        words.push_back(addCheckBits(data));
    }

    // Idle words fill the last batch. At least one must follow the message to end it, so a
    // message that fills its last batch exactly gets another one.
    words.resize((words.size() / kWordsPerBatch + 1) * kWordsPerBatch, kIdleWord);

    bytes.assign(kPreambleBytes, static_cast<uint8_t>(~0xAA));
    const auto append = [&bytes](uint32_t word) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            bytes.push_back(static_cast<uint8_t>(~(word >> shift)));
        }
    };
    for (size_t i = 0; i < words.size(); ++i) {
        if (i % kWordsPerBatch == 0) append(kSyncWord);
        append(words[i]);
    }
    return Status::Ok;
}

}  // namespace starmeteo
