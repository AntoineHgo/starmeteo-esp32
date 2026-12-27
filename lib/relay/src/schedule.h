// SPDX-License-Identifier: GPL-3.0-only
// When to transmit, and when to download. The station listens for about four minutes at 00:00, 06:00,
// 12:00 and 18:00, see "Timing" in specs/protocol.md. Local time comes from the process timezone (TZ).
#pragma once

#include <array>
#include <cstdint>
#include <ctime>
#include <optional>

// Before this, the clock has not been set.
constexpr time_t kFirstValidTime = 1767225600;  // 2026-01-01
inline bool isClockSet(time_t now) { return now >= kFirstValidTime; }

class TransmitSchedule {
public:
    static constexpr std::array<int, 4> kHours{0, 6, 12, 18};
    // The station's clock can be up to 59 s behind ours, because it restarts its seconds at 0.
    static constexpr int kMinute = 1;
    // Later than this, the station may stop listening before the end.
    static constexpr time_t kMaxLateSeconds = 90;
    // How long to wait for a forecast that is still missing, for example just after a power cut.
    static constexpr time_t kForecastWaitSeconds = 60;

    // `lastSent` is the last value given to markSent(), kept in flash, or 0.
    explicit TransmitSchedule(time_t lastSent = 0) : lastSent_(lastSent) {}

    // The planned time of the transmission to make now, if there is one.
    std::optional<time_t> due(time_t now, bool haveForecast = true) const;

    // Call this, and save the value in flash, before transmitting: it must not happen twice.
    void markSent(time_t planned) { lastSent_ = planned; }

    // The first planned time after `now`.
    static time_t next(time_t now);

    // Keeps downloads away from transmissions.
    static bool mayDownload(time_t now);

private:
    static time_t previous(time_t now);

    time_t lastSent_;
};

// One download per hour, always at the same minute, and sooner after a failure. One per source.
class DownloadSchedule {
public:
    // Spread the minute at random between boards, so that they don't all call at once.
    explicit DownloadSchedule(int minute) : minute_(minute) {}

    // Until the first success, not even a transmission delays the download: it needs the data.
    bool due(time_t now) const {
        // The wait is never longer than an hour, unless the clock was corrected backwards.
        const bool waiting = now < next_ && next_ - now <= 3600;
        return isClockSet(now) && !waiting && (!succeeded_ || TransmitSchedule::mayDownload(now));
    }
    void succeeded(time_t now);
    void failed(time_t now);

private:
    int minute_;
    time_t next_ = 0;
    size_t failures_ = 0;
    bool succeeded_ = false;
};
