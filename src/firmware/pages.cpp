// SPDX-License-Identifier: GPL-3.0-only
#include "pages.h"

#include <Arduino.h>
#include <WiFi.h>

#include "schedule.h"
#include "state.h"

namespace {

std::string escaped(const std::string& text) {
    std::string html;
    for (const char c : text) {
        switch (c) {
            case '&': html += "&amp;"; break;
            case '<': html += "&lt;"; break;
            case '>': html += "&gt;"; break;
            case '"': html += "&quot;"; break;
            case '\'': html += "&#39;"; break;
            default: html += c;
        }
    }
    return html;
}

std::string page(const std::string& head, const std::string& body) {
    return "<!DOCTYPE html><html lang=\"fr\"><head><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
           "<title>Relais Star Météo</title>" + head +
           "<style>:root{color-scheme:light dark}body{font:16px/1.5 system-ui,sans-serif;max-width:40rem;"
           "margin:1.5rem auto;padding:0 1rem}h1{font-size:1.4rem}h2{font-size:1.1rem;margin-top:1.8rem}"
           "table{border-collapse:collapse;width:100%}th,td{text-align:left;padding:.3rem .8rem .3rem 0;"
           "border-bottom:1px solid #8886;vertical-align:top}label{display:block;margin-top:1rem}"
           "input:not([type=checkbox]),textarea{box-sizing:border-box;width:100%;font:inherit;padding:.5rem}"
           "button{font:inherit;margin-top:1.5rem;padding:.6rem 1.2rem}small{opacity:.75}"
           ".m{border-left:4px solid #c60;padding:.5rem .8rem}</style></head><body>"
           "<h1>Relais Star Météo</h1>" + body + "</body></html>";
}

std::string row(const char* name, const std::string& value) {
    return std::string("<tr><th>") + name + "</th><td>" + escaped(value) + "</td></tr>";
}

std::string number(double value, int decimals) {
    char text[24];
    std::snprintf(text, sizeof(text), "%.*f", decimals, value);
    return text;
}

std::string duration(uint64_t seconds) {
    char text[40];
    std::snprintf(text, sizeof(text), "%u j %02u h %02u min", static_cast<unsigned>(seconds / 86400),
                  static_cast<unsigned>(seconds / 3600 % 24), static_cast<unsigned>(seconds / 60 % 60));
    return text;
}

std::string forecastTable(const WeatherData& weather, time_t now) {
    std::tm local{};
    localtime_r(&now, &local);
    starmeteo::Forecast forecast;
    const starmeteo::Status status = starmeteo::buildForecast(
        weather.samples.data(), weather.samples.size(),
        {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday}, forecast);
    if (status != starmeteo::Status::Ok) return "<p>Pas de prévisions.</p>";
    std::string html = "<table><tr><th>Jour</th><th>Mini</th><th>Maxi</th><th>Niveau de pluie</th></tr>";
    static constexpr const char* kDays[] = {"dimanche", "lundi", "mardi", "mercredi",
                                            "jeudi", "vendredi", "samedi"};
    for (int d = 0; d < 4; ++d) {
        const starmeteo::DayForecast& day = forecast.days[d];
        html += std::string("<tr><td>") + kDays[(local.tm_wday + d) % 7] + "</td><td>" +
                std::to_string(day.tempMin) + " °C</td><td>" + std::to_string(day.tempMax) +
                " °C</td><td>" + std::to_string(day.rainLevel) + " / 14</td></tr>";
    }
    return html + "</table>";
}

}  // namespace

std::string statusPage(const Settings& settings) {
    const time_t now = time(nullptr);
    const WeatherData weather = state.weather();
    const bool clockSet = isClockSet(now);

    std::string alert = "pas de clé Météo-France";
    if (!settings.alertKey.empty()) {
        alert = weather.alertsAt == 0 ? "pas encore reçue" : "reçue le " + formatTime(weather.alertsAt);
        if (weather.alertsAt != 0 && now - weather.alertsAt > kOldDataSeconds) alert += " (trop ancienne)";
        if (alertBetween(weather.alerts, now, now + 6 * 3600)) {
            alert += ", alerte vent ou orages dans les 6 heures";
        }
    }
    std::string body = "<p class=\"m\">Essai à blanc : les amplificateurs sont coupés, rien n'est émis.</p>"
                       "<table>";
    body += row("Heure", clockSet ? formatTime(now) : "pas encore reçue");
    body += row("Prochain envoi", clockSet ? formatTime(TransmitSchedule::next(now)) : "--");
    body += row("Prévisions reçues", formatTime(weather.samplesAt));
    body += row("Vigilance", alert);
    body += row("Département", std::to_string(settings.department));
    body += row("Radio", state.radioFailed ? "en erreur" : "ok");
    body += row("Wi-Fi", std::to_string(WiFi.RSSI()) + " dBm");
    body += row("Allumé depuis", duration(esp_timer_get_time() / 1000000));
    body += row("Mémoire libre", std::to_string(ESP.getFreeHeap() / 1024) + " Ko, minimum " +
                                     std::to_string(ESP.getMinFreeHeap() / 1024) + " Ko");
    body += "</table><h2>Prévisions</h2>";
    body += clockSet ? forecastTable(weather, now) : "<p>Pas de prévisions.</p>";
    body += "<p><small>Données météo : Open-Meteo.com</small></p><h2>Journal</h2><table>";
    const std::deque<Event> events = state.events();
    for (auto event = events.rbegin(); event != events.rend(); ++event) {
        body += "<tr><td>" + formatTime(event->at) + "</td><td>" + escaped(event->text) + "</td></tr>";
    }
    body += "</table><p><small>Pour changer les réglages, appuyer 5 secondes sur BOOT.</small></p>";
    return page("<meta http-equiv=\"refresh\" content=\"60\">", body);
}

std::string setupPage(const Settings& s, const std::vector<std::string>& networks,
                      const char* message) {
    const bool configured = isValid(s);
    std::string body;
    if (message) body += "<p class=\"m\">" + escaped(message) + "</p>";
    body += "<form method=\"post\" action=\"/save\">"
            "<label>Réseau Wi-Fi (2,4 GHz)<input name=\"ssid\" list=\"networks\" required maxlength=\"32\" "
            "autocapitalize=\"off\" value=\"" + escaped(s.ssid) + "\"></label><datalist id=\"networks\">";
    for (const std::string& network : networks) body += "<option value=\"" + escaped(network) + "\">";
    body += "</datalist><label>Mot de passe Wi-Fi<input name=\"password\" type=\"password\" maxlength=\"63\">";
    if (configured) body += "<small>Laisser vide pour garder l'actuel.</small>";
    body += "</label><label>Latitude<input name=\"latitude\" required placeholder=\"48,85\" value=\"" +
            (configured ? number(s.latitude, 2) : "") +
            "\"></label><label>Longitude<input name=\"longitude\" required placeholder=\"2,35\" value=\"" +
            (configured ? number(s.longitude, 2) : "") +
            "\"><small>Arrondies à environ 1 km.</small></label>"
            "<label>Département<input name=\"department\" required inputmode=\"numeric\" value=\"" +
            (configured ? std::to_string(s.department) : "") +
            "\"></label><label>Clé Météo-France Vigilance (facultative)"
            "<textarea name=\"alertKey\" rows=\"3\" autocapitalize=\"off\" spellcheck=\"false\"></textarea>";
    if (!s.alertKey.empty()) {
        body += "<small>Laisser vide pour garder l'actuelle.</small></label>"
                "<label><input type=\"checkbox\" name=\"removeAlertKey\" value=\"1\"> Supprimer la clé";
    }
    body += "</label><button>Enregistrer et redémarrer</button></form>";
    return page("", body);
}

std::string messagePage(const char* message) { return page("", "<p>" + escaped(message) + "</p>"); }
