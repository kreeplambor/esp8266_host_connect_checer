#pragma once

#include <Arduino.h>

// Индикатор "главный цикл жив": короткая вспышка встроенного светодиода
// раз в период. Период считается по millis(); пока NTP синхронизирован,
// фаза вспышек переякоривается на границу реальной секунды (gettimeofday).
namespace StatusLed {
    void init();

    // Вызывается из loop(). timeSynced — TimeManager::isSynced().
    void update(uint32_t nowMs, bool timeSynced);
}
