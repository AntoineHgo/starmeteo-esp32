// SPDX-License-Identifier: GPL-3.0-only
#include "settings.h"

#include <cmath>
#include <cstdlib>

namespace {

constexpr size_t kMaxKeyLength = 3500;  // a string in flash holds 4000 bytes

std::string trimmed(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

// Digits with an optional sign and decimal part, "43.60" or "43,60".
bool parseNumber(const std::string& typed, double& value) {
    std::string text = trimmed(typed);
    size_t digits = 0, separators = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == ',') text[i] = '.';
        if (text[i] >= '0' && text[i] <= '9') {
            ++digits;
        } else if (text[i] == '.') {
            ++separators;
        } else if (!(i == 0 && text[i] == '-')) {
            return false;
        }
    }
    if (digits == 0 || digits > 12 || separators > 1) return false;
    value = std::strtod(text.c_str(), nullptr);
    return true;
}

// Also refuses swapped coordinates.
bool isInFrance(double latitude, double longitude) {
    return latitude >= 41 && latitude <= 51.5 && longitude >= -5.5 && longitude <= 10;
}

bool isPrintable(const std::string& text) {
    for (const char c : text) {
        if (c <= ' ' || c > '~') return false;
    }
    return true;
}

const char* problemWith(const Settings& s) {
    if (s.ssid.empty() || s.ssid.size() > 32) return "Nom du Wi-Fi manquant ou trop long";
    if (!s.password.empty() && (s.password.size() < 8 || s.password.size() > 63)) {
        return "Le mot de passe Wi-Fi doit avoir de 8 à 63 caractères";
    }
    if (!isInFrance(s.latitude, s.longitude)) return "Position hors de France métropolitaine";
    if (s.department < 1 || s.department > 95) return "Département invalide (1 à 95)";
    if (s.alertKey.size() > kMaxKeyLength || !isPrintable(s.alertKey)) {
        return "Clé Météo-France invalide";
    }
    return nullptr;
}

}  // namespace

const char* parseSettings(const SettingsForm& form, Settings& settings) {
    Settings s;
    double department = 0;
    s.ssid = form.ssid;  // spaces may be part of the name or of the password
    s.password = form.password;
    if (s.password.empty() && s.ssid == settings.ssid) s.password = settings.password;
    s.alertKey = trimmed(form.alertKey);
    if (form.removeAlertKey) {
        s.alertKey.clear();
    } else if (s.alertKey.empty()) {
        s.alertKey = settings.alertKey;
    }
    if (!parseNumber(form.latitude, s.latitude)) return "Latitude invalide";
    if (!parseNumber(form.longitude, s.longitude)) return "Longitude invalide";
    if (!parseNumber(form.department, department) || department != std::floor(department) ||
        std::fabs(department) > 1000) {
        return "Département invalide (1 à 95)";
    }
    s.department = static_cast<int>(department);
    if (const char* problem = problemWith(s)) return problem;
    // About 1 km. The forecast needs no more, and the exact position stays private.
    s.latitude = std::round(s.latitude * 100) / 100;
    s.longitude = std::round(s.longitude * 100) / 100;
    settings = s;
    return nullptr;
}

bool isValid(const Settings& settings) { return problemWith(settings) == nullptr; }
