// SPDX-License-Identifier: GPL-3.0-only
#include "storage.h"

#include <Preferences.h>
#include <esp_random.h>

namespace storage {
namespace {

constexpr char kSettings[] = "settings";
constexpr char kRelay[] = "relay";
// Present while the settings are being written, so that a mix of old and new ones is never used.
constexpr char kIncomplete[] = "incomplete";

std::string readString(Preferences& preferences, const char* key) {
    if (!preferences.isKey(key)) return "";
    // Not the version that returns a String: it needs up to 4 KB of stack for the key.
    std::string value(preferences.getStringLength(key), '\0');
    const size_t length = preferences.getString(key, value.data(), value.size());
    value.resize(length > 0 ? length - 1 : 0);  // without the final zero
    return value;
}

// putString() returns 0 both for an error and for an empty string.
bool writeString(Preferences& preferences, const char* key, const std::string& value) {
    if (value.empty()) return !preferences.isKey(key) || preferences.remove(key);
    return preferences.putString(key, value.c_str()) == value.size();
}

}  // namespace

bool loadSettings(Settings& settings) {
    Preferences preferences;
    // Not read-only: that would fail, with an error message, before the first use.
    if (!preferences.begin(kSettings, false) || preferences.isKey(kIncomplete)) return false;
    Settings s;
    s.ssid = readString(preferences, "ssid");
    if (s.ssid.empty()) return false;  // nothing saved yet
    s.password = readString(preferences, "password");
    s.alertKey = readString(preferences, "alertKey");
    s.latitude = preferences.getDouble("latitude", 0);
    s.longitude = preferences.getDouble("longitude", 0);
    s.department = preferences.getInt("department", 0);
    if (!isValid(s)) return false;
    settings = s;
    return true;
}

bool saveSettings(const Settings& s) {
    Preferences preferences;
    return preferences.begin(kSettings, false) && preferences.putBool(kIncomplete, true) &&
           writeString(preferences, "ssid", s.ssid) &&
           writeString(preferences, "password", s.password) &&
           writeString(preferences, "alertKey", s.alertKey) &&
           preferences.putDouble("latitude", s.latitude) &&
           preferences.putDouble("longitude", s.longitude) &&
           preferences.putInt("department", s.department) && preferences.remove(kIncomplete);
}

std::string setupPassword() {
    Preferences preferences;
    preferences.begin(kRelay, false);
    std::string password = readString(preferences, "setupPassword");
    if (password.size() < 8) {
        // Without the characters that look alike.
        constexpr char kCharacters[] = "abcdefghijkmnpqrstuvwxyz23456789";
        password.clear();
        for (int i = 0; i < 10; ++i) {
            password += kCharacters[esp_random() % (sizeof(kCharacters) - 1)];
        }
        writeString(preferences, "setupPassword", password);
    }
    return password;
}

time_t loadLastSent() {
    Preferences preferences;
    if (!preferences.begin(kRelay, false)) return 0;
    return static_cast<time_t>(preferences.getLong64("lastSent", 0));
}

bool saveLastSent(time_t planned) {
    Preferences preferences;
    return preferences.begin(kRelay, false) &&
           preferences.putLong64("lastSent", planned) == sizeof(int64_t);
}

}  // namespace storage
