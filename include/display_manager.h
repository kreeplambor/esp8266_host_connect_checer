#pragma once

#include <Arduino.h>

struct DisplayStatus {
    bool alarmActive;           // "Авария" или "Без аварий"
    bool httpWarning;           // первый 4xx/5xx: инверсия времени, без звука
    uint64_t statusDurationMs;  // длительность текущего статуса
    bool clockValid;            // NTP-время доступно
    char clock[6];              // "HH:MM" или "--:--"
    bool wifiConnected;         // false: верхняя строка "Ошибка" + "XXXX"
    int8_t rssi;                // dBm; используется при wifiConnected
};

namespace DisplayManager {
    bool init();
    bool isAvailable();
    void showBoot();
    void showWifiConnecting(const char* ssid, uint8_t attempt);
    void showChecking(uint8_t progressPercent, const char* stageText,
                      const DisplayStatus& status);
    void showStatus(const DisplayStatus& status);
    // Advances the lower-block animation (snow or glitch, selected
    // by ANIMATION_TYPE in config.h) when due; called every loop
    // iteration, throttled internally by millis(). No-op on
    // splash/off screens and when ANIMATION_ON is 0.
    void update(uint32_t now);
    void clear();
    void setPower(bool on);
}
