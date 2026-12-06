#include <Arduino.h>
#include <ESP8266WiFi.h>

#include "config.h"

static void probe(const char* host, uint16_t port) {
    WiFiClient client;
    client.setTimeout(4000);
    Serial.printf("probe %s:%u ...\n", host, port);
    uint32_t start = millis();
    int ok = client.connect(host, port);
    uint32_t elapsed = millis() - start;
    Serial.printf("  connect=%d after %lu ms (timeout=%lu)\n",
                  ok, static_cast<unsigned long>(elapsed),
                  static_cast<unsigned long>(client.getTimeout()));
    if (ok) {
        client.print("GET / HTTP/1.0\r\n\r\n");
        char line[64] = {};
        size_t len = client.readBytesUntil('\n', line, sizeof(line) - 1);
        Serial.printf("  first line len=%u: %s\n", static_cast<unsigned>(len), line);
    }
    client.stop();
}

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println();
    Serial.println(F("TCP probe"));

    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
        delay(100);
    }
    Serial.printf("wifi=%d ip=%s gw=%s\n",
                  WiFi.status(), WiFi.localIP().toString().c_str(),
                  WiFi.gatewayIP().toString().c_str());
    if (WiFi.status() != WL_CONNECTED) {
        return;
    }

    probe("192.168.1.3", 8443);
    probe("192.168.1.3", 8080);
    probe("192.168.1.1", 80);
}

void loop() {
    delay(1000);
}
