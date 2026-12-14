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
    // Меню настроек (кнопка FLASH): selectedIndex 0..3, значения — текущие
    // настройки. Пока меню открыто, showStatus/showChecking свою отрисовку
    // подавляют (экран не перетирает меню).
    void showMenu(uint8_t selectedIndex, uint8_t animationMode,
                  bool ledEnabled, uint8_t brightnessPercent);
    // Снять режим Menu у дисплейного слоя (вызывает InputMenu при закрытии
    // меню) — иначе showStatus/showChecking продолжат подавлять отрисовку
    // и экран навсегда останется на кадре меню.
    void exitMenu();
    // Runtime-режим анимации: ANIM_MODE_OFF/SNOW/GLITCH (state_store.h).
    // ANIMATION_ON/TYPE в config.h — только фабричный дефолт.
    void setAnimationMode(uint8_t mode);
    uint8_t animationMode();
    // Яркость 10..100% (контраст SSD1306 масштабируется). Применяется сразу.
    void setBrightness(uint8_t percent);
    // Eco-режим: обычные show*/update подавлены. Само питание здесь
    // не выключается: после перехода в eco main показывает часы
    // (showEcoClock) в течение окна, потом гасит OLED setEcoPowerOff(true).
    void setSuspended(bool suspended);
    // Часы eco-окна (HH:MM, scale 2): плавают по нижнему блоку, отскакивая
    // от его границ с доворотом на ±1–10°; ":" — 1 с горит / 1 с нет. Дальше
    // update() двигает их сам, пока окно активно (питание включено).
    // Включает питание, если было выключено.
    void showEcoClock(const char* clockText);
    // Питание OLED в eco: true — экран тёмный, false — снова включён.
    void setEcoPowerOff(bool off);
    bool suspended();
    // Advances the lower-block animation (snow or glitch, selected at
    // runtime) when due; called every loop iteration, throttled
    // internally by millis(). No-op on splash/off screens, when
    // suspended, and when animation mode is Off. In Menu mode advances
    // the sine wave in the free band below the items (independent of
    // the animation setting) and flushes only that band.
    void update(uint32_t now);
    void clear();
    void setPower(bool on);
}
