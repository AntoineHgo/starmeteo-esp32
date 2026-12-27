// SPDX-License-Identifier: GPL-3.0-only
#include "downloads.h"

#include <HTTPClient.h>
#include <NetworkClientSecure.h>

#include "state.h"
#include "weather_api.h"

// The certificate authorities that come with the framework.
extern const uint8_t kCaBundleStart[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t kCaBundleEnd[] asm("_binary_x509_crt_bundle_end");

namespace {

constexpr int kTimeoutMs = 10000;            // without receiving anything
constexpr uint32_t kMaxDownloadMs = 30000;   // for the whole answer
constexpr size_t kMaxForecastBytes = 20000;  // usually about 5 KB

// One HTTPS request, read byte by byte through a buffer.
class Download {
public:
    Download() {
        client_.setCACertBundle(kCaBundleStart, kCaBundleEnd - kCaBundleStart);
        client_.setHandshakeTimeout(kTimeoutMs / 1000);  // 2 minutes by default
        http_.setConnectTimeout(kTimeoutMs);
        http_.setTimeout(kTimeoutMs);
        http_.useHTTP10(true);  // so that the answer is not split into chunks
        http_.setReuse(false);
        const char* headers[] = {"Transfer-Encoding"};
        http_.collectHeaders(headers, 1);
    }
    ~Download() { http_.end(); }

    // Returns the HTTP status, or a negative HTTPClient error.
    int start(const char* url, const char* header = nullptr, const char* value = nullptr) {
        if (!http_.begin(client_, url)) return HTTPC_ERROR_CONNECTION_REFUSED;
        if (header) http_.addHeader(header, value);
        const int status = http_.GET();
        startedMs_ = millis();
        remaining_ = http_.getSize();
        // read() would take the chunk sizes for data.
        if (http_.header("Transfer-Encoding").length() > 0) return HTTPC_ERROR_ENCODING;
        return status;
    }

    // The next byte, or -1 at the end or after a timeout.
    int read() {
        if (position_ < available_) return buffer_[position_++];
        uint32_t lastDataMs = millis();
        while (remaining_ != 0 && millis() - lastDataMs < kTimeoutMs &&
               millis() - startedMs_ < kMaxDownloadMs) {
            const int count = client_.read(buffer_, sizeof(buffer_));
            if (count > 0) {
                if (remaining_ > 0) remaining_ -= std::min(count, remaining_);
                available_ = count;
                position_ = 1;
                return buffer_[0];
            }
            if (!client_.connected()) break;
            delay(5);
        }
        return -1;
    }
    // Whether the length announced by the server, if any, was received.
    bool isComplete() const { return remaining_ <= 0; }

    static std::string describe(int status) {
        if (status > 0) return "HTTP " + std::to_string(status);
        return HTTPClient::errorToString(status).c_str();
    }

private:
    NetworkClientSecure client_;
    HTTPClient http_;
    uint8_t buffer_[1024];
    int available_ = 0;
    int position_ = 0;
    int remaining_ = -1;  // -1 when the server does not say
    uint32_t startedMs_ = 0;
};

}  // namespace

bool downloadForecast(const Settings& settings) {
    char url[256];
    std::snprintf(url, sizeof(url),
                  "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f"
                  "&hourly=temperature_2m,precipitation_probability,weather_code"
                  "&timezone=Europe%%2FParis&forecast_days=7",
                  settings.latitude, settings.longitude);
    std::string json;
    {
        const auto download = std::make_unique<Download>();
        const int status = download->start(url);
        if (status != HTTP_CODE_OK) {
            state.log("Prévisions : échec, %s", Download::describe(status).c_str());
            return false;
        }
        for (int c; json.size() < kMaxForecastBytes && (c = download->read()) >= 0;) {
            json += static_cast<char>(c);
        }
        if (!download->isComplete()) {
            state.log("Prévisions : réponse incomplète (%u octets)", static_cast<unsigned>(json.size()));
            return false;
        }
    }
    std::vector<starmeteo::HourlySample> samples;
    const ParseStatus parsed = parseForecast(json.data(), json.size(), samples);
    if (parsed != ParseStatus::Ok) {
        state.log("Prévisions : réponse refusée, %s", toString(parsed));
        return false;
    }
    const time_t now = time(nullptr);
    const starmeteo::Status status = checkForecast(samples, now);
    if (status != starmeteo::Status::Ok) {
        state.log("Prévisions : données refusées, %s", toString(status));
        return false;
    }
    state.setForecast(std::move(samples), now);
    state.log("Prévisions reçues");
    return true;
}

bool downloadAlerts(const Settings& settings) {
    const auto download = std::make_unique<Download>();
    const int http = download->start(
        "https://public-api.meteofrance.fr/public/DPVigilance/v1/cartevigilance/encours", "apikey",
        settings.alertKey.c_str());
    if (http != HTTP_CODE_OK) {
        state.log("Vigilance : échec, %s%s", Download::describe(http).c_str(),
                  http == 401 || http == 403 ? " (clé refusée ou expirée)" : "");
        return false;
    }
    const time_t now = time(nullptr);
    std::vector<AlertPeriod> alerts;
    size_t bytes = 0;
    const ParseStatus parsed = parseAlerts(
        [&] {
            const int c = download->read();
            if (c >= 0) ++bytes;
            return c;
        },
        settings.department, now, alerts);
    if (parsed != ParseStatus::Ok || !download->isComplete()) {
        state.log("Vigilance : réponse refusée après %u octets, %s", static_cast<unsigned>(bytes),
                  toString(parsed));
        return false;
    }
    state.log("Vigilance reçue (%u octets) : %u alerte(s) vent ou orages", static_cast<unsigned>(bytes),
              static_cast<unsigned>(alerts.size()));
    state.setAlerts(std::move(alerts), now);
    return true;
}
