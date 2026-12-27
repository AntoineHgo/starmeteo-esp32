// SPDX-License-Identifier: GPL-3.0-only
#include "weather_api.h"

#include <ArduinoJson.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

using starmeteo::Date;
using starmeteo::HourlySample;

namespace {

constexpr int kWind = 1;
constexpr int kThunderstorm = 3;
constexpr int kOrange = 3;

// Reads "AAAA-MM-JJThh:mm", and returns what follows it or nullptr.
const char* parseDateTime(const char* text, Date& date, int& hour, int& minute) {
    int length = 0;
    if (!text || std::sscanf(text, "%4d-%2d-%2dT%2d:%2d%n", &date.year, &date.month, &date.day, &hour,
                             &minute, &length) != 5 || length != 16) {
        return nullptr;
    }
    return starmeteo::isValid(starmeteo::DateTime{date, hour, minute}) ? text + length : nullptr;
}

// Both forms that Météo-France documents: "...:ssZ" and "...:ss+00:00".
bool parseUtc(const char* text, time_t& time) {
    Date date{};
    int hour = 0, minute = 0;
    const char* rest = parseDateTime(text, date, hour, minute);
    if (!rest || std::strlen(rest) < 4) return false;
    if (std::strcmp(rest + 3, "Z") != 0 && std::strcmp(rest + 3, "+00:00") != 0) return false;
    time = static_cast<time_t>(starmeteo::dayNumber(date)) * 86400 + hour * 3600 + minute * 60 +
           std::atoi(rest + 1);
    return true;
}

// Numbers come as strings in some versions of the document. as<int>() converts both.
int toInt(JsonVariantConst value) { return value.as<int>(); }

float toFloat(JsonVariantConst value) { return value.is<float>() ? value.as<float>() : NAN; }

// Passes the bytes on to ArduinoJson, and checks on the way that the document is complete.
class DocumentReader {
public:
    explicit DocumentReader(const std::function<int()>& readByte) : readByte_(readByte) {}

    int read() {
        const int c = readByte_();
        if (c < 0) return -1;
        if (inString_) {
            if (escaped_) {
                escaped_ = false;
            } else if (c == '\\') {
                escaped_ = true;
            } else if (c == '"') {
                inString_ = false;
            }
        } else if (c == '"') {
            inString_ = true;
        } else if (c == '{' || c == '[') {
            started_ = true;
            ++depth_;
        } else if (c == '}' || c == ']') {
            --depth_;
        }
        return c;
    }
    size_t readBytes(char* buffer, size_t length) {
        size_t count = 0;
        for (int c; count < length && (c = read()) >= 0;) buffer[count++] = static_cast<char>(c);
        return count;
    }

    // Skips everything up to the start of the array called `quotedName`. False at the end.
    bool findArray(const char* quotedName) {
        const size_t length = std::strlen(quotedName);
        size_t matched = 0;
        for (int c; (c = read()) >= 0;) {
            matched = c == quotedName[matched] ? matched + 1 : (c == '"' ? 1 : 0);
            if (matched < length) continue;
            matched = 0;
            if (nextCharacter() == ':' && nextCharacter() == '[') return true;
        }
        return false;
    }
    int nextCharacter() {
        int c;
        do {
            c = read();
        } while (c == ' ' || c == '\t' || c == '\r' || c == '\n');
        return c;
    }
    bool isComplete() const { return started_ && depth_ == 0 && !inString_; }

private:
    const std::function<int()>& readByte_;
    int depth_ = 0;
    bool started_ = false, inString_ = false, escaped_ = false;
};

void addAlerts(JsonObjectConst domain, time_t now, std::vector<AlertPeriod>& alerts) {
    for (JsonObjectConst phenomenon : domain["phenomenon_items"].as<JsonArrayConst>()) {
        const int id = toInt(phenomenon["phenomenon_id"]);
        if (id != kWind && id != kThunderstorm) continue;
        if (toInt(phenomenon["phenomenon_max_color_id"]) < kOrange) continue;
        bool timed = false;
        for (JsonObjectConst item : phenomenon["timelaps_items"].as<JsonArrayConst>()) {
            AlertPeriod period{};
            if (!parseUtc(item["begin_time"], period.begin) || !parseUtc(item["end_time"], period.end)) {
                continue;
            }
            timed = true;
            if (toInt(item["color_id"]) >= kOrange) alerts.push_back(period);
        }
        if (!timed) alerts.push_back({now, now + 86400});
    }
}

}  // namespace

const char* toString(ParseStatus status) {
    switch (status) {
        case ParseStatus::Ok: return "ok";
        case ParseStatus::BadJson: return "incomplete or invalid JSON";
        case ParseStatus::BadContent: return "unexpected content";
    }
    return "unknown";
}

ParseStatus parseForecast(const char* json, size_t length, std::vector<HourlySample>& samples) {
    samples.clear();
    JsonDocument document;
    if (deserializeJson(document, json, length)) return ParseStatus::BadJson;
    const char* timezone = document["timezone"];
    if (!timezone || std::strcmp(timezone, "Europe/Paris") != 0) return ParseStatus::BadContent;

    const JsonObjectConst hourly = document["hourly"];
    const JsonArrayConst times = hourly["time"];
    const JsonArrayConst temperatures = hourly["temperature_2m"];
    const JsonArrayConst rain = hourly["precipitation_probability"];
    const JsonArrayConst codes = hourly["weather_code"];
    const size_t count = times.size();
    if (count == 0 || temperatures.size() != count || rain.size() != count || codes.size() != count) {
        return ParseStatus::BadContent;
    }

    std::vector<HourlySample> result;
    result.reserve(count);
    // Iterators, because indexing an ArduinoJson array walks it from the start every time.
    auto temperature = temperatures.begin();
    auto probability = rain.begin();
    auto code = codes.begin();
    for (JsonVariantConst time : times) {
        HourlySample sample;
        int minute = 0;
        const char* rest = parseDateTime(time, sample.date, sample.hour, minute);
        if (!rest || *rest != '\0' || minute != 0) return ParseStatus::BadContent;
        sample.temperature = toFloat(*temperature);
        sample.rainProbability = toFloat(*probability);
        if ((*code).is<int>()) sample.weatherCode = (*code).as<int>();
        result.push_back(sample);
        ++temperature;
        ++probability;
        ++code;
    }
    samples = std::move(result);
    return ParseStatus::Ok;
}

ParseStatus parseAlerts(const std::function<int()>& readByte, int department, time_t now,
                        std::vector<AlertPeriod>& alerts) {
    alerts.clear();
    char wanted[4];
    std::snprintf(wanted, sizeof(wanted), "%02d", department % 100);

    JsonDocument filter;
    filter["domain_id"] = true;
    const JsonObject phenomenon = filter["phenomenon_items"].add<JsonObject>();
    phenomenon["phenomenon_id"] = true;
    phenomenon["phenomenon_max_color_id"] = true;
    phenomenon["timelaps_items"] = true;

    DocumentReader reader(readByte);
    std::vector<AlertPeriod> result;
    bool found = false;
    // One array per period (today, tomorrow). Its elements are read one at a time to save memory.
    while (reader.findArray("\"domain_ids\"")) {
        int separator;
        do {
            JsonDocument domain;
            if (deserializeJson(domain, reader, DeserializationOption::Filter(filter))) {
                return ParseStatus::BadJson;
            }
            const char* id = domain["domain_id"];
            if (id && std::strcmp(id, wanted) == 0) {
                found = true;
                addAlerts(domain.as<JsonObjectConst>(), now, result);
            }
            separator = reader.nextCharacter();
        } while (separator == ',');
        if (separator != ']') return ParseStatus::BadJson;
    }
    if (!reader.isComplete()) return ParseStatus::BadJson;
    if (!found) return ParseStatus::BadContent;
    alerts = std::move(result);
    return ParseStatus::Ok;
}
