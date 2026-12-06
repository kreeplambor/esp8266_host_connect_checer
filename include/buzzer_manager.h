#pragma once

#include <Arduino.h>

#include "config.h"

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
