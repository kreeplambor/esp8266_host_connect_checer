#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <sys/time.h>

#include "config.h"
#include "wifi_manager.h"
#include "time_manager.h"

static WifiState lastWifiState = WifiState::Idle;
static bool lastSynced = false;
static uint32_t lastPrintMs = 0;
static uint32_t lastLoopMs = 0;
static uint32_t maxLoopGapMs = 0;
static uint32_t loopCount = 0;

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println();
    Serial.println(F("Time manager test"));
    Serial.printf("TZ=%s NTP1=%s NTP2=%s timeout=%u retry=%u\n",
                  TZ_INFO, NTP_SERVER_1, NTP_SERVER_2,
                  NTP_SYNC_TIMEOUT_MS, NTP_RETRY_MS);

    // Start from an invalid clock so the no-NTP path can be observed after reset.
    struct timeval zero = {0, 0};
    settimeofday(&zero, nullptr);

    WifiManager::init();
    TimeManager::init();
    lastWifiState = WifiManager::state();
    lastSynced = TimeManager::isSynced();
    lastLoopMs = millis();
}

void loop() {
    uint32_t now = millis();
    uint32_t gap = now - lastLoopMs;
    lastLoopMs = now;
    if (gap > maxLoopGapMs) {
        maxLoopGapMs = gap;
    }
    ++loopCount;

    WifiManager::update();
    TimeManager::update(WifiManager::isConnected());

    WifiState wifiState = WifiManager::state();
    if (wifiState != lastWifiState) {
        Serial.printf("[%lu] wifi=%s retry=%u\n",
                      static_cast<unsigned long>(now),
                      WifiManager::stateToString(wifiState),
                      WifiManager::info().retryCount);
        lastWifiState = wifiState;
    }

    bool synced = TimeManager::isSynced();
    if (synced != lastSynced) {
        Serial.printf("[%lu] synced=%s\n",
                      static_cast<unsigned long>(now),
                      synced ? "true" : "false");
        lastSynced = synced;
    }

    if (now - lastPrintMs >= 1000) {
        lastPrintMs = now;
        char clock[9] = {};
        char clockHM[6] = {};
        bool clockOk = TimeManager::formatClock(clock, sizeof(clock));
        bool hmOk = TimeManager::formatClockHM(clockHM, sizeof(clockHM));
        Serial.printf("[%lu] %s clock=%s(%s) hm=%s(%s) synced=%s heap=%u loops=%lu maxGap=%lu\n",
                      static_cast<unsigned long>(now),
                      WifiManager::stateToString(wifiState),
                      clock, clockOk ? "ok" : "none",
                      clockHM, hmOk ? "ok" : "none",
                      synced ? "true" : "false",
                      ESP.getFreeHeap(),
                      static_cast<unsigned long>(loopCount),
                      static_cast<unsigned long>(maxLoopGapMs));
        maxLoopGapMs = 0;
    }

    yield();
}
