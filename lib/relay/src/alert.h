// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <ctime>
#include <vector>

// When an orange or red wind or thunderstorm warning applies.
struct AlertPeriod {
    time_t begin;
    time_t end;
};

// Whether a warning applies at any time in [from, to).
inline bool alertBetween(const std::vector<AlertPeriod>& periods, time_t from, time_t to) {
    for (const AlertPeriod& period : periods) {
        if (period.begin < to && period.end > from) return true;
    }
    return false;
}
