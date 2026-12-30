// SPDX-License-Identifier: GPL-3.0-only
#include "network.h"

#include <Arduino.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_random.h>

#include <algorithm>
#include <vector>

#include "downloads.h"
#include "pages.h"
#include "schedule.h"
#include "state.h"
#include "storage.h"

namespace {

constexpr char kHostname[] = "starmeteo";
constexpr char kSetupNetwork[] = "StarMeteo";
constexpr uint32_t kSetupMs = 10 * 60 * 1000;
constexpr uint32_t kReconnectMs = 60 * 1000;
constexpr uint32_t kStackBytes = 16 * 1024;

WebServer server(80);
DNSServer dns;
Settings settings;
bool configured = false;
std::vector<std::string> networks;
uint32_t setupStartedMs = 0;
uint32_t connectStartedMs = 0;

void sendPage(int status, const std::string& html) {
    server.sendHeader("Cache-Control", "no-store");
    server.send(status, "text/html; charset=utf-8", html.c_str());
}

void connectToWifi() {
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(kHostname);
    WiFi.begin(settings.ssid.c_str(), settings.password.empty() ? nullptr : settings.password.c_str());
    connectStartedMs = millis();
}

void openSetup() {
    MDNS.end();
    if (WiFi.getMode() != WIFI_OFF) WiFi.disconnect(true);
    WiFi.mode(WIFI_STA);
    networks.clear();
    const int count = WiFi.scanNetworks();
    for (int i = 0; i < count; ++i) {
        const std::string name = WiFi.SSID(i).c_str();
        if (!name.empty() && std::find(networks.begin(), networks.end(), name) == networks.end()) {
            networks.push_back(name);
        }
    }
    WiFi.scanDelete();
    WiFi.mode(WIFI_AP);
    const std::string password = storage::setupPassword();
    // One client at a time is enough.
    if (!WiFi.softAP(kSetupNetwork, password.c_str(), 1, 0, 1)) {
        state.log("Réglages : impossible d'ouvrir le réseau Wi-Fi");
        if (configured) connectToWifi();
        return;
    }
    dns.start(53, "*", WiFi.softAPIP());
    setupStartedMs = millis();
    state.inSetup = true;
    state.log("Réglages : réseau « %s » ouvert pendant 10 minutes", kSetupNetwork);
    // Only on the serial console, not in the log.
    Serial.printf("Wi-Fi password: %s, then open http://%s\n", password.c_str(),
                  WiFi.softAPIP().toString().c_str());
}

void closeSetup() {
    dns.stop();
    WiFi.softAPdisconnect(true);
    state.inSetup = false;
    state.log("Réglages : réseau fermé");
    if (configured) connectToWifi();
}

void handleRoot() {
    if (state.inSetup) {
        sendPage(200, setupPage(settings, networks, nullptr));
    } else {
        sendPage(200, statusPage(settings));
    }
}

void handleSave() {
    if (!state.inSetup) {
        sendPage(403, messagePage("Appuyer 5 secondes sur BOOT pour changer les réglages."));
        return;
    }
    const auto field = [](const char* name) { return std::string(server.arg(name).c_str()); };
    SettingsForm form;
    form.ssid = field("ssid");
    form.password = field("password");
    form.latitude = field("latitude");
    form.longitude = field("longitude");
    form.department = field("department");
    form.alertKey = field("alertKey");
    form.removeAlertKey = server.hasArg("removeAlertKey");
    Settings updated = settings;
    if (const char* problem = parseSettings(form, updated)) {
        sendPage(400, setupPage(settings, networks, problem));
        return;
    }
    if (!storage::saveSettings(updated)) {
        sendPage(500, setupPage(settings, networks, "Les réglages n'ont pas pu être enregistrés."));
        return;
    }
    settings = updated;
    configured = true;
    state.log("Réglages enregistrés");
    sendPage(200, messagePage("Réglages enregistrés. Le relais redémarre et se connecte à votre Wi-Fi. "
                              "Sa page sera à l'adresse http://starmeteo.local"));
    delay(500);  // so that the page arrives before the network closes
    state.restartRequested = true;
}

void handleOther() {
    if (state.inSetup) {
        // Phones look for a known page. Sending them here makes the setup page open by itself.
        server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/");
        server.send(302, "text/plain", "");
    } else {
        sendPage(404, messagePage("Page inconnue."));
    }
}

void updateConnection() {
    static bool retryLogged = false;
    const bool connected = WiFi.status() == WL_CONNECTED;
    if (connected != state.wifiConnected) {
        state.wifiConnected = connected;
        retryLogged = false;
        if (connected) {
            state.log("Wi-Fi connecté, http://%s ou http://%s.local",
                      WiFi.localIP().toString().c_str(), kHostname);
            MDNS.end();
            MDNS.begin(kHostname);
        } else {
            state.log("Wi-Fi perdu");
        }
        connectStartedMs = millis();
    }
    // The framework reconnects by itself in most cases, but not all.
    if (!connected && millis() - connectStartedMs > kReconnectMs) {
        // Once per outage, or it would push everything else out of the log.
        if (!retryLogged) state.log("Wi-Fi : pas de connexion, nouvel essai toutes les minutes");
        retryLogged = true;
        WiFi.disconnect();
        connectToWifi();
    }
}

void updateDownload(DownloadSchedule& schedule, bool asked, bool (*download)(const Settings&)) {
    if (!asked && !schedule.due(time(nullptr))) return;
    if (download(settings)) {
        schedule.succeeded(time(nullptr));
    } else {
        schedule.failed(time(nullptr));
    }
}

void runNetwork(void*) {
    const int minute = 10 + esp_random() % 40;
    DownloadSchedule forecast(minute), alerts(minute);
    bool clockLogged = false;
    if (configured) {
        connectToWifi();
    } else {
        openSetup();
    }
    server.on("/", HTTP_GET, handleRoot);
    server.on("/save", HTTP_POST, handleSave);
    server.onNotFound(handleOther);
    server.begin();

    while (true) {
        state.networkAliveMs = millis();
        server.handleClient();
        if (state.setupRequested.exchange(false) && !state.inSetup) {
            state.wifiConnected = false;
            openSetup();
        }
        if (state.inSetup) {
            dns.processNextRequest();
            if (millis() - setupStartedMs > kSetupMs) closeSetup();
        } else if (configured) {
            updateConnection();
            const time_t now = time(nullptr);
            if (!clockLogged && isClockSet(now)) {
                clockLogged = true;
                state.log("Horloge à l'heure");
            }
            const bool asked = state.downloadRequested.exchange(false) && isClockSet(now);
            if (state.wifiConnected) {
                updateDownload(forecast, asked, downloadForecast);
                if (!settings.alertKey.empty()) updateDownload(alerts, asked, downloadAlerts);
            }
        }
        delay(5);
    }
}

}  // namespace

void startNetwork() {
    configured = storage::loadSettings(settings);
    WiFi.persistent(false);  // the settings are already in flash
    WiFi.setAutoReconnect(true);
    configTzTime(kTimezone, "fr.pool.ntp.org", "pool.ntp.org", "time.cloudflare.com");
    state.networkAliveMs = millis();
    xTaskCreate(runNetwork, "network", kStackBytes, nullptr, 1, nullptr);
}
