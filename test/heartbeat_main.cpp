#include <Arduino.h>

static uint32_t lastHeartbeatMs = 0;
static uint32_t heartbeatCount = 0;

void setup() {
    Serial.begin(115200);
    Serial.println();
    Serial.println(F("ESP8266 Host Connect Checker"));
    Serial.println(F("Stage 0: Serial heartbeat"));
    Serial.printf("Chip ID: %08X\n", ESP.getChipId());
    Serial.printf("CPU: %u MHz\n", ESP.getCpuFreqMHz());
    Serial.printf("Free heap: %u bytes\n", ESP.getFreeHeap());
    Serial.printf("Reset reason: %s\n", ESP.getResetReason().c_str());
    Serial.println(F("Heartbeat every 1 s..."));
}

void loop() {
    uint32_t now = millis();
    if (now - lastHeartbeatMs >= 1000) {
        lastHeartbeatMs = now;
        heartbeatCount++;
        Serial.printf("[%lu ms] heartbeat #%lu, uptime %lu s, heap %u\n",
                      (unsigned long)now,
                      (unsigned long)heartbeatCount,
                      (unsigned long)(now / 1000),
                      ESP.getFreeHeap());
    }
    yield();
}
