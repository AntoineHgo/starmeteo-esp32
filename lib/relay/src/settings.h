// SPDX-License-Identifier: GPL-3.0-only
// What the user types on the setup page.
#pragma once

#include <string>

struct Settings {
    std::string ssid;
    std::string password;  // empty for an open network
    double latitude = 0;
    double longitude = 0;
    int department = 0;
    std::string alertKey;  // empty: no storm alerts
};

// The fields as typed.
struct SettingsForm {
    std::string ssid, password, latitude, longitude, department, alertKey;
    bool removeAlertKey = false;
};

// Returns nullptr and updates `settings`, or returns what is wrong, in French, and leaves it unchanged.
// The page never shows the secrets, so an empty field keeps the current one: the key, and the password
// if the network is the same.
const char* parseSettings(const SettingsForm& form, Settings& settings);

// Whether settings read from flash are usable.
bool isValid(const Settings& settings);
