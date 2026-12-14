#include "status_led.h"

#include <sys/time.h>

#include "config.h"

// Старые конфиги без флага: по умолчанию мигание включено.
#ifndef STATUS_LED_ENABLED
#define STATUS_LED_ENABLED 1
#endif

namespace {

// Светодиод платы активный низкий: LOW — горит, HIGH — выключен.
constexpr uint8_t LED_ON_LEVEL = LOW;
constexpr uint8_t LED_OFF_LEVEL = HIGH;

// Как часто переякоривать фазу на wall-clock при живом NTP. Между
// переякорениями период идёт по millis(), поэтому вызовов gettimeofday
// всего ~2 в секунду, а дрейф фазы ограничен этим интервалом и
// часовой SNTP-коррекцией ядра.
constexpr uint32_t REANCHOR_INTERVAL_MS = 500;

uint32_t anchorMs = 0;        // millis() в момент последнего якоря
uint32_t anchorPhaseMs = 0;   // фаза внутри секунды в этот момент (0 — не было NTP)
uint32_t lastAnchorMs = 0;
bool lit = false;
bool enabled = STATUS_LED_ENABLED != 0;

void setLit(bool on) {
    if (on == lit) {
        return;
    }
    lit = on;
    digitalWrite(PIN_STATUS_LED, on ? LED_ON_LEVEL : LED_OFF_LEVEL);
}

void anchorToWallClock(uint32_t nowMs) {
    timeval tv = {};
    gettimeofday(&tv, nullptr);
    anchorPhaseMs = static_cast<uint32_t>(tv.tv_usec / 1000);
    anchorMs = nowMs;
    lastAnchorMs = nowMs;
}

}  // namespace

namespace StatusLed {

void init() {
    pinMode(PIN_STATUS_LED, OUTPUT);
    digitalWrite(PIN_STATUS_LED, LED_OFF_LEVEL);
    lit = false;
    anchorMs = millis();
    anchorPhaseMs = 0;
    // Первый же update() с живым NTP переякорится сразу, а не через интервал.
    lastAnchorMs = anchorMs - REANCHOR_INTERVAL_MS;
}

void setEnabled(bool on) {
    enabled = on;
    if (!on) {
        setLit(false);
    }
}

void update(uint32_t nowMs, bool timeSynced) {
    if (!enabled) {
        setLit(false);
        return;
    }

    if (timeSynced && static_cast<uint32_t>(nowMs - lastAnchorMs) >= REANCHOR_INTERVAL_MS) {
        anchorToWallClock(nowMs);
    }

    const uint32_t phaseMs =
        (anchorPhaseMs + static_cast<uint32_t>(nowMs - anchorMs)) % STATUS_LED_PERIOD_MS;
    setLit(phaseMs < STATUS_LED_PULSE_MS);
}

}  // namespace StatusLed
