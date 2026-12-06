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
void update(bool wifiConnected);
bool isSynced();
void setTimeValid(bool valid);
bool getLocalTime(struct tm& out);
bool formatClock(char* out, size_t outSize);
bool formatClockHM(char* out, size_t outSize);
const char* stateToString(TimeSyncState state);

}  // namespace TimeManager
