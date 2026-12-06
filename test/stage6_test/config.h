#pragma once

#include "../../include/config.h"

// Local test overrides: LAN HTTPS server, short intervals for scenario tests.
// IP компьютера с тестовым сервером можно переопределить build flag:
//   -D TEST_TARGET_HOST='"192.168.1.42"'
#ifndef TEST_TARGET_HOST
#define TEST_TARGET_HOST "192.168.1.3"
#endif
#undef TARGET_HOST
#define TARGET_HOST TEST_TARGET_HOST

#undef TARGET_PORT
#define TARGET_PORT 8443

#undef TARGET_PATH
#define TARGET_PATH "/check"

#undef CHECK_INTERVAL_MS
#define CHECK_INTERVAL_MS 8000

#undef STATUS_REFRESH_MS
#define STATUS_REFRESH_MS 5000

#undef BUZZER_ALERT_COOLDOWN_MS
#define BUZZER_ALERT_COOLDOWN_MS 20000

#undef BUZZER_WIFI_COOLDOWN_MS
#define BUZZER_WIFI_COOLDOWN_MS 8000

#undef HTTP_READ_TIMEOUT_MS
#define HTTP_READ_TIMEOUT_MS 3000

// Persistence for the tests: write on the next loop after a status change.
#undef STATE_STORE_COMMIT_INTERVAL_MS
#define STATE_STORE_COMMIT_INTERVAL_MS 1000UL

// Tests always start with a zero anchor, regardless of the production date.
#undef STATE_STORE_START_YEAR
#undef STATE_STORE_START_MONTH
#undef STATE_STORE_START_DAY
#undef STATE_STORE_START_HOUR
#undef STATE_STORE_START_MINUTE
#undef STATE_STORE_START_SECOND
#define STATE_STORE_START_YEAR 0
#define STATE_STORE_START_MONTH 0
#define STATE_STORE_START_DAY 0
#define STATE_STORE_START_HOUR 0
#define STATE_STORE_START_MINUTE 0
#define STATE_STORE_START_SECOND 0

#undef STATE_STORE_START_ALARM
#define STATE_STORE_START_ALARM 0

#ifdef TEST_WIFI_FAIL
// Stage 6 negative Wi-Fi test: no AP with this name, short connect timeout.
#undef WIFI_SSID
#define WIFI_SSID "stage6-no-such-ap"
#undef WIFI_CONNECT_TIMEOUT_MS
#define WIFI_CONNECT_TIMEOUT_MS 6000
#endif
