#include <Arduino.h>

#include "buzzer_manager.h"
#include "../../src/buzzer_manager.cpp"

enum class TestStep : uint8_t {
    Alert,
    WaitAfterAlert,
    Wifi,
    WaitAfterWifi,
    StopMid,
    WaitAfterStop,
    Clamp,
    Done
};

static TestStep step = TestStep::Alert;
static uint32_t stepStart = 0;
static bool recallDone = false;

static void nextStep(TestStep next) {
    step = next;
    stepStart = millis();
    recallDone = false;
}

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println();
    Serial.println(F("Buzzer state machine test"));
    Serial.printf("Alert: %u Hz, %u/%u ms, repeats %u\n",
                  BUZZER_FREQUENCY_HZ, BUZZER_ON_MS, BUZZER_OFF_MS, BUZZER_REPEATS);
    Serial.printf("WiFi:  %u Hz, %u/%u ms, repeats %u\n",
                  BUZZER_WIFI_FREQUENCY_HZ, BUZZER_WIFI_ON_MS,
                  BUZZER_WIFI_OFF_MS, BUZZER_WIFI_REPEATS);

    BuzzerManager::init();
    stepStart = millis();
    Serial.println(F("triggerAlert(3)"));
    BuzzerManager::triggerAlert(3);
}

void loop() {
    BuzzerManager::update();
    uint32_t now = millis();

    switch (step) {
        case TestStep::Alert:
            if (!recallDone && now - stepStart >= 100) {
                recallDone = true;
                Serial.println(F("re-call triggerAlert(5) while active"));
                BuzzerManager::triggerAlert(5);
            }
            if (!BuzzerManager::isActive()) {
                Serial.printf("Alert done, duration %lu ms\n",
                              static_cast<unsigned long>(now - stepStart));
                nextStep(TestStep::WaitAfterAlert);
            }
            break;

        case TestStep::WaitAfterAlert:
            if (now - stepStart >= 1000) {
                Serial.println(F("triggerWifiError()"));
                BuzzerManager::triggerWifiError();
                nextStep(TestStep::Wifi);
            }
            break;

        case TestStep::Wifi:
            if (!recallDone && now - stepStart >= 50) {
                recallDone = true;
                Serial.println(F("re-call triggerWifiError() while active"));
                BuzzerManager::triggerWifiError();
            }
            if (!BuzzerManager::isActive()) {
                Serial.printf("WiFi done, duration %lu ms\n",
                              static_cast<unsigned long>(now - stepStart));
                nextStep(TestStep::WaitAfterWifi);
            }
            break;

        case TestStep::WaitAfterWifi:
            if (now - stepStart >= 1000) {
                Serial.println(F("triggerAlert(5), stop() after 300 ms"));
                BuzzerManager::triggerAlert(5);
                nextStep(TestStep::StopMid);
            }
            break;

        case TestStep::StopMid:
            if (now - stepStart >= 300) {
                BuzzerManager::stop();
                Serial.printf("stop() called, isActive=%s\n",
                              BuzzerManager::isActive() ? "true" : "false");
                nextStep(TestStep::WaitAfterStop);
            }
            break;

        case TestStep::WaitAfterStop:
            if (now - stepStart >= 500) {
                Serial.printf("after stop, isActive=%s\n",
                              BuzzerManager::isActive() ? "true" : "false");
                Serial.println(F("triggerAlert(10) -> clamp to max"));
                BuzzerManager::triggerAlert(10);
                nextStep(TestStep::Clamp);
            }
            break;

        case TestStep::Clamp:
            if (!BuzzerManager::isActive()) {
                Serial.printf("Clamped alert done, duration %lu ms\n",
                              static_cast<unsigned long>(now - stepStart));
                nextStep(TestStep::Done);
            }
            break;

        case TestStep::Done:
            break;
    }

    yield();
}
