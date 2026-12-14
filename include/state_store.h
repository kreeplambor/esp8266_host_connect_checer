#pragma once

#include <Arduino.h>

// Запись о последнем статусе: переживает перезагрузку и потерю питания.
struct StoredStatus {
    bool alarmActive;           // была ли активна авария
    uint32_t statusSinceEpoch;  // epoch-секунды момента смены статуса; 0 = неизвестен
    uint32_t durationSec;       // снимок счётчика на момент записи
};

// Режимы анимации в StoredSettings.animationMode (понимает DisplayManager).
constexpr uint8_t ANIM_MODE_OFF = 0;
constexpr uint8_t ANIM_MODE_SNOW = 1;
constexpr uint8_t ANIM_MODE_GLITCH = 2;

// Настройки из меню кнопки FLASH: переживают перезагрузку и потерю питания,
// хранятся в той же записи EEPROM, что и статус.
struct StoredSettings {
    uint8_t animationMode;       // ANIM_MODE_*
    bool ledEnabled;             // мигание встроенного светодиода
    uint8_t brightnessPercent;   // 10..100 с шагом BRIGHTNESS_STEP_PERCENT
};

#ifdef STATE_STORE_ENABLED

namespace StateStore {
    void init(uint32_t seedEpoch);
    bool isAvailable();
    bool hasRecord();
    StoredStatus record();

    // Фабричные настройки из config.h (ANIMATION_ON/TYPE, STATUS_LED_ENABLED,
    // OLED_CONTRAST_VALUE) — применяются при первой записи/миграции.
    StoredSettings defaultSettings();
    // Текущие настройки: загруженные из EEPROM либо уже сохранённые.
    StoredSettings settings();

    // Настройка изменилась в меню: обновить текущие значения и сразу
    // переписать запись вместе с переданным снимком статуса.
    void saveSettings(const StoredSettings& settings, uint32_t now,
                      bool alarmActive, uint32_t statusSinceEpoch,
                      uint64_t durationMs);

    // Статус изменился — запись будет обновлена на ближайшем loop().
    void markDirty();

    // Вызывается из loop(): сохраняет, если есть изменения и прошёл интервал,
    // либо если валидной записи ещё нет (первый запуск после прошивки).
    void update(uint32_t now, bool alarmActive, uint32_t statusSinceEpoch, uint64_t durationMs);

    // Принудительная запись: первый запуск после прошивки и тестовый хук.
    void flush(uint32_t now, bool alarmActive, uint32_t statusSinceEpoch, uint64_t durationMs);

    // Стереть записи (тестовый хук).
    void erase();
}

#else

namespace StateStore {
    inline void init(uint32_t) {}
    inline bool isAvailable() { return false; }
    inline bool hasRecord() { return false; }
    inline StoredStatus record() { return StoredStatus(); }
    inline StoredSettings defaultSettings() { return StoredSettings{ANIM_MODE_OFF, true, 50}; }
    inline StoredSettings settings() { return defaultSettings(); }
    inline void saveSettings(const StoredSettings&, uint32_t, bool, uint32_t, uint64_t) {}
    inline void markDirty() {}
    inline void update(uint32_t, bool, uint32_t, uint64_t) {}
    inline void flush(uint32_t, bool, uint32_t, uint64_t) {}
    inline void erase() {}
}

#endif
