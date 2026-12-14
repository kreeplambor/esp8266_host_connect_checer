#include "http_checker.h"

#include <ESP8266WiFi.h>
#include <WiFiClientSecureBearSSL.h>

#include "config.h"

#ifdef HTTP_DEBUG
#define HTTP_LOG(...) Serial.printf(__VA_ARGS__)
#else
#define HTTP_LOG(...) do {} while (0)
#endif

namespace {

BearSSL::WiFiClientSecureCtx client;

void notifyStage(CheckProgressCallback callback, CheckStage stage) {
    if (callback) callback(stage);
}

void configureClient() {
    client.setInsecure();
    client.setBufferSizes(TLS_RX_BUFFER_SIZE, TLS_TX_BUFFER_SIZE);
    client.setTimeout(HTTP_CONNECT_TIMEOUT_MS);
}

CheckResult performCheck(const char* host, uint16_t port, const char* path, bool useHead,
                         CheckProgressCallback callback) {
    notifyStage(callback, CheckStage::Preparing);
    const uint32_t checkedAtMs = millis();
    CheckResult result = {};
    result.outcome = CheckOutcome::Never;
    result.transportOk = false;
    result.healthy = false;
    result.httpCode = 0;
    result.responseTimeMs = 0;
    result.checkedAtMs = checkedAtMs;
    result.error = CheckError::None;

    if (WiFi.status() != WL_CONNECTED) {
        result.outcome = CheckOutcome::NetworkError;
        result.error = CheckError::NoWifi;
        HTTP_LOG("HTTP skip: no wifi\n");
        return result;
    }

    const uint32_t freeHeap = ESP.getFreeHeap();
    if (freeHeap < MIN_FREE_HEAP_BYTES) {
        result.outcome = CheckOutcome::NetworkError;
        result.error = CheckError::LowMemory;
        HTTP_LOG("HTTP skip: low heap %u < %u\n", freeHeap, MIN_FREE_HEAP_BYTES);
        return result;
    }

    client.stop();
    configureClient();

    char request[256];
    const char* method = useHead ? "HEAD" : "GET";
    int requestLen = snprintf(request, sizeof(request),
                              "%s %s HTTP/1.1\r\n"
                              "Host: %s\r\n"
                              "Connection: close\r\n"
                              "User-Agent: ESP8266HostChecker/%s\r\n"
                              "\r\n",
                              method, path, host, FW_VERSION);
    if (requestLen <= 0 || static_cast<size_t>(requestLen) >= sizeof(request)) {
        client.stop();
        result.outcome = CheckOutcome::NetworkError;
        result.error = CheckError::BadResponse;
        HTTP_LOG("HTTP error: request does not fit buffer\n");
        return result;
    }

    HTTP_LOG("HTTP check: %s https://%s%s heap=%u\n",
             method, host, path, freeHeap);

    const uint32_t startMs = millis();
    notifyStage(callback, CheckStage::Connecting);
    if (!client.connect(host, port)) {
        const uint32_t elapsed = millis() - startMs;
        client.stop();
        result.outcome = CheckOutcome::NetworkError;
        result.error = (elapsed >= HTTP_CONNECT_TIMEOUT_MS) ? CheckError::Timeout
                                                            : CheckError::ConnectFailed;
        result.responseTimeMs = elapsed;
        HTTP_LOG("HTTP connect failed: %s after %lu ms\n",
                 HttpChecker::errorToString(result.error),
                 static_cast<unsigned long>(elapsed));
        return result;
    }

    notifyStage(callback, CheckStage::Sending);
    if (client.print(request) != static_cast<size_t>(requestLen)) {
        client.stop();
        result.outcome = CheckOutcome::NetworkError;
        result.error = CheckError::ConnectFailed;
        result.responseTimeMs = millis() - startMs;
        HTTP_LOG("HTTP send failed after %lu ms\n",
                 static_cast<unsigned long>(result.responseTimeMs));
        return result;
    }

    notifyStage(callback, CheckStage::Waiting);
    client.setTimeout(HTTP_READ_TIMEOUT_MS);

    char line[96] = {};
    size_t length = client.readBytesUntil('\n', line, sizeof(line) - 1);
    while (length > 0 && (line[length - 1] == '\r' || line[length - 1] == '\n')) {
        line[--length] = '\0';
    }
    line[length] = '\0';

    result.responseTimeMs = millis() - startMs;
    notifyStage(callback, CheckStage::ResponseReceived);

    bool parsed = false;
    int32_t httpCode = 0;
    if (length > 5 && strncmp(line, "HTTP/", 5) == 0) {
        const char* space = strchr(line, ' ');
        if (space != nullptr) {
            char* end = nullptr;
            long value = strtol(space + 1, &end, 10);
            if (end != space + 1 && value >= 100 && value <= 599) {
                httpCode = value;
                parsed = true;
            }
        }
    }

    client.stop();

    if (!parsed) {
        result.outcome = CheckOutcome::NetworkError;
        result.error = CheckError::BadResponse;
        HTTP_LOG("HTTP bad response after %lu ms: \"%s\"\n",
                 static_cast<unsigned long>(result.responseTimeMs), line);
        return result;
    }

    result.transportOk = true;
    result.httpCode = static_cast<int16_t>(httpCode);
    result.healthy = httpCode >= HTTP_OK_MIN && httpCode <= HTTP_OK_MAX;
    result.outcome = result.healthy ? CheckOutcome::Healthy : CheckOutcome::HttpError;
    result.error = CheckError::None;

    HTTP_LOG("HTTP status %ld: %s after %lu ms\n",
             static_cast<long>(httpCode),
             result.healthy ? "healthy" : "http error",
             static_cast<unsigned long>(result.responseTimeMs));
    return result;
}

}  // namespace

namespace HttpChecker {

void init() {
    client.stop();
    configureClient();
    HTTP_LOG("HTTP init: rx=%u tx=%u connectTimeout=%u readTimeout=%u\n",
             TLS_RX_BUFFER_SIZE, TLS_TX_BUFFER_SIZE,
             HTTP_CONNECT_TIMEOUT_MS, HTTP_READ_TIMEOUT_MS);
}

CheckResult check(CheckProgressCallback callback) {
    return performCheck(TARGET_HOST, TARGET_PORT, TARGET_PATH, HTTP_USE_HEAD, callback);
}

#ifdef HTTP_TESTING
CheckResult checkUrl(const char* host, uint16_t port, const char* path, bool useHead,
                     CheckProgressCallback callback) {
    return performCheck(host, port, path, useHead, callback);
}
#endif

const char* errorToString(CheckError error) {
    switch (error) {
        case CheckError::None: return "None";
        case CheckError::NoWifi: return "NoWifi";
        case CheckError::LowMemory: return "LowMemory";
        case CheckError::ConnectFailed: return "ConnectFailed";
        case CheckError::Timeout: return "Timeout";
        case CheckError::BadResponse: return "BadResponse";
        default: return "Unknown";
    }
}

}  // namespace HttpChecker
