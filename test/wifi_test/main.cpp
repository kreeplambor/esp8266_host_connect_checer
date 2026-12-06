#include <Arduino.h>
#include <ESP8266WiFi.h>

#include "wifi_manager.h"
#include "../../src/wifi_manager.cpp"

static WifiState lastState = WifiState::Idle;
static uint32_t lastPrintMs = 0;
static uint32_t connectedSinceMs = 0;
static bool forcedDisconnectDone = false;

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println();
    Serial.println(F("WiFi manager test"));
    Serial.printf("SSID: %s\n", WIFI_SSID);

    WifiManager::init();
    lastState = WifiManager::state();
    Serial.printf("init state=%s\n", WifiManager::stateToString(lastState));
}

void loop() {
    WifiManager::update();

    uint32_t now = millis();
    WifiState current = WifiManager::state();
    if (current != lastState) {
        Serial.printf("[%lu] state=%s retry=%u\n",
                      static_cast<unsigned long>(now),
                      WifiManager::stateToString(current),
                      WifiManager::info().retryCount);
        lastState = current;
    }

    if (current == WifiState::Connected) {
        if (connectedSinceMs == 0) {
            connectedSinceMs = now;
        } else if (!forcedDisconnectDone && now - connectedSinceMs >= 15000) {
            forcedDisconnectDone = true;
            Serial.println(F("force WiFi.disconnect() to test reconnect"));
            WiFi.disconnect();
        }
    } else {
        connectedSinceMs = 0;
    }

    if (now - lastPrintMs >= 1000) {
        lastPrintMs = now;
        const WifiInfo& info = WifiManager::info();
        Serial.printf("[%lu] %s retry=%u rssi=%d ip=%s ssid=%s heap=%u\n",
                      static_cast<unsigned long>(now),
                      WifiManager::stateToString(current),
                      info.retryCount,
                      info.rssi,
                      info.ip.toString().c_str(),
                      info.ssid,
                      ESP.getFreeHeap());
    }

    yield();
}
