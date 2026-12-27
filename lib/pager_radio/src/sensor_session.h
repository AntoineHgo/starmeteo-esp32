// SPDX-License-Identifier: GPL-3.0-only
// Decides when the simulated outdoor sensor may send. A session is started by hand, ends by itself,
// and there are only a few of them in total. See specs/regulatory.md.
#pragma once

#include <cstdint>
#include <optional>

#include "one_shot.h"
#include "pager_radio.h"

// Times are in milliseconds since boot, on 64 bits so that they never wrap around.
class SensorSession {
public:
    static constexpr uint32_t kMaxSessions = 3;  // approved on 2026-12-27, ask before raising it
    static constexpr uint64_t kSessionMs = 20 * 60 * 1000;
    // Every other packet is on the centre channel, so that one sends every 4 s, like a real sensor.
    static constexpr uint64_t kSlotMs = 2000;

    // Counts the sessions on air. Keep it in flash.
    explicit SensorSession(AttemptLog& log) : log_(log) {}

    uint32_t sessions() const { return log_.total(); }

    // Returns false, and stops, if no session is left. A session on air is counted here: save the
    // log before sending anything. The first packet is due one slot later.
    bool start(Output output, uint64_t nowMs) {
        stop();
        if (output == Output::OnAir) {
            if (sessions() >= kMaxSessions) return false;
            log_.add();
        }
        output_ = output;
        startedAtMs_ = nowMs;
        lastSlot_ = 0;
        return true;
    }

    void stop() { output_.reset(); }

    bool isRunning(uint64_t nowMs) const {
        return output_.has_value() && nowMs - startedAtMs_ < kSessionMs;
    }

    struct Packet {
        SensorChannel channel;
        Output output;
    };

    // Returns each packet once, when it is due. Those that were missed are skipped, so that the rhythm
    // of each channel never changes.
    std::optional<Packet> due(uint64_t nowMs) {
        if (!isRunning(nowMs)) {
            stop();
            return std::nullopt;
        }
        const uint64_t slot = (nowMs - startedAtMs_) / kSlotMs;
        if (slot == lastSlot_) return std::nullopt;
        lastSlot_ = slot;
        // Too late in the slot: the next packet would come too soon after this one.
        if ((nowMs - startedAtMs_) % kSlotMs > kMaxLateMs) return std::nullopt;
        SensorChannel channel = SensorChannel::Centre;
        if (slot % 4 == 2) channel = SensorChannel::Low;
        if (slot % 4 == 0) channel = SensorChannel::High;
        return Packet{channel, *output_};
    }

private:
    static constexpr uint64_t kMaxLateMs = 50;

    AttemptLog& log_;
    std::optional<Output> output_;
    uint64_t startedAtMs_ = 0;
    uint64_t lastSlot_ = 0;
};
