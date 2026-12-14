#pragma once

#include <Arduino.h>

// Индикатор "главный цикл жив": короткая вспышка встроенного светодиода
// раз в период. Период считается по millis(); пока NTP синхронизирован,
// фаза вспышек переякоривается на границу реальной секунды (gettimeofday).
namespace StatusLed {
    void init();

    // Runtime-включение мигания (настройка меню); STATUS_LED_ENABLED в
    // config.h — только фабричный дефолт. Выключенный LED сразу гаснет.
    void setEnabled(bool enabled);

    // Вызывается из loop(). timeSynced — TimeManager::isSynced().
    void update(uint32_t nowMs, bool timeSynced);
}
