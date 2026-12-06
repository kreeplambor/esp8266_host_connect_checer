#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <WiFiClientSecureBearSSL.h>

#include "config.h"

static void runGet(const char* label, const char* host, const char* path, int rxSize) {
    BearSSL::WiFiClientSecureCtx client;
    client.setInsecure();
    client.setBufferSizes(rxSize, TLS_TX_BUFFER_SIZE);
    client.setTimeout(HTTP_CONNECT_TIMEOUT_MS);

    char request[224];
    snprintf(request, sizeof(request),
             "GET %s HTTP/1.1\r\n"
             "Host: %s\r\n"
             "Connection: close\r\n"
             "User-Agent: ESP8266HostChecker/0.1\r\n"
             "\r\n",
             path, host);

    Serial.printf("\n=== %s (rx=%d) ===\n", label, rxSize);
    uint32_t t0 = millis();
    if (!client.connect(host, 443)) {
        Serial.printf("connect failed after %lu ms\n", millis() - t0);
        client.stop();
        return;
    }
    client.print(request);

    client.setTimeout(HTTP_READ_TIMEOUT_MS);
    char line[96] = {};
    uint32_t start = millis();
    size_t len = client.readBytesUntil('\n', line, sizeof(line) - 1);
    line[len] = '\0';
    Serial.printf("first line after %lu ms, len=%u: %s heap=%u\n",
                  millis() - start, static_cast<unsigned>(len), line, ESP.getFreeHeap());
    if (len == 0) {
        char err[128];
        client.getLastSSLError(err, sizeof(err));
        Serial.printf("sslError=\"%s\"\n", err);
    }
    client.stop();
}

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println();
    Serial.println(F("TLS buffer experiment"));

    WiFi.mode(WIFI_STA);
    WiFi.hostname(WIFI_HOSTNAME);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
        delay(100);
    }
    Serial.printf("wifi=%d ip=%s heap=%u\n",
                  WiFi.status(), WiFi.localIP().toString().c_str(), ESP.getFreeHeap());
    if (WiFi.status() != WL_CONNECTED) {
        return;
    }

    runGet("example.com GET", "example.com", "/", 512);
    runGet("example.com GET", "example.com", "/", 1024);
    runGet("example.com GET", "example.com", "/", 2048);
    runGet("example.com GET", "example.com", "/", 4096);
    runGet("httpbin GET", "httpbin.org", "/status/200", 512);
}

void loop() {
    delay(1000);
}
