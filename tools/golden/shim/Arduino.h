// SPDX-License-Identifier: GPL-3.0-only
// Just enough of Arduino to compile CelebWeather's encoder.cpp and pocsag.cpp on a host.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

using std::max;
using std::min;

struct SilentSerial {
    template <typename... Args> void printf(Args&&...) {}
    template <typename... Args> void print(Args&&...) {}
    template <typename... Args> void println(Args&&...) {}
};
inline SilentSerial Serial;

// Upstream reads the clock itself: time(NULL) returns this instead.
inline time_t fakeNow = 0;
#define time(arg) (fakeNow)
