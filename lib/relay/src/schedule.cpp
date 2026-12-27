// SPDX-License-Identifier: GPL-3.0-only
#include "schedule.h"

#include <algorithm>

namespace {

// Planned time on the local day of `now`, shifted by `days`.
time_t plannedTime(time_t now, int days, int hour) {
    std::tm local{};
    localtime_r(&now, &local);
    local.tm_mday += days;
    local.tm_hour = hour;
    local.tm_min = TransmitSchedule::kMinute;
    local.tm_sec = 0;
    local.tm_isdst = -1;
    return std::mktime(&local);
}

}  // namespace

time_t TransmitSchedule::previous(time_t now) {
    for (int days : {0, -1}) {
        for (size_t i = kHours.size(); i-- > 0;) {
            const time_t planned = plannedTime(now, days, kHours[i]);
            if (planned <= now) return planned;
        }
    }
    return 0;
}

time_t TransmitSchedule::next(time_t now) {
    for (int days : {0, 1}) {
        for (int hour : kHours) {
            const time_t planned = plannedTime(now, days, hour);
            if (planned > now) return planned;
        }
    }
    return 0;
}

std::optional<time_t> TransmitSchedule::due(time_t now, bool haveForecast) const {
    if (!isClockSet(now)) return std::nullopt;
    const time_t planned = previous(now);
    if (now - planned > kMaxLateSeconds || planned == lastSent_) return std::nullopt;
    // A clock that was corrected backwards must not cause a second transmission. If the saved time is
    // far in the future, that clock was simply wrong.
    constexpr time_t kDay = 86400;
    if (lastSent_ > planned && lastSent_ - planned < kDay) return std::nullopt;
    if (!haveForecast && now - planned < kForecastWaitSeconds) return std::nullopt;
    return planned;
}

bool TransmitSchedule::mayDownload(time_t now) {
    return next(now) - now > 180 && now - previous(now) > 120;
}

void DownloadSchedule::succeeded(time_t now) {
    failures_ = 0;
    succeeded_ = true;
    std::tm local{};
    localtime_r(&now, &local);
    // Time zones used here are whole hours away from UTC, so minutes are the same everywhere.
    int wait = minute_ - local.tm_min;
    if (wait <= 0) wait += 60;
    next_ = now + wait * 60 - local.tm_sec;
}

void DownloadSchedule::failed(time_t now) {
    constexpr int kDelays[] = {60, 5 * 60, 15 * 60};
    next_ = now + kDelays[std::min<size_t>(failures_, 2)];
    ++failures_;
}
