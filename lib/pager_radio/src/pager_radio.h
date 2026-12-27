// SPDX-License-Identifier: GPL-3.0-only
// RFM69 driver for POCSAG frames longer than the radio's 66-byte FIFO. Register values come from
// CelebWeather's radio.cpp, see specs/toolchain.md. Power and airtime rules: specs/regulatory.md.
// It can also send the short packets of an outdoor sensor, in the 868 MHz band.
#pragma once

#include <RadioLib.h>

#include <cstddef>
#include <cstdint>
#include <vector>

enum class RadioStatus : uint8_t {
    Ok,
    NotReady,          // begin() has not succeeded
    ChipNotFound,
    RegisterMismatch,  // a register does not hold the value we wrote
    BadLength,
    TooSoon,           // less than the minimum gap since the last frame on air, or the first begin()
    AirtimeLimit,      // the frame would exceed kMaxAirtimeMs in kAirtimeWindowMs
    Overrun,           // the FIFO was written faster than it drains
    Underrun,          // the FIFO ran dry, or may have, before the end of the frame
    Timeout,
    CannotStop,        // the radio did not confirm that it stopped transmitting, even after a reset
};
const char* toString(RadioStatus status);

enum class Output : uint8_t {
    DryRun,  // transmit mode with every amplifier off
    OnAir,   // -18 dBm, the lowest level the chip has
};

// Where to send sensor packets: 868.26, 868.30 or 868.34 MHz. The exact frequency that the station
// listens to is unknown.
enum class SensorChannel : uint8_t { Low, Centre, High };
const char* toString(SensorChannel channel);

struct SendResult {
    RadioStatus status;
    uint32_t durationUs = 0;     // from entering transmit mode to the end of the frame
    uint32_t longestPollUs = 0;  // should stay well below PagerRadio::kMaxPollUs
};

struct FailsafeResult {
    RadioStatus status;
    uint32_t emptyAfterUs = 0;    // when the FIFO ran dry
    uint8_t irqFlags1 = 0;        // RegIrqFlags1 after that
    bool stoppedByItself = false;
};

struct RegisterReading {
    const char* name;
    uint8_t address;
    uint8_t expected;
    uint8_t actual;
};

// The frames sent on air in the last hour, oldest first. Keep it in memory that survives a reboot
// (RTC_NOINIT_ATTR), or a crash loop would escape the hourly limit. It may hold anything after a
// power-up: PagerRadio checks it.
struct AirtimeLog {
    struct Entry {
        uint32_t endMs;
        uint32_t durationMs;
    };
    Entry entries[32];
    uint32_t count;
    uint32_t checksum;
};

struct RadioSignal;  // frequency, speed and deviation

class PagerRadio {
public:
    static constexpr size_t kMaxFrameBytes = 308;
    static constexpr uint32_t kMinGapMs = 4000;
    static constexpr uint32_t kMaxAirtimeMs = 20000;
    static constexpr uint32_t kAirtimeWindowMs = 3600000;
    static constexpr uint32_t kByteUs = 6667;               // 8 bits at 1200 bps
    static constexpr uint32_t kMaxPollUs = 47 * kByteUs;    // a FIFO above its threshold lasts longer

    static constexpr size_t kMaxSensorPacketBytes = 11;
    // This gap alone keeps the duty cycle under the 1 % allowed around 868 MHz, whatever the length.
    static constexpr uint32_t kMinSensorGapMs = 1900;

    PagerRadio(Module* module, AirtimeLog& log);

    // Resets and configures the radio. Never transmits. The first call also loads the airtime log.
    RadioStatus begin();

    // Whether the radio is ready, and the gap and airtime limits allow a frame on air now. send() checks
    // it again.
    RadioStatus checkLimits(size_t frameBytes);

    // Sends one complete frame and blocks until it is over. The bytes go out as they are, see
    // buildPocsag(). On return the radio is in standby with its amplifiers off, or the status is
    // CannotStop.
    SendResult send(const std::vector<uint8_t>& frame, Output output);

    // Same for one sensor packet around 868 MHz, see encodeSensorPacket(). It has its own limit, and
    // changes nothing to those of send(), which sets the pager frequency again by itself.
    SendResult sendSensorPacket(const std::vector<uint8_t>& packet, SensorChannel channel,
                                Output output);

    // Fills the FIFO once, amplifiers off, and watches whether the radio stops when it runs dry.
    // This is what protects against a crash in the middle of a frame.
    FailsafeResult testFailsafe();

    // Compares the radio with the signal it was last configured for.
    std::vector<RegisterReading> readRegisters();

private:
    RadioStatus configure(const RadioSignal& signal);
    void transmit(const std::vector<uint8_t>& frame, Output output, SendResult& result);
    RadioStatus startTransmit(const uint8_t* firstBytes, size_t count, uint8_t paLevel);
    RadioStatus feed(const uint8_t* bytes, size_t count, size_t written, SendResult& result);
    bool stop();
    bool isStopped();
    void loadLog();
    void saveLog();

    uint8_t read(uint8_t address) { return module_->SPIreadRegister(address); }
    void write(uint8_t address, uint8_t value) { module_->SPIwriteRegister(address, value); }
    uint32_t nowMs() { return static_cast<uint32_t>(module_->hal->millis()); }
    uint32_t nowUs() { return static_cast<uint32_t>(module_->hal->micros()); }

    Module* module_;
    RF69 chip_;
    bool ready_ = false;
    AirtimeLog& log_;
    bool logLoaded_ = false;
    uint32_t lastEndMs_ = 0;
    uint32_t lastSensorEndMs_ = 0;
    const RadioSignal* signal_;  // what configure() last set
};
