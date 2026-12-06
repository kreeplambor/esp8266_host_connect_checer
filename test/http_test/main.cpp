#include <Arduino.h>
#include <ESP8266WiFi.h>

#include "config.h"
#include "wifi_manager.h"
#include "http_checker.h"

struct TestCase {
    const char* label;
    const char* host;
    uint16_t port;
    const char* path;
    bool useHead;
};

static const TestCase cases[] = {
    {"200", "example.com", 443, "/", true},
    {"301", "httpbin.org", 443, "/status/301", true},
    {"404", "httpbin.org", 443, "/status/404", true},
    {"500", "httpbin.org", 443, "/status/500", true},
    {"get", "httpbin.org", 443, "/status/200", false},
    {"dns", "nonexistent.invalid", 443, "/", true},
    {"timeout", "10.255.255.1", 443, "/", true},
};

enum class Phase : uint8_t {
    WaitWifi,
    Cases,
    Heap,
    Done
};

static Phase phase = Phase::WaitWifi;
static uint32_t nextActionMs = 0;
static uint32_t caseIndex = 0;
static uint32_t heapIndex = 0;
static uint32_t heapStart = 0;
static uint32_t heapMin = 0xFFFFFFFF;
static uint32_t heapEnd = 0;

static const char* outcomeToString(CheckOutcome outcome) {
    switch (outcome) {
        case CheckOutcome::Never: return "Never";
        case CheckOutcome::Healthy: return "Healthy";
        case CheckOutcome::HttpError: return "HttpError";
        case CheckOutcome::NetworkError: return "NetworkError";
        default: return "Unknown";
    }
}

static void printResult(const char* label, const CheckResult& result) {
    Serial.printf("%s outcome=%s code=%d transport=%d healthy=%d time=%lu error=%s heap=%u\n",
                  label,
                  outcomeToString(result.outcome),
                  result.httpCode,
                  result.transportOk ? 1 : 0,
                  result.healthy ? 1 : 0,
                  static_cast<unsigned long>(result.responseTimeMs),
                  HttpChecker::errorToString(result.error),
                  ESP.getFreeHeap());
}

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println();
    Serial.println(F("HTTP checker test"));
    Serial.printf("heapMinFree=%u connectTimeout=%u readTimeout=%u\n",
                  MIN_FREE_HEAP_BYTES, HTTP_CONNECT_TIMEOUT_MS, HTTP_READ_TIMEOUT_MS);

    HttpChecker::init();

    CheckResult noWifi = HttpChecker::checkUrl("example.com", 443, "/", true);
    printResult("NOWIFI", noWifi);

    WifiManager::init();
}

void loop() {
    WifiManager::update();

    if (!WifiManager::isConnected()) {
        return;
    }

    uint32_t now = millis();

    if (phase == Phase::WaitWifi) {
        heapStart = ESP.getFreeHeap();
        heapMin = heapStart;
        Serial.printf("WiFi connected, heapStart=%u\n", heapStart);
        phase = Phase::Cases;
        nextActionMs = now + 1000;
        return;
    }

    if (phase == Phase::Cases) {
        if (static_cast<int32_t>(now - nextActionMs) < 0) {
            return;
        }

        const TestCase& test = cases[caseIndex];
        const uint32_t before = ESP.getFreeHeap();
        if (before < heapMin) {
            heapMin = before;
        }

        Serial.printf("CASE %s %s%s %s\n",
                      test.label, test.host, test.path,
                      test.useHead ? "HEAD" : "GET");
        CheckResult result = HttpChecker::checkUrl(test.host, test.port, test.path, test.useHead);
        printResult("  RESULT", result);

        const uint32_t after = ESP.getFreeHeap();
        if (after < heapMin) {
            heapMin = after;
        }

        ++caseIndex;
        nextActionMs = millis() + 2000;
        if (caseIndex >= sizeof(cases) / sizeof(cases[0])) {
            phase = Phase::Heap;
            heapEnd = after;
            Serial.printf("Starting 20 heap checks, heap=%u\n", heapEnd);
            nextActionMs = millis() + 1000;
        }
        return;
    }

    if (phase == Phase::Heap) {
        if (static_cast<int32_t>(now - nextActionMs) < 0) {
            return;
        }

        const uint32_t before = ESP.getFreeHeap();
        if (before < heapMin) {
            heapMin = before;
        }

        CheckResult result = HttpChecker::checkUrl("example.com", 443, "/", true);
        const uint32_t after = ESP.getFreeHeap();
        if (after < heapMin) {
            heapMin = after;
        }

        ++heapIndex;
        Serial.printf("HEAP %u/%u before=%u after=%u code=%d time=%lu\n",
                      heapIndex, 20u, before, after,
                      result.httpCode,
                      static_cast<unsigned long>(result.responseTimeMs));

        if (heapIndex >= 20) {
            heapEnd = ESP.getFreeHeap();
            if (heapEnd < heapMin) {
                heapMin = heapEnd;
            }
            Serial.printf("DONE heapStart=%u heapEnd=%u heapMin=%u delta=%ld\n",
                          heapStart, heapEnd, heapMin,
                          static_cast<long>(heapEnd) - static_cast<long>(heapStart));
            phase = Phase::Done;
            return;
        }

        nextActionMs = millis() + 1000;
        return;
    }

    yield();
}
