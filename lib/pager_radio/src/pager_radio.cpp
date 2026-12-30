// SPDX-License-Identifier: GPL-3.0-only
// Register values and FIFO loop derived from CelebWeather's radio.cpp,
// Copyright (C) Olivier Sannier, https://github.com/obones/CelebWeather
#include "pager_radio.h"

#include <algorithm>
#include <array>
#include <iterator>

struct RadioSignal {
    uint32_t frequencyHz;
    uint16_t bitrateDivider;  // from the 32 MHz crystal
    uint16_t deviationSteps;  // of 61 Hz
    uint32_t byteUs;
};

namespace {

constexpr uint32_t kPagerFrequencyHz = 466206250;
constexpr uint32_t kCrystalHz = 32000000;

constexpr RadioSignal kPagerSignal{kPagerFrequencyHz, 0x682B, 74, PagerRadio::kByteUs};  // 4517 Hz
// A TX35 sensor: 9578 bps, 20 kHz. Measured on a recording, see specs/protocol.md.
constexpr RadioSignal kSensorSignals[] = {
    {868260000, 3341, 328, 835}, {868300000, 3341, 328, 835}, {868340000, 3341, 328, 835}};

constexpr size_t kFifoFill = 64;
constexpr size_t kFifoThreshold = 48;
constexpr size_t kFifoTopUp = 16;
constexpr uint8_t kFiller = 0xAA;

constexpr uint8_t kAmplifiersOff = 0x00;
constexpr uint8_t kLowestPower = RADIOLIB_RF69_PA0_ON;  // PA0 only, output level 0: -18 dBm

constexpr uint8_t kModeStandby = RADIOLIB_RF69_STANDBY;
constexpr uint8_t kModeTransmit = RADIOLIB_RF69_TX;

// RegIrqFlags1
constexpr uint8_t kModeReady = 0x80;
constexpr uint8_t kTxReady = 0x20;
// RegIrqFlags2
constexpr uint8_t kFifoFull = 0x80;
constexpr uint8_t kFifoNotEmpty = 0x40;
constexpr uint8_t kFifoLevel = 0x20;
constexpr uint8_t kFifoOverrun = 0x10;  // writing it clears the FIFO

// Go to standby when the FIFO runs dry. The chip needs an exit condition too, so we give it one
// that can't happen while transmitting. RadioLib's EXIT_COND constants are not used: they sit in
// the wrong bits.
constexpr uint8_t kAutoModesOff = 0x00;
constexpr uint8_t kEnterOnFifoEmpty = 0b111 << 5;
constexpr uint8_t kExitOnCrcOk = 0b011 << 2;
constexpr uint8_t kIntermediateStandby = 0b01;
constexpr uint8_t kStopWhenEmpty = kEnterOnFifoEmpty | kExitOnCrcOk | kIntermediateStandby;

struct RegisterValue {
    const char* name;
    uint8_t address;
    uint8_t value;
};

// What the radio must hold in standby, before and after every frame, whatever the signal.
constexpr RegisterValue kCommonRegisters[] = {
    {"OpMode", RADIOLIB_RF69_REG_OP_MODE, kModeStandby},
    {"PaLevel", RADIOLIB_RF69_REG_PA_LEVEL, kAmplifiersOff},
    {"DataModul", RADIOLIB_RF69_REG_DATA_MODUL, 0x00},  // packet mode, FSK, no shaping
    {"PaRamp", RADIOLIB_RF69_REG_PA_RAMP, 0x09},  // 40 us
    {"Ocp", RADIOLIB_RF69_REG_OCP, 0x1A},         // over-current protection on, 95 mA
    {"PreambleMsb", RADIOLIB_RF69_REG_PREAMBLE_MSB, 0},
    {"PreambleLsb", RADIOLIB_RF69_REG_PREAMBLE_LSB, 0},
    {"SyncConfig", RADIOLIB_RF69_REG_SYNC_CONFIG, 0x00},
    {"PacketConfig1", RADIOLIB_RF69_REG_PACKET_CONFIG_1, 0x00},  // fixed length, no CRC or whitening
    {"PayloadLength", RADIOLIB_RF69_REG_PAYLOAD_LENGTH, 0},      // with fixed length: unlimited
    {"AutoModes", RADIOLIB_RF69_REG_AUTO_MODES, kAutoModesOff},
    {"FifoThresh", RADIOLIB_RF69_REG_FIFO_THRESH, 0x80 | kFifoThreshold},  // start when not empty
    {"PacketConfig2", RADIOLIB_RF69_REG_PACKET_CONFIG_2, 0x02},            // no encryption
    {"TestPa1", RADIOLIB_RF69_REG_TEST_PA1, 0x55},                         // +20 dBm mode off
    {"TestPa2", RADIOLIB_RF69_REG_TEST_PA2, 0x70},
};

std::vector<RegisterValue> registersFor(const RadioSignal& signal) {
    const uint32_t frf =
        static_cast<uint32_t>((static_cast<uint64_t>(signal.frequencyHz) << 19) / kCrystalHz);
    const auto byte = [](uint32_t value, int index) {
        return static_cast<uint8_t>(value >> (8 * index));
    };
    std::vector<RegisterValue> registers(std::begin(kCommonRegisters), std::end(kCommonRegisters));
    registers.insert(registers.end(),
                     {{"BitrateMsb", RADIOLIB_RF69_REG_BITRATE_MSB, byte(signal.bitrateDivider, 1)},
                      {"BitrateLsb", RADIOLIB_RF69_REG_BITRATE_LSB, byte(signal.bitrateDivider, 0)},
                      {"FdevMsb", RADIOLIB_RF69_REG_FDEV_MSB, byte(signal.deviationSteps, 1)},
                      {"FdevLsb", RADIOLIB_RF69_REG_FDEV_LSB, byte(signal.deviationSteps, 0)},
                      {"FrfMsb", RADIOLIB_RF69_REG_FRF_MSB, byte(frf, 2)},
                      {"FrfMid", RADIOLIB_RF69_REG_FRF_MID, byte(frf, 1)},
                      {"FrfLsb", RADIOLIB_RF69_REG_FRF_LSB, byte(frf, 0)}});
    return registers;
}

constexpr size_t kLogCapacity = sizeof(AirtimeLog::entries) / sizeof(AirtimeLog::Entry);

uint32_t logChecksum(const AirtimeLog& log) {
    uint32_t sum = 0x504F4353;  // so that memory full of zeros is not a valid log
    const auto add = [&sum](uint32_t value) { sum = (sum ^ value) * 16777619; };
    add(log.count);
    for (const AirtimeLog::Entry& entry : log.entries) {
        add(entry.endMs);
        add(entry.durationMs);
    }
    return sum;
}

uint32_t frameDurationUs(size_t frameBytes, const RadioSignal& signal) {
    return static_cast<uint32_t>(frameBytes) * signal.byteUs;
}

// When to give up on a frame: 10 % more, plus the filler and some margin for the shortest ones. The
// last figure is for sensor packets, which last only a few times our polling interval.
uint32_t frameTimeoutUs(size_t frameBytes, const RadioSignal& signal) {
    const uint32_t durationUs = frameDurationUs(frameBytes, signal);
    return durationUs + durationUs / 10 + std::max<uint32_t>(2 * signal.byteUs, 5000);
}

}  // namespace

const char* toString(RadioStatus status) {
    switch (status) {
        case RadioStatus::Ok: return "ok";
        case RadioStatus::NotReady: return "radio not ready";
        case RadioStatus::ChipNotFound: return "radio not found";
        case RadioStatus::RegisterMismatch: return "unexpected register value";
        case RadioStatus::BadLength: return "bad frame length";
        case RadioStatus::TooSoon: return "too soon after the last frame";
        case RadioStatus::AirtimeLimit: return "hourly airtime limit reached";
        case RadioStatus::Overrun: return "FIFO overrun";
        case RadioStatus::Underrun: return "FIFO underrun";
        case RadioStatus::Timeout: return "timeout";
        case RadioStatus::CannotStop: return "radio did not confirm that it stopped";
    }
    return "unknown";
}

const char* toString(SensorChannel channel) {
    switch (channel) {
        case SensorChannel::Low: return "868.26 MHz";
        case SensorChannel::Centre: return "868.30 MHz";
        case SensorChannel::High: return "868.34 MHz";
    }
    return "unknown";
}

PagerRadio::PagerRadio(Module* module, AirtimeLog& log)
    : module_(module), chip_(module), log_(log), signal_(&kPagerSignal) {}

RadioStatus PagerRadio::begin() {
    ready_ = false;
    if (!logLoaded_) loadLog();
    ConfigFSK_t config;
    config.frequency = kPagerFrequencyHz;
    config.power = -18;
    const int16_t state = chip_.begin(config);
    if (state == RADIOLIB_ERR_CHIP_NOT_FOUND) return RadioStatus::ChipNotFound;
    // Runs even if begin() failed, because it also turns the amplifiers off.
    RadioStatus status = configure(kPagerSignal);
    if (status == RadioStatus::Ok && state != RADIOLIB_ERR_NONE) {
        status = RadioStatus::RegisterMismatch;
    }
    ready_ = status == RadioStatus::Ok;
    return status;
}

RadioStatus PagerRadio::configure(const RadioSignal& signal) {
    signal_ = &signal;
    const std::vector<RegisterValue> registers = registersFor(signal);
    for (const RegisterValue& r : registers) write(r.address, r.value);
    for (const RegisterValue& r : registers) {
        if (read(r.address) == r.value) continue;
        // A corrupted write may have started the transmitter.
        if (stop()) return RadioStatus::RegisterMismatch;
        ready_ = false;
        return RadioStatus::CannotStop;
    }
    return RadioStatus::Ok;
}

std::vector<RegisterReading> PagerRadio::readRegisters() {
    std::vector<RegisterReading> readings;
    for (const RegisterValue& r : registersFor(*signal_)) {
        readings.push_back({r.name, r.address, r.value, read(r.address)});
    }
    return readings;
}

SendResult PagerRadio::send(const std::vector<uint8_t>& frame, Output output) {
    SendResult result{RadioStatus::Ok};
    if (!ready_) {
        result.status = RadioStatus::NotReady;
        return result;
    }
    if (frame.empty() || frame.size() > kMaxFrameBytes) {
        result.status = RadioStatus::BadLength;
        return result;
    }
    const bool onAir = output == Output::OnAir;
    if (onAir) result.status = checkLimits(frame.size());
    if (result.status == RadioStatus::Ok) result.status = configure(kPagerSignal);
    if (result.status != RadioStatus::Ok) return result;

    if (onAir) {
        // Logged before it starts, with its longest possible duration, in case the board crashes.
        // checkLimits() has made sure that there is room.
        log_.entries[log_.count++] = {nowMs(), frameTimeoutUs(frame.size(), kPagerSignal) / 1000 + 1};
        saveLog();
    }
    const uint32_t startUs = nowUs();
    transmit(frame, output, result);
    if (onAir) {
        lastEndMs_ = nowMs();
        log_.entries[log_.count - 1] = {lastEndMs_, (nowUs() - startUs) / 1000 + 1};
        saveLog();
    }
    return result;
}

SendResult PagerRadio::sendSensorPacket(const std::vector<uint8_t>& packet, SensorChannel channel,
                                        Output output) {
    SendResult result{RadioStatus::Ok};
    const bool onAir = output == Output::OnAir;
    if (!ready_) {
        result.status = RadioStatus::NotReady;
    } else if (packet.empty() || packet.size() > kMaxSensorPacketBytes) {
        result.status = RadioStatus::BadLength;
    } else if (onAir && nowMs() - lastSensorEndMs_ < kMinSensorGapMs) {
        result.status = RadioStatus::TooSoon;
    } else {
        result.status = configure(kSensorSignals[static_cast<size_t>(channel)]);
    }
    if (result.status != RadioStatus::Ok) return result;
    transmit(packet, output, result);
    if (onAir) lastSensorEndMs_ = nowMs();
    return result;
}

// Sends a frame with the current configuration, then stops the radio.
void PagerRadio::transmit(const std::vector<uint8_t>& frame, Output output, SendResult& result) {
    // The FIFO reads empty while its last byte is still being sent. With a filler at the end, it
    // reads empty once the whole frame is out.
    std::vector<uint8_t> bytes = frame;
    bytes.push_back(kFiller);
    const size_t first = std::min(bytes.size(), kFifoFill);
    result.status = startTransmit(bytes.data(), first,
                                  output == Output::OnAir ? kLowestPower : kAmplifiersOff);
    if (result.status == RadioStatus::Ok) {
        result.status = feed(bytes.data(), bytes.size(), first, result);
    }
    if (!stop()) {
        ready_ = false;
        result.status = RadioStatus::CannotStop;
    }
}

RadioStatus PagerRadio::startTransmit(const uint8_t* firstBytes, size_t count, uint8_t paLevel) {
    write(RADIOLIB_RF69_REG_IRQ_FLAGS_2, kFifoOverrun);
    module_->SPIwriteRegisterBurst(RADIOLIB_RF69_REG_FIFO, firstBytes, count);
    // Armed after the FIFO is filled, and turned off again by stop().
    write(RADIOLIB_RF69_REG_AUTO_MODES, kStopWhenEmpty);
    write(RADIOLIB_RF69_REG_PA_LEVEL, paLevel);
    // Checked last: if the radio resets itself before this point, PA0 is back at full power.
    if (read(RADIOLIB_RF69_REG_AUTO_MODES) != kStopWhenEmpty) return RadioStatus::RegisterMismatch;
    if (read(RADIOLIB_RF69_REG_PA_LEVEL) != paLevel) return RadioStatus::RegisterMismatch;
    write(RADIOLIB_RF69_REG_OP_MODE, kModeTransmit);
    return RadioStatus::Ok;
}

RadioStatus PagerRadio::feed(const uint8_t* bytes, size_t count, size_t written,
                             SendResult& result) {
    const uint32_t frameUs = frameDurationUs(count - 1, *signal_);
    const uint32_t timeoutUs = frameTimeoutUs(count - 1, *signal_);
    const uint32_t startUs = nowUs();
    uint32_t lastPollUs = startUs;
    uint32_t lastFullUs = startUs;  // last time the FIFO was known to be above its threshold
    while (true) {
        module_->hal->delay(1);
        const uint32_t now = nowUs();
        result.longestPollUs = std::max(result.longestPollUs, now - lastPollUs);
        lastPollUs = now;
        result.durationUs = now - startUs;
        if (result.durationUs > timeoutUs) return RadioStatus::Timeout;

        const uint8_t flags = read(RADIOLIB_RF69_REG_IRQ_FLAGS_2);
        if (flags & kFifoOverrun) return RadioStatus::Overrun;
        const bool empty = !(flags & kFifoNotEmpty);
        if (written == count) {
            if (!empty) continue;
            // Ending even one byte early means that the frame is incomplete. The time is taken again,
            // since we may have been interrupted just before reading the flags.
            result.durationUs = nowUs() - startUs;
            return result.durationUs + signal_->byteUs / 2 >= frameUs ? RadioStatus::Ok
                                                                      : RadioStatus::Underrun;
        }
        if (empty) return RadioStatus::Underrun;
        if (flags & (kFifoFull | kFifoLevel)) {
            lastFullUs = now;
            continue;
        }
        const size_t length = std::min(count - written, kFifoTopUp);
        module_->SPIwriteRegisterBurst(RADIOLIB_RF69_REG_FIFO, bytes + written, length);
        written += length;
        // If this came too late, the FIFO may have run dry just before.
        if (nowUs() - lastFullUs > kMaxPollUs) return RadioStatus::Underrun;
    }
}

bool PagerRadio::isStopped() {
    if (read(RADIOLIB_RF69_REG_OP_MODE) != kModeStandby) return false;
    if (read(RADIOLIB_RF69_REG_PA_LEVEL) != kAmplifiersOff) return false;
    // The registers only show what was asked for. The flags show what the radio is doing.
    for (int i = 0; i < 5; ++i) {
        const uint8_t flags = read(RADIOLIB_RF69_REG_IRQ_FLAGS_1);
        if ((flags & kModeReady) && !(flags & kTxReady)) return true;
        module_->hal->delay(1);
    }
    return false;
}

bool PagerRadio::stop() {
    for (int attempt = 0; attempt < 2; ++attempt) {
        // The RESET wire works even if SPI does not.
        if (attempt > 0) chip_.reset();
        write(RADIOLIB_RF69_REG_OP_MODE, kModeStandby);
        write(RADIOLIB_RF69_REG_PA_LEVEL, kAmplifiersOff);
        write(RADIOLIB_RF69_REG_AUTO_MODES, kAutoModesOff);
        if (isStopped()) return true;
    }
    return false;
}

void PagerRadio::loadLog() {
    logLoaded_ = true;
    if (log_.count > kLogCapacity || log_.checksum != logChecksum(log_)) log_ = {};
    // The clock restarts with the board, so we can't tell how old the frames are. Assume the worst.
    lastEndMs_ = nowMs();
    lastSensorEndMs_ = lastEndMs_;
    for (AirtimeLog::Entry& entry : log_.entries) entry.endMs = lastEndMs_;
    saveLog();
}

void PagerRadio::saveLog() { log_.checksum = logChecksum(log_); }

RadioStatus PagerRadio::checkLimits(size_t frameBytes) {
    if (!ready_) return RadioStatus::NotReady;
    const uint32_t now = nowMs();
    // Forget the frames that are more than an hour old.
    size_t expired = 0;
    while (expired < log_.count && now - log_.entries[expired].endMs >= kAirtimeWindowMs) ++expired;
    std::copy(log_.entries + expired, log_.entries + log_.count, log_.entries);
    log_.count -= expired;
    saveLog();

    if (now - lastEndMs_ < kMinGapMs) return RadioStatus::TooSoon;
    uint32_t totalMs = frameTimeoutUs(frameBytes, kPagerSignal) / 1000 + 1;
    for (size_t i = 0; i < log_.count; ++i) totalMs += log_.entries[i].durationMs;
    const bool full = log_.count == kLogCapacity;
    return full || totalMs > kMaxAirtimeMs ? RadioStatus::AirtimeLimit : RadioStatus::Ok;
}

FailsafeResult PagerRadio::testFailsafe() {
    FailsafeResult result{ready_ ? configure(kPagerSignal) : RadioStatus::NotReady};
    if (result.status != RadioStatus::Ok) return result;
    RadioLibHal* hal = module_->hal;

    const std::array<uint8_t, kFifoFill> bytes{};
    result.status = startTransmit(bytes.data(), bytes.size(), kAmplifiersOff);
    if (result.status == RadioStatus::Ok) {
        const uint32_t startUs = nowUs();
        do {
            hal->delay(1);
            result.emptyAfterUs = nowUs() - startUs;
            if (result.emptyAfterUs > 2 * kFifoFill * kByteUs) result.status = RadioStatus::Timeout;
        } while (result.status == RadioStatus::Ok &&
                 (read(RADIOLIB_RF69_REG_IRQ_FLAGS_2) & kFifoNotEmpty));
    }
    if (result.status == RadioStatus::Ok) {
        hal->delay(50);
        result.irqFlags1 = read(RADIOLIB_RF69_REG_IRQ_FLAGS_1);
        // A radio that still transmits sends these four bytes within 27 ms. One that has stopped
        // keeps them.
        module_->SPIwriteRegisterBurst(RADIOLIB_RF69_REG_FIFO, bytes.data(), 4);
        hal->delay(100);
        result.stoppedByItself = read(RADIOLIB_RF69_REG_IRQ_FLAGS_2) & kFifoNotEmpty;
    }
    if (!stop()) {
        ready_ = false;
        result.status = RadioStatus::CannotStop;
    }
    return result;
}
