// SPDX-License-Identifier: GPL-3.0-only
#include "state.h"

#include <cstdarg>
#include <cstdio>

#include "schedule.h"

State state;

void State::log(const char* format, ...) {
    char text[200];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);

    const time_t now = time(nullptr);
    const time_t at = isClockSet(now) ? now : 0;
    Serial.printf("[%s] %s\n", formatTime(at).c_str(), text);
    const std::lock_guard<std::mutex> lock(mutex_);
    events_.push_back({at, text});
    if (events_.size() > kMaxEvents) events_.pop_front();
}

std::string formatTime(time_t time, const char* format) {
    if (!isClockSet(time)) return "--";
    char text[40];
    std::tm local{};
    localtime_r(&time, &local);
    std::strftime(text, sizeof(text), format, &local);
    return text;
}
