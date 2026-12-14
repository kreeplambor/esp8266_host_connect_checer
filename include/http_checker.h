#pragma once

#include <Arduino.h>

enum class CheckError : uint8_t {
    None,
    NoWifi,
    LowMemory,
    ConnectFailed,
    Timeout,
    BadResponse
};

enum class CheckOutcome : uint8_t {
    Never,
    Healthy,
    HttpError,
    NetworkError
};

struct CheckResult {
    CheckOutcome outcome;
    bool transportOk;
    bool healthy;
    int16_t httpCode;
    uint32_t responseTimeMs;
    uint32_t checkedAtMs;
    CheckError error;
};

enum class CheckStage : uint8_t {
    Preparing,
    Connecting,
    Sending,
    Waiting,
    ResponseReceived
};

using CheckProgressCallback = void (*)(CheckStage stage);

namespace HttpChecker {

void init();
CheckResult check(CheckProgressCallback callback = nullptr);
const char* errorToString(CheckError error);

#ifdef HTTP_TESTING
CheckResult checkUrl(const char* host, uint16_t port, const char* path, bool useHead,
                     CheckProgressCallback callback = nullptr);
#endif

}  // namespace HttpChecker
