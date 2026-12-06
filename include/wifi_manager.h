#pragma once

#include <Arduino.h>
#include <IPAddress.h>

enum class WifiState : uint8_t {
    Idle,
    Connecting,
    Connected,
    RetryWait
};

struct WifiInfo {
    WifiState state;
    IPAddress ip;
    int8_t rssi;
    uint8_t retryCount;
    uint32_t stateSinceMs;
    char ssid[33];
};

namespace WifiManager {

void init();
void update();
bool isConnected();
WifiState state();
const WifiInfo& info();
void requestReconnect();
const char* stateToString(WifiState state);

#ifdef APP_TEST_HOOKS
void setTestSsid(const char* ssid);
#endif

}  // namespace WifiManager
