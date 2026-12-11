#pragma once

#include <Arduino.h>

#include "config.h"

// Безопасное значение по умолчанию для клонов/шаблонов без BUZZER_ENABLED
// в config.h: буззер — будущий релиз, в текущей сборке выключен.
#ifndef BUZZER_ENABLED
#define BUZZER_ENABLED 0
#endif

enum class BuzzerPhase : uint8_t {
    Idle,
    On,
    Off
};

namespace BuzzerManager {

bool init();
void triggerAlert(uint8_t repeatCount = BUZZER_REPEATS);
void triggerWifiError();
void stop();
void update();
bool isActive();

}  // namespace BuzzerManager
