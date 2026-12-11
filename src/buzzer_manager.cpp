#include "buzzer_manager.h"

#ifdef BUZZER_DEBUG
#define BUZZER_LOG(...) Serial.printf(__VA_ARGS__)
#else
#define BUZZER_LOG(...) do {} while (0)
#endif

namespace {

enum class Pattern : uint8_t {
    None,
    Alert,
    WifiError
};

Pattern pattern = Pattern::None;
BuzzerPhase phase = BuzzerPhase::Idle;

uint16_t frequencyHz = 0;
uint16_t onMs = 0;
uint16_t offMs = 0;
uint8_t repeatIndex = 0;
uint8_t repeatTotal = 0;
uint32_t lastPhaseMs = 0;

void startPattern(Pattern newPattern, uint16_t frequency, uint16_t onTime, uint16_t offTime, uint8_t repeats) {
    if (repeats == 0) {
        BuzzerManager::stop();
        return;
    }

    pattern = newPattern;
    frequencyHz = frequency;
    onMs = onTime;
    offMs = offTime;
    repeatIndex = 0;
    repeatTotal = repeats;
    lastPhaseMs = millis();

    BUZZER_LOG("BUZ start pattern=%u freq=%u on=%u off=%u repeats=%u at=%lu\n",
               static_cast<unsigned>(newPattern), frequency, onTime, offTime,
               repeats, static_cast<unsigned long>(lastPhaseMs));

    tone(PIN_BUZZER, frequencyHz);
    phase = BuzzerPhase::On;
}

}  // namespace

namespace BuzzerManager {

bool init() {
#if !BUZZER_ENABLED
    // Будущий релиз: пин буззера при прошивке не инициализируется.
    return false;
#endif
    pinMode(PIN_BUZZER, OUTPUT);
    noTone(PIN_BUZZER);
    digitalWrite(PIN_BUZZER, LOW);

    pattern = Pattern::None;
    phase = BuzzerPhase::Idle;
    repeatIndex = 0;
    repeatTotal = 0;
    return true;
}

void triggerAlert(uint8_t repeatCount) {
#if !BUZZER_ENABLED
    (void)repeatCount;
    return;
#endif
    if (repeatCount > BUZZER_MAX_REPEATS) {
        repeatCount = BUZZER_MAX_REPEATS;
    }
    if (repeatCount == 0) {
        stop();
        return;
    }
    if (pattern == Pattern::Alert) {
        return;
    }

    if (pattern != Pattern::None) {
        stop();
    }

    startPattern(Pattern::Alert,
                 BUZZER_FREQUENCY_HZ,
                 BUZZER_ON_MS,
                 BUZZER_OFF_MS,
                 repeatCount);
}

void triggerWifiError() {
#if !BUZZER_ENABLED
    return;
#endif
    if (pattern == Pattern::WifiError) {
        return;
    }

    if (pattern != Pattern::None) {
        stop();
    }

    uint8_t repeats = BUZZER_WIFI_REPEATS;
    if (repeats > BUZZER_MAX_REPEATS) {
        repeats = BUZZER_MAX_REPEATS;
    }

    startPattern(Pattern::WifiError,
                 BUZZER_WIFI_FREQUENCY_HZ,
                 BUZZER_WIFI_ON_MS,
                 BUZZER_WIFI_OFF_MS,
                 repeats);
}

void stop() {
#if !BUZZER_ENABLED
    return;
#endif
    noTone(PIN_BUZZER);
    digitalWrite(PIN_BUZZER, LOW);

    if (pattern != Pattern::None) {
        BUZZER_LOG("BUZ stop pattern=%u at=%lu\n",
                   static_cast<unsigned>(pattern),
                   static_cast<unsigned long>(millis()));
    }

    pattern = Pattern::None;
    phase = BuzzerPhase::Idle;
    repeatIndex = 0;
    repeatTotal = 0;
}

void update() {
#if !BUZZER_ENABLED
    return;
#endif
    if (pattern == Pattern::None || phase == BuzzerPhase::Idle) {
        return;
    }

    uint32_t now = millis();
    uint32_t elapsed = now - lastPhaseMs;

    if (phase == BuzzerPhase::On) {
        if (elapsed >= onMs) {
            noTone(PIN_BUZZER);
            if (static_cast<uint8_t>(repeatIndex + 1) < repeatTotal) {
                phase = BuzzerPhase::Off;
                lastPhaseMs = now;
                BUZZER_LOG("BUZ off idx=%u at=%lu\n",
                           repeatIndex,
                           static_cast<unsigned long>(now));
            } else {
                stop();
            }
        }
        return;
    }

    if (elapsed < offMs) {
        return;
    }

    ++repeatIndex;
    tone(PIN_BUZZER, frequencyHz);
    phase = BuzzerPhase::On;
    lastPhaseMs = now;
    BUZZER_LOG("BUZ on idx=%u at=%lu\n",
               repeatIndex,
               static_cast<unsigned long>(now));
}

bool isActive() {
#if !BUZZER_ENABLED
    return false;
#endif
    return pattern != Pattern::None;
}

}  // namespace BuzzerManager
