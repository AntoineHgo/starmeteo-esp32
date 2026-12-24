// SPDX-License-Identifier: GPL-3.0-only
// Cross-checks our POCSAG layer against RadioLib's PagerClient, in both directions, through a
// fake radio. RadioLib is independent of both this library and CelebWeather.
#include <unity.h>

#include <RadioLib.h>

#include <string>
#include <vector>

#include "forecast.h"
#include "frames.h"
#include "nibbles.h"
#include "pocsag.h"

using namespace starmeteo;

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kCarrier = 466206250;
constexpr uint32_t kOtherAddress = 25184;
constexpr size_t kRadioLibPreambleBits = 576;
constexpr size_t kBatchBits = 17 * 32;

class FakeHal : public RadioLibHal {
public:
    FakeHal() : RadioLibHal(0, 1, 0, 1, 1, 2) {}
    void pinMode(uint32_t, uint32_t) override {}
    void digitalWrite(uint32_t, uint32_t) override {}
    uint32_t digitalRead(uint32_t) override { return 0; }
    void attachInterrupt(uint32_t, void (*)(void), uint32_t) override {}
    void detachInterrupt(uint32_t) override {}
    void delay(RadioLibTime_t) override {}
    void delayMicroseconds(RadioLibTime_t) override {}
    RadioLibTime_t millis() override { return now_ / 1000; }
    RadioLibTime_t micros() override { return now_ += 1000; }  // ends the bit-timing wait loops
    long pulseIn(uint32_t, uint32_t, RadioLibTime_t) override { return 0; }
    int16_t spiBegin() override { return RADIOLIB_ERR_NONE; }
    void spiBeginTransaction() override {}
    int16_t spiTransfer(uint8_t*, size_t, uint8_t*) override { return RADIOLIB_ERR_NONE; }
    void spiEndTransaction() override {}
    int16_t spiEnd() override { return RADIOLIB_ERR_NONE; }

private:
    RadioLibTime_t now_ = 0;
};

class FakeRadio : public PhysicalLayer {
public:
    std::vector<bool> tones;  // one entry per transmitted bit, true for the high tone

    int16_t transmitDirect(uint32_t frequency) override {
        // PagerClient computes the carrier as a float: compare with the middle, not exact values.
        tones.push_back(frequency > kCarrier);
        return RADIOLIB_ERR_NONE;
    }

    // Our bytes as the receiver sees them: the RFM69 sends a 1 on the high tone and a receiver
    // in direct mode reads the high tone as a 1.
    void receive(const std::vector<uint8_t>& bytes) {
        for (uint8_t byte : bytes) {
            for (int bit = 7; bit >= 0; --bit) updateDirectBuffer((byte >> bit) & 1);
        }
    }

    int16_t standby() override { return RADIOLIB_ERR_NONE; }
    int16_t setFrequency(uint32_t) override { return RADIOLIB_ERR_NONE; }
    int16_t setBitRate(uint32_t) override { return RADIOLIB_ERR_NONE; }
    int16_t setFrequencyDeviation(uint32_t) override { return RADIOLIB_ERR_NONE; }
    int16_t setEncoding(uint8_t) override { return RADIOLIB_ERR_NONE; }
    int16_t setDataShaping(uint8_t) override { return RADIOLIB_ERR_NONE; }
    int16_t receiveDirect() override { return RADIOLIB_ERR_NONE; }
    void setDirectAction(void (*)(void)) override {}

private:
    FakeHal hal_;
    Module module_{&hal_, RADIOLIB_NC, RADIOLIB_NC, RADIOLIB_NC};
    Module* getMod() override { return &module_; }
};

// Every message this project sends, plus all lengths around the codeword and batch boundaries.
std::vector<std::string> messages() {
    std::vector<std::string> all{encodeWakeUp()};
    const Date today{2026, 12, 24};
    const int department = 31;
    Forecast forecast{};
    forecast.firstDay = today;
    for (size_t d = 0; d < kForecastDays; ++d) {
        const int shift = static_cast<int>(d);
        forecast.days[d] = {-7 + 3 * shift, 4 + 5 * shift, {{0x0A, 0x18, 0x03, 0x04, 0x1D}},
                            static_cast<uint8_t>(2 * d)};
    }
    std::string message;
    TEST_ASSERT_TRUE(Status::Ok == encodeTime({today, 18, 1}, &department, 1, message));
    all.push_back(message);
    TEST_ASSERT_TRUE(Status::Ok == encodeForecastLong(forecast, today, 31, 0, message));
    TEST_ASSERT_EQUAL_size_t(86, message.size());
    all.push_back(message);
    TEST_ASSERT_TRUE(Status::Ok == encodeForecastShort(forecast, today, 31, 0, message));
    all.push_back(message);
    for (size_t length = 1; length <= kMaxMessageLength; ++length) {
        std::string filler;
        for (size_t i = 0; i < length; ++i) {
            filler += encodeSixBits(static_cast<uint8_t>(i * 23 + length * 7));
        }
        all.push_back(filler);
    }
    return all;
}

void test_our_bits_match_radiolib_encoder() {
    for (const std::string& message : messages()) {
        FakeRadio radio;
        PagerClient pager(&radio);
        TEST_ASSERT_EQUAL_INT(RADIOLIB_ERR_NONE, pager.begin(kCarrier, 1200));
        // c_str(): RadioLib reads one byte too far when the last character spans two codewords,
        // and the terminating NUL gives that byte the value we need.
        TEST_ASSERT_EQUAL_INT(RADIOLIB_ERR_NONE,
                              pager.transmit(message.c_str(), kPocsagAddress, RADIOLIB_PAGER_ASCII));

        std::vector<uint8_t> bytes;
        TEST_ASSERT_TRUE(Status::Ok == buildPocsag(message, bytes));
        std::vector<bool> ours;
        for (size_t i = kPreambleBytes; i < bytes.size(); ++i) {
            for (int bit = 7; bit >= 0; --bit) ours.push_back((bytes[i] >> bit) & 1);
        }
        // Allowed difference 1: preamble length. Its tones must still alternate the same way.
        for (size_t i = 0; i < kRadioLibPreambleBits; ++i) {
            TEST_ASSERT_EQUAL_INT((bytes[0] >> (7 - i % 8)) & 1, radio.tones[i]);
        }
        const std::vector<bool> theirs(radio.tones.begin() + kRadioLibPreambleBits,
                                       radio.tones.end());
        // Allowed difference 2: a final idle batch when the message fills the previous one.
        const size_t words = 1 + (message.size() * 7 + 19) / 20;
        const size_t extraBits = words % 16 == 0 ? kBatchBits : 0;
        TEST_ASSERT_EQUAL_size_t(theirs.size() + extraBits, ours.size());
        for (size_t i = 0; i < theirs.size(); ++i) {
            TEST_ASSERT_EQUAL_INT_MESSAGE(theirs[i], ours[i], message.c_str());
        }
    }
}

int16_t receiveWithRadioLib(const std::vector<uint8_t>& bytes, uint32_t listenAddress,
                            std::string& text, uint32_t& address) {
    FakeRadio radio;
    PagerClient pager(&radio);
    TEST_ASSERT_EQUAL_INT(RADIOLIB_ERR_NONE, pager.begin(kCarrier, 1200));
    // The sync word is searched in the bit stream, as on a real receiver.
    TEST_ASSERT_EQUAL_INT(RADIOLIB_ERR_NONE, pager.startReceive(0, listenAddress));
    radio.receive(bytes);
    uint8_t data[256] = {};
    size_t length = sizeof(data);
    const int16_t state = pager.readData(data, &length, &address);
    text.assign(reinterpret_cast<const char*>(data), state == RADIOLIB_ERR_NONE ? length : 0);
    return state;
}

void test_radiolib_decodes_our_bits() {
    for (const std::string& message : messages()) {
        std::vector<uint8_t> bytes;
        TEST_ASSERT_TRUE(Status::Ok == buildPocsag(message, bytes));
        std::string text;
        uint32_t address = 0;
        TEST_ASSERT_EQUAL_INT(RADIOLIB_ERR_NONE,
                              receiveWithRadioLib(bytes, kPocsagAddress, text, address));
        TEST_ASSERT_EQUAL_UINT32(kPocsagAddress, address);
        // The unused bits of the last codeword decode as NUL characters.
        TEST_ASSERT_TRUE(text.size() >= message.size());
        TEST_ASSERT_EQUAL_STRING(message.c_str(), text.c_str());
        TEST_ASSERT_EQUAL_size_t(std::string::npos, text.find_first_not_of('\0', message.size()));
    }
}

void test_radiolib_rejects_wrong_polarity_and_address() {
    std::vector<uint8_t> bytes;
    TEST_ASSERT_TRUE(Status::Ok == buildPocsag(encodeWakeUp(), bytes));
    std::string text;
    uint32_t address = 0;
    TEST_ASSERT_NOT_EQUAL(RADIOLIB_ERR_NONE,
                          receiveWithRadioLib(bytes, kOtherAddress, text, address));
    for (uint8_t& byte : bytes) byte = static_cast<uint8_t>(~byte);
    TEST_ASSERT_NOT_EQUAL(RADIOLIB_ERR_NONE,
                          receiveWithRadioLib(bytes, kPocsagAddress, text, address));
}

}  // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_our_bits_match_radiolib_encoder);
    RUN_TEST(test_radiolib_decodes_our_bits);
    RUN_TEST(test_radiolib_rejects_wrong_polarity_and_address);
    return UNITY_END();
}
