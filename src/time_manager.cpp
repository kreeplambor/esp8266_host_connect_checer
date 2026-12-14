#include "time_manager.h"

#include "config.h"

#ifdef TIME_DEBUG
#define TIME_LOG(...) Serial.printf(__VA_ARGS__)
#else
#define TIME_LOG(...) do {} while (0)
#endif

namespace {

constexpr time_t MIN_VALID_EPOCH = 1600000000;

TimeInfo timeInfo = {};
uint32_t retryAtMs = 0;
uint32_t lastSyncedAtMs = 0;
bool forceResync = false;

void setState(TimeSyncState newState) {
    if (timeInfo.state != newState) {
        TIME_LOG("TIME state %s -> %s at %lu\n",
                 TimeManager::stateToString(timeInfo.state),
                 TimeManager::stateToString(newState),
                 static_cast<unsigned long>(millis()));
        timeInfo.state = newState;
    }
}

void startSync(uint32_t now) {
    forceResync = false;
    configTzTime(TZ_INFO, NTP_SERVER_1, NTP_SERVER_2);
    timeInfo.lastSyncAttemptMs = now;
    setState(TimeSyncState::Syncing);
    TIME_LOG("TIME configTzTime(%s, %s, %s)\n", TZ_INFO, NTP_SERVER_1, NTP_SERVER_2);
}

}  // namespace

namespace TimeManager {

void init() {
    timeInfo = {};
    timeInfo.state = TimeSyncState::WaitingWifi;
    timeInfo.lastSyncAttemptMs = millis();
    retryAtMs = 0;
    lastSyncedAtMs = 0;
    forceResync = false;
}

void requestResync() {
    forceResync = true;
}

void update(bool wifiConnected, uint32_t resyncIntervalMs) {
    uint32_t now = millis();
    time_t epoch = time(nullptr);

    if (epoch >= MIN_VALID_EPOCH) {
        timeInfo.valid = true;
        timeInfo.epoch = epoch;
        if (timeInfo.state != TimeSyncState::Synced) {
            setState(TimeSyncState::Synced);
            lastSyncedAtMs = now;
            TIME_LOG("TIME synced epoch=%ld\n", static_cast<long>(epoch));
        } else if (wifiConnected
                   && (forceResync
                       || (resyncIntervalMs > 0
                           && static_cast<uint32_t>(now - lastSyncedAtMs) >= resyncIntervalMs))) {
            // Часы валидны, но в eco-режиме нужен свежий NTP-синк по интервалу.
            // startSync вернёт состояние в Synced на следующей итерации
            // (epoch по-прежнему валиден) и переякорит lastSyncedAtMs.
            startSync(now);
        }
        return;
    }

    if (!wifiConnected) {
        if (timeInfo.state != TimeSyncState::WaitingWifi) {
            setState(TimeSyncState::WaitingWifi);
        }
        return;
    }

    switch (timeInfo.state) {
        case TimeSyncState::Idle:
        case TimeSyncState::WaitingWifi:
            startSync(now);
            break;

        case TimeSyncState::RetryWait:
            if (static_cast<int32_t>(now - retryAtMs) >= 0) {
                startSync(now);
            }
            break;

        case TimeSyncState::Syncing:
            if (now - timeInfo.lastSyncAttemptMs >= NTP_SYNC_TIMEOUT_MS) {
                setState(TimeSyncState::RetryWait);
                retryAtMs = now + NTP_RETRY_MS;
                TIME_LOG("TIME NTP timeout, retry in %u ms\n", NTP_RETRY_MS);
            }
            break;

        case TimeSyncState::Synced:
            // The system clock became invalid; request synchronization again.
            startSync(now);
            break;
    }
}

bool isSynced() {
    return timeInfo.valid && timeInfo.state == TimeSyncState::Synced;
}

void setTimeValid(bool valid) {
    timeInfo.valid = valid;
}

bool getLocalTime(struct tm& out) {
    if (!timeInfo.valid) {
        return false;
    }

    time_t epoch = time(nullptr);
    if (epoch < MIN_VALID_EPOCH) {
        return false;
    }

    return localtime_r(&epoch, &out) != nullptr;
}

bool formatClock(char* out, size_t outSize) {
    if (out == nullptr || outSize == 0) {
        return false;
    }

    struct tm local = {};
    if (!getLocalTime(local)) {
        snprintf(out, outSize, "--:--:--");
        return false;
    }

    snprintf(out, outSize, "%02d:%02d:%02d",
             local.tm_hour, local.tm_min, local.tm_sec);
    return true;
}

bool formatClockHM(char* out, size_t outSize) {
    if (out == nullptr || outSize == 0) {
        return false;
    }

    struct tm local = {};
    if (!getLocalTime(local)) {
        snprintf(out, outSize, "--:--");
        return false;
    }

    snprintf(out, outSize, "%02d:%02d", local.tm_hour, local.tm_min);
    return true;
}

const char* stateToString(TimeSyncState state) {
    switch (state) {
        case TimeSyncState::Idle: return "Idle";
        case TimeSyncState::WaitingWifi: return "WaitingWifi";
        case TimeSyncState::Syncing: return "Syncing";
        case TimeSyncState::Synced: return "Synced";
        case TimeSyncState::RetryWait: return "RetryWait";
        default: return "Unknown";
    }
}

}  // namespace TimeManager
