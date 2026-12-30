// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>

enum class ButtonEvent : uint8_t { None, ShortPress, LongPress };

// Tells short presses, reported on release, from long ones, reported while still held. A button held
// since boot, or stuck, does nothing until it is released. Times are in milliseconds since boot.
class Button {
public:
    static constexpr uint64_t kStableMs = 30;
    static constexpr uint64_t kLongMs = 5000;

    ButtonEvent update(bool pressed, uint64_t nowMs) {
        if (pressed != lastReading_) {
            lastReading_ = pressed;
            changedAtMs_ = nowMs;
        }
        if (pressed != stable_ && nowMs - changedAtMs_ >= kStableMs) {
            stable_ = pressed;
            if (pressed) {
                pressedAtMs_ = nowMs;
                waiting_ = true;
            } else if (waiting_) {
                waiting_ = false;
                return ButtonEvent::ShortPress;
            }
        }
        if (waiting_ && nowMs - pressedAtMs_ >= kLongMs) {
            waiting_ = false;
            return ButtonEvent::LongPress;
        }
        return ButtonEvent::None;
    }

    // Forgets a press in progress, for example after the caller was busy for a while.
    void ignoreUntilReleased() {
        waiting_ = false;
        lastReading_ = stable_ = true;
    }

private:
    bool lastReading_ = true;
    bool stable_ = true;
    bool waiting_ = false;
    uint64_t changedAtMs_ = 0;
    uint64_t pressedAtMs_ = 0;
};
