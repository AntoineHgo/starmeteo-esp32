// SPDX-License-Identifier: GPL-3.0-only
// Guards the tests on air: a sequence goes out only if it was armed shortly before, once per
// arming, and only a few times in total. See specs/validation.md, step 5.
#pragma once

#include <cstdint>
#include <optional>

#include "pager_radio.h"

// Counts what was sent on air. Keep it in flash: it must survive a power cut. An invalid log counts as
// zero, so replace one that could not be read back with usedUp().
struct AttemptLog {
    uint32_t count;
    uint32_t check;

    static AttemptLog usedUp() { return {UINT32_MAX, checkOf(UINT32_MAX)}; }
    bool isValid() const { return check == checkOf(count); }
    uint32_t total() const { return isValid() ? count : 0; }
    void add() {
        count = total() + 1;
        check = checkOf(count);
    }

private:
    static uint32_t checkOf(uint32_t count) { return ~count ^ 0x53544D54; }
};

// Times are in milliseconds since boot, on 64 bits so that they never wrap around.
class OneShot {
public:
    static constexpr uint32_t kMaxAttempts = 4;  // approved on 2026-12-27, ask before raising it
    static constexpr uint64_t kArmedMs = 10 * 60 * 1000;

    explicit OneShot(AttemptLog& log) : log_(log) {}

    // On-air sequences so far, including the ones that failed.
    uint32_t attempts() const { return log_.total(); }

    // Returns false, and disarms, if no attempt is left.
    bool arm(Output output, uint64_t nowMs) {
        disarm();
        if (output == Output::OnAir && attempts() >= kMaxAttempts) return false;
        output_ = output;
        armedAtMs_ = nowMs;
        return true;
    }

    void disarm() { output_.reset(); }

    bool isArmed(uint64_t nowMs) const {
        return output_.has_value() && nowMs - armedAtMs_ < kArmedMs;
    }

    // Returns what the armed sequence may use, and disarms. An attempt on air is counted here,
    // before anything is sent. Save the log before sending, in case the board crashes.
    std::optional<Output> fire(uint64_t nowMs) {
        if (!isArmed(nowMs)) {
            disarm();
            return std::nullopt;
        }
        const Output output = *output_;
        disarm();
        if (output == Output::OnAir) log_.add();
        return output;
    }

private:
    AttemptLog& log_;
    std::optional<Output> output_;
    uint64_t armedAtMs_ = 0;
};

// Reports each press of a push button once. A button held down since boot, or stuck, does nothing
// until it is released.
class ButtonPress {
public:
    static constexpr uint64_t kStableMs = 30;

    bool update(bool pressed, uint64_t nowMs) {
        if (pressed != lastReading_) {
            lastReading_ = pressed;
            changedAtMs_ = nowMs;
        }
        if (pressed == stable_ || nowMs - changedAtMs_ < kStableMs) return false;
        stable_ = pressed;
        return pressed;
    }

private:
    bool lastReading_ = true;
    bool stable_ = true;
    uint64_t changedAtMs_ = 0;
};
