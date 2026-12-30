// SPDX-License-Identifier: GPL-3.0-only
// Simulated RFM69 behind RadioLib's hardware interface: registers, FIFO, transmitter and clock.
// It follows the datasheet as we read it. The dry run on the board checks that reading.
#pragma once

#include <RadioLib.h>

#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <vector>

class FakeRf69 : public RadioLibHal {
public:
    static constexpr uint32_t kNss = 10, kDio0 = 11, kReset = 12, kDio1 = 13;

    explicit FakeRf69(uint64_t startMs = 1000)
        : RadioLibHal(0, 1, 0, 1, 1, 2), nowNs_(startMs * 1000000) {
        resetChip();
    }

    // What came out of the transmitter.
    std::vector<uint8_t> sent;          // complete bytes only
    std::set<uint8_t> powerLevels;      // RegPaLevel values seen while transmitting
    uint64_t transmitNs = 0;
    uint64_t poweredNs = 0;             // part of it with an amplifier on
    int transmissions = 0;
    int resets = 0;

    // Faults.
    std::map<uint8_t, uint8_t> stuckRegisters;
    bool autoModesWork = true;
    bool ignoresStandby = false;        // stays in transmit mode until it is reset
    bool resetWorks = true;
    int deadSpiValue = -1;              // 0-255: every read returns this and writes are lost
    std::function<void(FakeRf69&)> onDelay;      // called on every delay()
    std::function<void(FakeRf69&)> onFifoWrite;  // called before every write to the FIFO
    std::function<void(FakeRf69&, uint8_t)> onWrite;  // called after every register write

    void clearLog() {
        sent.clear();
        powerLevels.clear();
        transmitNs = poweredNs = 0;
        transmissions = resets = 0;
    }
    bool transmitting() const { return transmitting_; }
    uint8_t reg(uint8_t address) const { return registers_[address]; }
    void overfillFifo() { overrun_ = true; }
    void injectWrite(uint8_t address, uint8_t value) { writeRegister(address, value); }
    void restartClock() { clockStartNs_ = nowNs_; }  // as when the board reboots
    void setFifo(size_t count) { fifo_.assign(count, 0x55); }
    uint64_t nowNs() const { return nowNs_; }

    void advanceUs(uint64_t us) {
        uint64_t left = us * 1000;
        while (left > 0) {
            uint64_t step = left;
            if (transmitting_ && shifting_ && remainingNs_ < step) step = remainingNs_;
            nowNs_ += step;
            left -= step;
            if (!transmitting_) continue;
            transmitNs += step;
            powerLevels.insert(registers_[0x11]);
            if (registers_[0x11] & 0xE0) poweredNs += step;
            if (!shifting_) continue;
            remainingNs_ -= step;
            if (remainingNs_ == 0) {
                sent.push_back(shiftRegister_);
                shifting_ = false;
                loadShiftRegister();
            }
        }
    }

    void pinMode(uint32_t, uint32_t) override {}
    void digitalWrite(uint32_t pin, uint32_t value) override {
        if (pin == kReset && value && resetWorks) {
            resetChip();
            ++resets;
            awakeAtNs_ = nowNs_ + 6000000;
        }
    }
    uint32_t digitalRead(uint32_t) override { return 0; }
    void attachInterrupt(uint32_t, void (*)(void), uint32_t) override {}
    void detachInterrupt(uint32_t) override {}
    void delay(RadioLibTime_t ms) override {
        advanceUs(ms * 1000);
        if (onDelay) onDelay(*this);
    }
    void delayMicroseconds(RadioLibTime_t us) override { advanceUs(us); }
    // The counters are 32 bits wide on the ESP32, and wrap around.
    RadioLibTime_t millis() override {
        advanceUs(1);
        return static_cast<uint32_t>((nowNs_ - clockStartNs_) / 1000000);
    }
    RadioLibTime_t micros() override {
        advanceUs(1);
        return static_cast<uint32_t>((nowNs_ - clockStartNs_) / 1000);
    }
    long pulseIn(uint32_t, uint32_t, RadioLibTime_t) override { return 0; }
    int16_t spiBegin() override { return RADIOLIB_ERR_NONE; }
    void spiBeginTransaction() override {}
    void spiEndTransaction() override {}
    int16_t spiEnd() override { return RADIOLIB_ERR_NONE; }

    int16_t spiTransfer(uint8_t* out, size_t length, uint8_t* in) override {
        if (out[0] == 0x80 && onFifoWrite) onFifoWrite(*this);
        advanceUs(4 * length);
        if (nowNs_ < awakeAtNs_) {  // still starting after a reset
            memset(in, 0, length);
            return RADIOLIB_ERR_NONE;
        }
        if (deadSpiValue >= 0) {
            memset(in, deadSpiValue, length);
            return RADIOLIB_ERR_NONE;
        }
        memset(in, 0, length);
        const bool isWrite = out[0] & 0x80;
        uint8_t address = out[0] & 0x7F;
        for (size_t i = 1; i < length; ++i) {
            if (isWrite) {
                writeRegister(address, out[i]);
            } else {
                in[i] = readRegister(address);
            }
            if (address != 0) ++address;  // the FIFO address does not increment
        }
        if (isWrite && onWrite) onWrite(*this, out[0] & 0x7F);
        return RADIOLIB_ERR_NONE;
    }

private:
    static constexpr size_t kFifoSize = 66;

    void resetChip() {
        memset(registers_, 0, sizeof(registers_));
        registers_[0x01] = 0x04;
        registers_[0x03] = 0x1A;
        registers_[0x04] = 0x0B;
        registers_[0x06] = 0x52;
        registers_[0x07] = 0xE4;
        registers_[0x08] = 0xC0;
        registers_[0x10] = 0x24;
        registers_[0x11] = 0x9F;  // PA0 at full power
        registers_[0x12] = 0x09;
        registers_[0x13] = 0x1A;
        registers_[0x2D] = 0x03;
        registers_[0x2E] = 0x98;
        registers_[0x37] = 0x10;
        registers_[0x38] = 0x40;
        registers_[0x3C] = 0x8F;
        registers_[0x3D] = 0x02;
        registers_[0x5A] = 0x55;
        registers_[0x5C] = 0x70;
        fifo_.clear();
        overrun_ = false;
        intermediate_ = false;
        ignoresStandby = false;
        setTransmitting(false);
    }

    uint8_t readRegister(uint8_t address) {
        const auto stuck = stuckRegisters.find(address);
        if (stuck != stuckRegisters.end()) return stuck->second;
        if (address == 0x00) {
            if (fifo_.empty()) return 0;
            const uint8_t value = fifo_.front();
            fifo_.pop_front();
            return value;
        }
        if (address == 0x27) {
            return (nowNs_ >= modeReadyAtNs_ ? 0x80 : 0) | (transmitting_ ? 0x30 : 0) | (intermediate_ ? 0x02 : 0);
        }
        if (address == 0x28) {
            const size_t threshold = registers_[0x3C] & 0x7F;
            return (fifo_.size() >= kFifoSize ? 0x80 : 0) | (fifo_.empty() ? 0 : 0x40) |
                   (fifo_.size() > threshold ? 0x20 : 0) | (overrun_ ? 0x10 : 0);
        }
        return registers_[address];
    }

    void writeRegister(uint8_t address, uint8_t value) {
        if (address == 0x00) {
            if (fifo_.size() >= kFifoSize) {
                overrun_ = true;
                return;
            }
            fifo_.push_back(value);
            if (transmitting_ && !shifting_) loadShiftRegister();
            return;
        }
        if (address == 0x28) {
            if (value & 0x10) {
                fifo_.clear();
                overrun_ = false;
            }
            return;
        }
        registers_[address] = value;
        if (address == 0x3B && value == 0) intermediate_ = false;
        if (address == 0x01 || address == 0x3B) {
            const bool transmit = (registers_[0x01] & 0x1C) == 0x0C && !intermediate_;
            if (transmit || !ignoresStandby) setTransmitting(transmit);
        }
    }

    void setTransmitting(bool on) {
        if (on == transmitting_) return;
        modeReadyAtNs_ = nowNs_ + 1500000;  // longer than real, to exercise the wait
        transmitting_ = on;
        shifting_ = false;
        if (on) {
            ++transmissions;
            loadShiftRegister();
        }
    }

    void loadShiftRegister() {
        if (fifo_.empty()) return;
        shiftRegister_ = fifo_.front();
        fifo_.pop_front();
        shifting_ = true;
        const uint32_t divider = (registers_[0x03] << 8) | registers_[0x04];
        remainingNs_ = 8ULL * divider * 1000 / 32;
        // Falling edge of FifoNotEmpty: the byte being shifted out is lost.
        const uint8_t autoModes = registers_[0x3B];
        if (fifo_.empty() && autoModesWork && !ignoresStandby && (autoModes >> 5) == 0b111 &&
            (autoModes & 0x1C) != 0 && (autoModes & 0x03) == 0b01) {
            intermediate_ = true;
            setTransmitting(false);
        }
    }

    uint64_t nowNs_;
    uint64_t clockStartNs_ = 0;
    uint64_t awakeAtNs_ = 0;
    uint64_t modeReadyAtNs_ = 0;
    uint8_t registers_[0x80];
    std::deque<uint8_t> fifo_;
    bool overrun_ = false;
    bool transmitting_ = false;
    bool intermediate_ = false;
    bool shifting_ = false;
    uint8_t shiftRegister_ = 0;
    uint64_t remainingNs_ = 0;
};
