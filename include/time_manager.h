#pragma once

#include <Arduino.h>
#include <time.h>

enum class TimeSyncState : uint8_t {
    Idle,
    WaitingWifi,
    Syncing,
    Synced,
    RetryWait
};

struct TimeInfo {
    TimeSyncState state;
    bool valid;
    time_t epoch;
    uint32_t lastSyncAttemptMs;
};

namespace TimeManager {

void init();
// resyncIntervalMs > 0 (eco-режим): после успешного синка раз в интервал
// принудительно повторять NTP-запрос, хотя wall-clock остаётся валиден.
void update(bool wifiConnected, uint32_t resyncIntervalMs = 0);
// Принудительно запросить повторный синк при следующем update() с Wi-Fi.
void requestResync();
bool isSynced();
void setTimeValid(bool valid);
bool getLocalTime(struct tm& out);
bool formatClock(char* out, size_t outSize);
bool formatClockHM(char* out, size_t outSize);
const char* stateToString(TimeSyncState state);

}  // namespace TimeManager
