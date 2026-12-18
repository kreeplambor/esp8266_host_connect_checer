#include <Arduino.h>
#include <string.h>
#include <time.h>

#ifdef APP_TEST_HOOKS
#include <ESP8266WiFi.h>
#endif

#include "config.h"
#include "display_manager.h"
#include "http_checker.h"
#include "input_menu.h"
#include "state_store.h"
#include "status_led.h"
#include "time_manager.h"
#include "wifi_manager.h"

#ifdef APP_DEBUG
#define APP_LOG(...) Serial.printf(__VA_ARGS__)
#else
#define APP_LOG(...) do {} while (0)
#endif

namespace {

enum class AppState : uint8_t {
    Init,
    WifiConnecting,
    WifiError,
    Checking,
    Idle
};

AppState state = AppState::Init;
uint32_t stateSinceMs = 0;
uint32_t lastCheckAtMs = 0;
uint32_t lastStatusRefreshMs = 0;
uint64_t statusDurationMs = 0;
uint32_t lastDurationTickMs = 0;
uint32_t statusSinceEpoch = 0;  // 0 = момент смены статуса неизвестен (NTP не было)

bool alarmActive = false;
bool httpWarning = false;
uint8_t networkFailureStreak = 0;
uint32_t pendingFailureSinceEpoch = 0;  // 0 = серия ещё не привязана к NTP/sys-времени
uint32_t pendingFailureSinceMs = 0;
uint8_t transportFailureStreak = 0;

CheckResult lastResult = {};
char lastCheckClock[9] = "--:--:--";

bool lastClockValid = false;
uint32_t lastClockMinute = 0;
int8_t lastRssiLevel = -1;

StoredSettings appSettings = {};
uint32_t ecoClockUntilMs = 0;  // 0 — окно часов eco неактивно, экран тёмный
char ecoClockShown[6] = {};

// Фоновая загрузка: пока активна, на дисплее остаётся заставка, а Wi-Fi,
// синхронизация NTP и первая проверка идут в фоне; статус/Checking не
// рисуются. Завершается после первой проверки и синка NTP (или по таймауту).
bool bootSplashActive = true;
bool firstCheckDone = false;
uint32_t bootStartedMs = 0;

__attribute__((unused))
const char* stateToString(AppState value) {
    switch (value) {
        case AppState::Init: return "Init";
        case AppState::WifiConnecting: return "WifiConnecting";
        case AppState::WifiError: return "WifiError";
        case AppState::Checking: return "Checking";
        case AppState::Idle: return "Idle";
        default: return "Unknown";
    }
}

void setState(AppState next, uint32_t now) {
    if (state != next) {
        APP_LOG("[STATE] %s -> %s at %lu\n",
                stateToString(state), stateToString(next),
                static_cast<unsigned long>(now));
        state = next;
        stateSinceMs = now;
    }
}

int8_t rssiLevel(int8_t rssi) {
    if (rssi >= -55) return 3;
    if (rssi >= -65) return 2;
    if (rssi >= -75) return 1;
    return 0;
}

DisplayStatus currentDisplayStatus() {
    DisplayStatus status = {};
    status.alarmActive = alarmActive;
    status.httpWarning = httpWarning;
    status.statusDurationMs = statusDurationMs;
    status.clockValid = TimeManager::isSynced();
    TimeManager::formatClockHM(status.clock, sizeof(status.clock));
    status.wifiConnected = WifiManager::isConnected();
    status.rssi = WifiManager::info().rssi;
    return status;
}

void applyLed() {
    StatusLed::setEnabled(appSettings.ledEnabled && !InputMenu::displayOff());
}

// Применить настройки к модулям; при persist — ещё и записать в EEPROM
// вместе со снимком текущего статуса.
void applySettings(uint32_t now, bool persist) {
    DisplayManager::setAnimationMode(appSettings.animationMode);
    DisplayManager::setBrightness(appSettings.brightnessPercent);
    applyLed();
    if (persist) {
        StateStore::saveSettings(appSettings, now, alarmActive,
                                 statusSinceEpoch, statusDurationMs);
        Serial.printf("[SET] anim=%u led=%d bright=%u%%\n",
                      static_cast<unsigned>(appSettings.animationMode),
                      appSettings.ledEnabled ? 1 : 0,
                      static_cast<unsigned>(appSettings.brightnessPercent));
    }
}

void showEcoClockNow() {
    char clockText[6];
    TimeManager::formatClockHM(clockText, sizeof(clockText));
    DisplayManager::showEcoClock(clockText);
    strncpy(ecoClockShown, clockText, sizeof(ecoClockShown) - 1);
    ecoClockShown[sizeof(ecoClockShown) - 1] = '\0';
}

void refreshStatus(uint32_t now, bool force) {
    // Фоновая загрузка (заставка), меню и eco-режим владеют экраном:
    // статус не перерисовываем, пока они активны (сама логика статуса
    // и проверок идёт как раньше).
    if (bootSplashActive || InputMenu::menuOpen() || InputMenu::displayOff()) {
        return;
    }
    const bool clockValid = TimeManager::isSynced();
    const uint32_t minute = clockValid ? static_cast<uint32_t>(time(nullptr) / 60) : 0;
    const int8_t level = rssiLevel(WifiManager::info().rssi);

    const bool due = force
                     || static_cast<uint32_t>(now - lastStatusRefreshMs) >= STATUS_REFRESH_MS
                     || clockValid != lastClockValid
                     || (clockValid && minute != lastClockMinute)
                     || level != lastRssiLevel;
    if (!due) {
        return;
    }

    if (clockValid && !lastClockValid) {
        Serial.printf("[NTP] synced at %lu\n", static_cast<unsigned long>(now));
    } else if (!clockValid && lastClockValid) {
        Serial.println(F("[NTP] time lost"));
    }

    lastStatusRefreshMs = now;
    lastClockValid = clockValid;
    lastClockMinute = minute;
    lastRssiLevel = level;

    DisplayStatus status = currentDisplayStatus();
    DisplayManager::showStatus(status);

    APP_LOG("[UI] alarm=%d warn=%d wifi=%d clock=%s rssi=%d dur=%lu\n",
            status.alarmActive ? 1 : 0,
            status.httpWarning ? 1 : 0,
            status.wifiConnected ? 1 : 0,
            status.clock,
            static_cast<int>(status.rssi),
            static_cast<unsigned long>(status.statusDurationMs));
}

uint32_t statusEpochNow() {
    if (!TimeManager::isSynced()) {
        return 0;
    }
    const time_t epoch = time(nullptr);
    return epoch > 0 ? static_cast<uint32_t>(epoch) : 0;
}

// Дни от 1970-01-01 до гражданской даты (алгоритм Говарда Хиннанта).
// Считается в UTC и не зависит от TZ.
uint32_t daysFromCivil(uint16_t year, uint8_t month, uint8_t day) {
    const int32_t y = static_cast<int32_t>(year) - (month <= 2 ? 1 : 0);
    const int32_t era = (y >= 0 ? y : y - 399) / 400;
    const uint32_t yoe = static_cast<uint32_t>(y - era * 400);
    const uint32_t doy = (153U * static_cast<uint32_t>(month + (month > 2 ? -3 : 9))
                          + 2U) / 5U + day - 1U;
    const uint32_t doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
    return static_cast<uint32_t>(era * 146097L + static_cast<int32_t>(doe) - 719468L);
}

bool configStartValid() {
    // time_t на ESP8266 — 32-битный знаковый: дальше 2038 года не хватит.
    if (STATE_STORE_START_YEAR < 1970 || STATE_STORE_START_YEAR > 2037) {
        return false;
    }
    if (STATE_STORE_START_MONTH < 1 || STATE_STORE_START_MONTH > 12) {
        return false;
    }
    if (STATE_STORE_START_DAY < 1 || STATE_STORE_START_DAY > 31) {
        return false;
    }
    if (STATE_STORE_START_HOUR > 23 || STATE_STORE_START_MINUTE > 59
        || STATE_STORE_START_SECOND > 59) {
        return false;
    }
    return true;
}

// Точка отсчёта из config.h в epoch-секундах UTC; 0 — не задана.
uint32_t configStartEpoch() {
    if (!configStartValid()) {
        return 0;
    }
    return daysFromCivil(STATE_STORE_START_YEAR,
                         STATE_STORE_START_MONTH,
                         STATE_STORE_START_DAY) * 86400UL
           + static_cast<uint32_t>(STATE_STORE_START_HOUR) * 3600UL
           + static_cast<uint32_t>(STATE_STORE_START_MINUTE) * 60UL
           + static_cast<uint32_t>(STATE_STORE_START_SECOND);
}

void resetNetworkFailureSeries() {
    networkFailureStreak = 0;
    pendingFailureSinceEpoch = 0;
    pendingFailureSinceMs = 0;
}

void raiseAlarmAt(uint32_t now, uint32_t anchorEpoch, uint64_t durationMs) {
    if (!alarmActive) {
        alarmActive = true;
        httpWarning = false;
        statusDurationMs = durationMs;
        statusSinceEpoch = anchorEpoch;
        lastDurationTickMs = now;
        StateStore::markDirty();
        APP_LOG("[ALARM] raised at %lu\n", static_cast<unsigned long>(now));
    }
    // Никогда не оставаться в Checking после аварии (в т.ч. повторной):
    // иначе handleState() перестанет запускать проверки до перезагрузки.
    setState(AppState::Idle, now);
}

// Учёт одной ошибочной проверки в единой серии: авария и запись якоря —
// только на NETWORK_FAILURE_THRESHOLD-й ошибке подряд, якорь при этом
// относится к первой ошибке серии. До порога — только предупреждение,
// прежний статус/счётчик/EEPROM не трогаются.
void registerNetworkFailure(uint32_t now, const char* failure) {
    if (alarmActive) {
        Serial.printf("[ALARM] %s while active (no clear)\n", failure);
        setState(AppState::Idle, now);
        return;
    }
    if (networkFailureStreak == 0) {
        pendingFailureSinceEpoch = statusEpochNow();
        pendingFailureSinceMs = now;
    }
    if (networkFailureStreak < 255) {
        ++networkFailureStreak;
    }
    if (networkFailureStreak >= NETWORK_FAILURE_THRESHOLD) {
        const uint32_t elapsedMs = static_cast<uint32_t>(now - pendingFailureSinceMs);
        uint32_t anchorEpoch = pendingFailureSinceEpoch;
        if (anchorEpoch == 0) {
            const uint32_t epochNow = statusEpochNow();
            if (epochNow != 0) {
                anchorEpoch = epochNow - elapsedMs / 1000UL;
            }
        }
        Serial.printf("[ALARM] %s (%u/%u) -> alert\n", failure,
                      static_cast<unsigned>(networkFailureStreak),
                      static_cast<unsigned>(NETWORK_FAILURE_THRESHOLD));
        raiseAlarmAt(now, anchorEpoch, elapsedMs);
        resetNetworkFailureSeries();
        return;
    }
    httpWarning = true;
    Serial.printf("[WARN] %s (%u/%u)\n", failure,
                  static_cast<unsigned>(networkFailureStreak),
                  static_cast<unsigned>(NETWORK_FAILURE_THRESHOLD));
    setState(AppState::Idle, now);
}

void clearAlarm(uint32_t now) {
    alarmActive = false;
    httpWarning = false;
    resetNetworkFailureSeries();
    statusDurationMs = 0;
    statusSinceEpoch = statusEpochNow();
    lastDurationTickMs = now;
    setState(AppState::Idle, now);
    StateStore::markDirty();
    APP_LOG("[ALARM] cleared at %lu\n", static_cast<unsigned long>(now));
}

void enterWifiConnecting(uint32_t now) {
    httpWarning = false;
    // Единая серия сетевых ошибок здесь НЕ сбрасывается: её прерывает
    // только успешная проверка (см. applyResult()).
    transportFailureStreak = 0;

    const char* ssid = WifiManager::info().ssid;
    if (ssid[0] == '\0') {
        ssid = WIFI_SSID;
    }
    const uint8_t attempt = static_cast<uint8_t>(WifiManager::info().retryCount + 1);
    DisplayManager::showWifiConnecting(ssid, attempt);
    setState(AppState::WifiConnecting, now);
}

void enterWifiError(uint32_t now) {
    httpWarning = false;
    // Единая серия сетевых ошибок здесь НЕ сбрасывается (см. выше).
    transportFailureStreak = 0;
    setState(AppState::WifiError, now);
    refreshStatus(now, true);
}

void logCheckResult(const CheckResult& result) {
    if (!result.transportOk) {
        Serial.printf("[CHECK] %s%s -> network error %s after %lu ms, heap=%u, at %s\n",
                      TARGET_HOST, TARGET_PATH,
                      HttpChecker::errorToString(result.error),
                      static_cast<unsigned long>(result.responseTimeMs),
                      ESP.getFreeHeap(),
                      lastCheckClock);
        return;
    }
    Serial.printf("[CHECK] %s%s -> HTTP %d (%s) after %lu ms, heap=%u, at %s\n",
                  TARGET_HOST, TARGET_PATH,
                  result.httpCode,
                  result.healthy ? "healthy" : "http error",
                  static_cast<unsigned long>(result.responseTimeMs),
                  ESP.getFreeHeap(),
                  lastCheckClock);
}

void applyResult(const CheckResult& result, uint32_t now) {
    if (!result.transportOk) {
        if (result.error == CheckError::LowMemory) {
            // Только Serial: LowMemory не двигает серию, не показывает
            // аварию и не пишет якорь в EEPROM. Состояние Checking при
            // этом обязательно завершаем, иначе проверки встанут.
            Serial.println(F("[ALARM] МАЛО ПАМЯТИ"));
            setState(AppState::Idle, now);
        } else {
            if (transportFailureStreak < 255) {
                ++transportFailureStreak;
            }
            // If the station still claims to be connected but transport keeps
            // failing, the SDK may have a stale association. Force a clean
            // disconnect + reconnect instead of waiting for the SDK event.
            // Сброс здесь — только отдельный reconnect-счётчик, единая
            // серия (networkFailureStreak) при этом не прерывается.
            if (transportFailureStreak >= WIFI_LINK_FAILURE_THRESHOLD
                && WifiManager::isConnected()) {
                Serial.printf("[WIFI] %u transport failures while connected, forcing reconnect\n",
                              static_cast<unsigned>(transportFailureStreak));
                transportFailureStreak = 0;
                WifiManager::requestReconnect();
            }
            registerNetworkFailure(now, HttpChecker::errorToString(result.error));
        }
    } else if (result.healthy) {
        resetNetworkFailureSeries();
        transportFailureStreak = 0;
        httpWarning = false;
        if (alarmActive) {
            clearAlarm(now);
        } else {
            setState(AppState::Idle, now);
        }
        Serial.printf("[OK] HTTP %d restored, streak=0\n", result.httpCode);
    } else {
        transportFailureStreak = 0;
        char httpLabel[16];
        snprintf(httpLabel, sizeof(httpLabel), "HTTP %d", result.httpCode);
        registerNetworkFailure(now, httpLabel);
    }

    refreshStatus(now, true);
}

void onCheckProgress(CheckStage stage) {
    // Первая проверка при загрузке идёт в фоне под заставкой.
    if (bootSplashActive) {
        return;
    }
    // Подписи рисуются scale 2 (12 px/символ) — не длиннее 10 символов.
    uint8_t percent = 0;
    const char* stageText = "подождите";
    switch (stage) {
        case CheckStage::Preparing: percent = 10; stageText = "подготовка"; break;
        case CheckStage::Connecting: percent = 30; stageText = "соединение"; break;
        case CheckStage::Sending: percent = 70; stageText = "отправка"; break;
        case CheckStage::Waiting: percent = 85; stageText = "ожидание"; break;
        case CheckStage::ResponseReceived: percent = 100; stageText = "готово"; break;
    }
    DisplayManager::showChecking(percent, stageText, currentDisplayStatus());
}

void beginCheck(uint32_t now) {
    // Пока открыто меню настроек, проверки не запускаем: HttpChecker
    // блокирует цикл (TLS), и жесты кнопки в это окно теряются — выход
    // из меню по длинному нажатию мог не регистрироваться. После закрытия
    // меню проверка начнётся сразу: lastCheckAtMs к тому моменту устарел.
    if (InputMenu::menuOpen()) {
        return;
    }
    if (!WifiManager::isConnected()) {
        enterWifiError(now);
        return;
    }

    setState(AppState::Checking, now);
    APP_LOG("[CHECK] start at %lu, heap=%u\n",
            static_cast<unsigned long>(now), ESP.getFreeHeap());

    lastResult = HttpChecker::check(onCheckProgress);
    const uint32_t doneMs = millis();
    lastCheckAtMs = doneMs;
    TimeManager::formatClock(lastCheckClock, sizeof(lastCheckClock));
    logCheckResult(lastResult);

    if (!WifiManager::isConnected()) {
        Serial.println(F("[WIFI] lost during check"));
        enterWifiError(doneMs);
        return;
    }

    firstCheckDone = true;
    applyResult(lastResult, doneMs);
}

void updateDurationClock() {
    if (!TimeManager::isSynced()) {
        return;
    }
    const uint32_t epochNow = statusEpochNow();
    if (epochNow == 0) {
        return;
    }

    if (statusSinceEpoch == 0) {
        // Статус сменился, когда NTP ещё не было: привязываем его к текущему
        // времени и сохраняем, чтобы после перезагрузки отсчёт был точным.
        const uint32_t elapsedSec = static_cast<uint32_t>(statusDurationMs / 1000ULL);
        statusSinceEpoch = epochNow - elapsedSec;
        StateStore::markDirty();
        APP_LOG("[STORE] anchored at %lu, dur=%lu s\n",
                static_cast<unsigned long>(statusSinceEpoch),
                static_cast<unsigned long>(elapsedSec));
    } else if (epochNow >= statusSinceEpoch) {
        // Время без питания тоже входит в счётчик.
        statusDurationMs = static_cast<uint64_t>(epochNow - statusSinceEpoch) * 1000ULL;
    } else {
        // Настроенная точка отсчёта ещё в будущем (или часы ушли назад):
        // показываем 0 и не теряем точку отсчёта.
        statusDurationMs = 0;
    }
}

// Завершение фоновой загрузки: первая проверка выполнена и время
// синхронизировано — либо истёк предел ожидания (недоступны Wi-Fi/NTP).
void maybeFinishBoot(uint32_t now) {
    if (!bootSplashActive) {
        return;
    }
    const bool timedOut = static_cast<uint32_t>(now - bootStartedMs) >= BOOT_WAIT_TIMEOUT_MS;
    if (!timedOut && !(firstCheckDone && TimeManager::isSynced())) {
        return;
    }
    bootSplashActive = false;
    refreshStatus(now, true);
}

void handleState(uint32_t now) {
    maybeFinishBoot(now);
    switch (state) {
        case AppState::Init:
            if (static_cast<uint32_t>(now - stateSinceMs) >= BOOT_SPLASH_MS) {
                enterWifiConnecting(now);
            }
            break;

        case AppState::WifiConnecting:
            if (WifiManager::isConnected()) {
                beginCheck(now);
            } else if (WifiManager::state() == WifiState::RetryWait) {
                enterWifiError(now);
            }
            break;

        case AppState::WifiError:
            if (WifiManager::isConnected()) {
                beginCheck(now);
            } else {
                refreshStatus(now, false);
            }
            break;

        case AppState::Idle:
            if (!WifiManager::isConnected()) {
                enterWifiConnecting(now);
            } else if (static_cast<uint32_t>(now - lastCheckAtMs)
                       >= (InputMenu::displayOff() ? DISPLAY_OFF_CHECK_INTERVAL_MS
                                                   : CHECK_INTERVAL_MS)) {
                beginCheck(now);
            } else {
                refreshStatus(now, false);
            }
            break;

        case AppState::Checking:
            break;
    }
}

#ifdef APP_TEST_HOOKS
// Test-only helper: 'd' forces a Wi-Fi drop, '?' prints state/heap,
// 'p' forces a status-store write, 'e' erases the store, 's' prints it.
// Compiled out of production builds.
void handleTestHooks() {
    while (Serial.available() > 0) {
        const int ch = Serial.read();
        if (ch == 'd') {
            Serial.println(F("[TEST] forced WiFi.disconnect()"));
            WiFi.disconnect(false);
        } else if (ch == 'x') {
            WifiManager::setTestSsid("stage6-no-such-ap");
            WifiManager::requestReconnect();
            Serial.println(F("[TEST] SSID switched to unreachable, reconnect forced"));
        } else if (ch == 'y') {
            WifiManager::setTestSsid(nullptr);
            Serial.println(F("[TEST] SSID restored, waiting for scheduled retry"));
        } else if (ch == 'p') {
            StateStore::flush(millis(), alarmActive, statusSinceEpoch, statusDurationMs);
            Serial.println(F("[TEST] store flushed"));
        } else if (ch == 'e') {
            StateStore::erase();
            Serial.println(F("[TEST] store erased"));
        } else if (ch == 'r') {
            StateStore::erase();
            Serial.println(F("[TEST] store erased, restarting"));
            Serial.flush();
            ESP.restart();
        } else if (ch == 's') {
            const StoredStatus stored = StateStore::record();
            Serial.printf("[TEST] store has=%d alarm=%d dur=%lu s epoch=%lu\n",
                          StateStore::hasRecord() ? 1 : 0,
                          stored.alarmActive ? 1 : 0,
                          static_cast<unsigned long>(stored.durationSec),
                          static_cast<unsigned long>(stored.statusSinceEpoch));
            const StoredSettings set = StateStore::settings();
            Serial.printf("[TEST] settings anim=%u led=%d bright=%u%%\n",
                          static_cast<unsigned>(set.animationMode),
                          set.ledEnabled ? 1 : 0,
                          static_cast<unsigned>(set.brightnessPercent));
        } else if (ch == '?') {
            Serial.printf("[TEST] state=%s heap=%u maxBlock=%u\n",
                          stateToString(state),
                          ESP.getFreeHeap(),
                          ESP.getMaxFreeBlockSize());
        }
    }
}
#endif

}  // namespace

void setup() {
    Serial.begin(SERIAL_BAUD);

    Serial.println();
    Serial.printf("[BOOT] ESP8266 host checker v%s\n", FW_VERSION);
    if (strcmp(WIFI_SSID, "REPLACE_ME") == 0 || strcmp(WIFI_PASSWORD, "REPLACE_ME") == 0) {
        Serial.println(F("[BOOT] WARNING: fill WIFI_SSID/WIFI_PASSWORD in include/config.h"));
    }
    Serial.printf("[BOOT] reset=%s heap=%u maxBlock=%u\n",
                  ESP.getResetReason().c_str(),
                  ESP.getFreeHeap(),
                  ESP.getMaxFreeBlockSize());

    // Настройки из EEPROM нужны до инициализации дисплея (яркость/анимация
    // применяются сразу, до заставки).
    StateStore::init(configStartEpoch());
    appSettings = StateStore::settings();

    const bool displayOk = DisplayManager::init();
    TimeManager::init();
    WifiManager::init();
    HttpChecker::init();
    StatusLed::init();
    InputMenu::init();
    applySettings(millis(), false);

    DisplayManager::showBoot();

    // Восстанавливаем последний статус и счётчик из EEPROM. Если валидной
    // записи нет (первый запуск после прошивки), берём точку отсчёта из
    // config.h и сразу фиксируем её.
    const bool restored = StateStore::hasRecord();
    if (restored) {
        const StoredStatus stored = StateStore::record();
        alarmActive = stored.alarmActive;
        statusDurationMs = static_cast<uint64_t>(stored.durationSec) * 1000ULL;
        statusSinceEpoch = stored.statusSinceEpoch;
    } else {
        alarmActive = STATE_STORE_START_ALARM != 0;
        statusDurationMs = 0;
        statusSinceEpoch = configStartEpoch();
        StateStore::flush(millis(), alarmActive, statusSinceEpoch, statusDurationMs);
    }
    lastDurationTickMs = millis();

    Serial.printf("[BOOT] display=%s heap=%u maxBlock=%u\n",
                  displayOk ? "OK" : "FAILED",
                  ESP.getFreeHeap(),
                  ESP.getMaxFreeBlockSize());
    Serial.printf("[STORE] %s alarm=%d dur=%lu s epoch=%lu\n",
                  restored ? "restored" : "seeded",
                  alarmActive ? 1 : 0,
                  static_cast<unsigned long>(statusDurationMs / 1000ULL),
                  static_cast<unsigned long>(statusSinceEpoch));
    Serial.printf("[SET] anim=%u led=%d bright=%u%%\n",
                  static_cast<unsigned>(appSettings.animationMode),
                  appSettings.ledEnabled ? 1 : 0,
                  static_cast<unsigned>(appSettings.brightnessPercent));

    state = AppState::Init;
    stateSinceMs = millis();
    bootStartedMs = stateSinceMs;
    lastCheckAtMs = 0;
    lastStatusRefreshMs = millis();
    lastResult = {};
    strncpy(lastCheckClock, "--:--:--", sizeof(lastCheckClock));
    lastClockValid = false;
    lastClockMinute = 0;
    lastRssiLevel = -1;
}

void loop() {
    const uint32_t now = millis();

    statusDurationMs += static_cast<uint32_t>(now - lastDurationTickMs);
    lastDurationTickMs = now;

#ifdef APP_TEST_HOOKS
    handleTestHooks();
#endif

    const InputMenu::Events uiEvents = InputMenu::update(now, appSettings);
    if (uiEvents.settingsChanged) {
        applySettings(now, true);
    }
    if (uiEvents.displayOffToggled) {
        const bool off = InputMenu::displayOff();
        DisplayManager::setSuspended(off);
        applyLed();
        if (off) {
            // Вход в eco: часы на окно, дальше экран погаснет сам.
            ecoClockUntilMs = now + ECO_CLOCK_WINDOW_MS;
            showEcoClockNow();
        } else {
            ecoClockUntilMs = 0;
        }
        Serial.printf("[BTN] %s\n", off ? "eco on: clock window" : "eco off");
    }
    if (uiEvents.ecoClockRequested && InputMenu::displayOff()) {
        // Нажатие в eco (меньше пяти кликов): часы ещё на окно.
        ecoClockUntilMs = now + ECO_CLOCK_WINDOW_MS;
        showEcoClockNow();
    }

    WifiManager::update();
    TimeManager::update(WifiManager::isConnected(),
                        InputMenu::displayOff() ? DISPLAY_OFF_NTP_INTERVAL_MS : 0);
    StatusLed::update(now, TimeManager::isSynced());
    updateDurationClock();
    handleState(now);
    if (uiEvents.menuClosed
        || (uiEvents.displayOffToggled && !InputMenu::displayOff())) {
        // Меню закрылось или дисплей проснулся: вернуть актуальный статус.
        refreshStatus(now, true);
    }
    if (InputMenu::displayOff() && ecoClockUntilMs != 0) {
        if (static_cast<int32_t>(now - ecoClockUntilMs) >= 0) {
            DisplayManager::setEcoPowerOff(true);
            ecoClockUntilMs = 0;
            ecoClockShown[0] = '\0';
            Serial.println(F("[ECO] clock window ended, display off"));
        } else {
            char clockText[6];
            TimeManager::formatClockHM(clockText, sizeof(clockText));
            if (strcmp(clockText, ecoClockShown) != 0) {
                showEcoClockNow();
            }
        }
    }
    DisplayManager::update(now);
    StateStore::update(now, alarmActive, statusSinceEpoch, statusDurationMs);
    yield();
}
