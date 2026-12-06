#include "wifi_manager.h"

#include <ESP8266WiFi.h>

#include "config.h"

namespace {

WifiInfo wifiInfo = {};
uint32_t retryAtMs = 0;
uint32_t lastRssiMs = 0;

#ifdef APP_TEST_HOOKS
const char* testSsid = nullptr;
#endif

void setState(WifiState newState) {
    wifiInfo.state = newState;
    wifiInfo.stateSinceMs = millis();
}

void copyConnectionDetails() {
    wifiInfo.ip = WiFi.localIP();
    wifiInfo.rssi = static_cast<int8_t>(WiFi.RSSI());
    WiFi.SSID().toCharArray(wifiInfo.ssid, sizeof(wifiInfo.ssid));
}

uint32_t backoffMs(uint8_t retryCount) {
    uint32_t value = WIFI_RETRY_MIN_MS;
    for (uint8_t i = 0; i < retryCount && value < WIFI_RETRY_MAX_MS; ++i) {
        value <<= 1;
        if (value > WIFI_RETRY_MAX_MS) {
            value = WIFI_RETRY_MAX_MS;
        }
    }
    return value;
}

void startConnection() {
#ifdef APP_TEST_HOOKS
    const char* ssid = testSsid != nullptr ? testSsid : WIFI_SSID;
#else
    const char* ssid = WIFI_SSID;
#endif
    // Force the SDK out of any stale connecting/connected state. A bare
    // wifi_station_connect() can be ignored after a long outage, leaving the
    // station offline until the next power cycle.
    WiFi.disconnect(false);
    WiFi.begin(ssid, WIFI_PASSWORD);
    setState(WifiState::Connecting);

    Serial.printf("[WIFI] begin attempt #%u ssid=%s at %lu\n",
                  static_cast<unsigned>(wifiInfo.retryCount + 1),
                  ssid,
                  static_cast<unsigned long>(millis()));
}

}  // namespace

namespace WifiManager {

void init() {
    WiFi.mode(WIFI_STA);
    WiFi.persistent(false);
    WiFi.setAutoReconnect(false);
    if (WIFI_DISABLE_SLEEP) {
        WiFi.setSleepMode(WIFI_NONE_SLEEP);
    }
    WiFi.hostname(WIFI_HOSTNAME);

    wifiInfo = {};
    wifiInfo.state = WifiState::Idle;
    wifiInfo.ip = IPAddress(0, 0, 0, 0);
    wifiInfo.rssi = 0;
    wifiInfo.retryCount = 0;
    wifiInfo.stateSinceMs = millis();
    wifiInfo.ssid[0] = '\0';

    retryAtMs = 0;
    lastRssiMs = 0;

    startConnection();
}

void update() {
    uint32_t now = millis();

    if (WiFi.status() == WL_CONNECTED) {
        if (wifiInfo.state != WifiState::Connected) {
            copyConnectionDetails();
            wifiInfo.retryCount = 0;
            lastRssiMs = now;
            setState(WifiState::Connected);
            Serial.printf("[WIFI] connected ip=%s rssi=%d at %lu\n",
                          wifiInfo.ip.toString().c_str(),
                          static_cast<int>(wifiInfo.rssi),
                          static_cast<unsigned long>(now));
        } else if (now - lastRssiMs >= 1000) {
            wifiInfo.ip = WiFi.localIP();
            wifiInfo.rssi = static_cast<int8_t>(WiFi.RSSI());
            lastRssiMs = now;
        }
        return;
    }

    if (wifiInfo.state == WifiState::Connected) {
        startConnection();
        return;
    }

    if (wifiInfo.state == WifiState::Connecting) {
        if (now - wifiInfo.stateSinceMs >= WIFI_CONNECT_TIMEOUT_MS) {
            uint32_t backoff = backoffMs(wifiInfo.retryCount);
            if (wifiInfo.retryCount < 255) {
                ++wifiInfo.retryCount;
            }
            retryAtMs = now + backoff;
            setState(WifiState::RetryWait);
            Serial.printf("[WIFI] connect timeout, retry #%u in %lu ms\n",
                          static_cast<unsigned>(wifiInfo.retryCount),
                          static_cast<unsigned long>(backoff));
        }
        return;
    }

    if (wifiInfo.state == WifiState::RetryWait) {
        if (static_cast<int32_t>(now - retryAtMs) >= 0) {
            startConnection();
        }
        return;
    }

    // Idle: start the first connection attempt.
    startConnection();
}

bool isConnected() {
    return wifiInfo.state == WifiState::Connected;
}

WifiState state() {
    return wifiInfo.state;
}

const WifiInfo& info() {
    return wifiInfo;
}

void requestReconnect() {
    wifiInfo.retryCount = 0;
    Serial.printf("[WIFI] forced reconnect at %lu\n",
                  static_cast<unsigned long>(millis()));
    startConnection();
}

#ifdef APP_TEST_HOOKS
void setTestSsid(const char* ssid) {
    testSsid = ssid;
}
#endif

const char* stateToString(WifiState state) {
    switch (state) {
        case WifiState::Idle: return "Idle";
        case WifiState::Connecting: return "Connecting";
        case WifiState::Connected: return "Connected";
        case WifiState::RetryWait: return "RetryWait";
        default: return "Unknown";
    }
}

}  // namespace WifiManager
