#pragma once

// ============================================================================
// Wi-Fi — ОБЯЗАТЕЛЬНО заполнить перед сборкой
// ============================================================================
// В репозитории файл хранится как шаблон с заглушками. После первого коммита
// он добавлен в .gitignore: локальные SSID и пароль не должны попадать в Git.
// Замените "REPLACE_ME" на реальные значения перед сборкой и прошивкой.
// #ifndef позволяет переопределить значения через build_flags, не меняя файл.
#ifndef WIFI_SSID
#define WIFI_SSID "REPLACE_ME"
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD "REPLACE_ME"
#endif
#define WIFI_HOSTNAME "esp-host-checker"
#define WIFI_CONNECT_TIMEOUT_MS 15000
#define WIFI_RETRY_MIN_MS 5000
#define WIFI_RETRY_MAX_MS 60000
#define WIFI_LINK_FAILURE_THRESHOLD 2
#define WIFI_DISABLE_SLEEP true

// ============================================================================
// Target host / HTTPS
// ============================================================================
// Замените example.com на проверяемый домен. example.com оставлен как
// нейтральное значение по умолчанию, чтобы в репозитории не было личных
// доменов и чтобы прошивка собиралась «из коробки».
#define TARGET_HOST "example.com"
#define FW_VERSION "0.1.0"
#define TARGET_PORT 443
#define TARGET_PATH "/"
#define CHECK_INTERVAL_MS 60000
#define HTTP_FAILURE_THRESHOLD 2
#define HTTP_USE_HEAD true
#define HTTP_CONNECT_TIMEOUT_MS 4000
#define HTTP_READ_TIMEOUT_MS 1500
#define TLS_RX_BUFFER_SIZE 512
#define TLS_TX_BUFFER_SIZE 512
#define HTTP_OK_MIN 200
#define HTTP_OK_MAX 399
#define MIN_FREE_HEAP_BYTES 12000

// ============================================================================
// NTP
// ============================================================================
#define NTP_SERVER_1 "pool.ntp.org"
#define NTP_SERVER_2 "time.cloudflare.com"
#define TZ_INFO "MSK-3"
#define NTP_SYNC_TIMEOUT_MS 30000
#define NTP_RETRY_MS 60000

// ============================================================================
// Pins / display
// ============================================================================
#define PIN_I2C_SDA 14
#define PIN_I2C_SCL 12
#define OLED_I2C_ADDR 0x3C
#define I2C_CLOCK_HZ 400000
#define OLED_WIDTH 128
#define OLED_HEIGHT 64
#define OLED_USE_BUFFER 1
#define OLED_CONTRAST_VALUE 127
#define BOOT_SPLASH_MS 1000
#define STATUS_REFRESH_MS 60000
#define PIN_BUZZER 5

// ============================================================================
// Buzzer — будущий релиз: код сохранён, но отключён (пин не инициализируется).
// Включение: BUZZER_ENABLED 1 здесь или build flag -D BUZZER_ENABLED=1.
// ============================================================================
#ifndef BUZZER_ENABLED
#define BUZZER_ENABLED 0
#endif
#define BUZZER_FREQUENCY_HZ 2700
#define BUZZER_ON_MS 120
#define BUZZER_OFF_MS 120
#define BUZZER_REPEATS 3
#define BUZZER_MAX_REPEATS 5
#define BUZZER_ALERT_COOLDOWN_MS 300000
#define BUZZER_WIFI_FREQUENCY_HZ 1800
#define BUZZER_WIFI_ON_MS 80
#define BUZZER_WIFI_OFF_MS 160
#define BUZZER_WIFI_REPEATS 2
#define BUZZER_WIFI_COOLDOWN_MS 60000

// ============================================================================
// State persistence in EEPROM
// ============================================================================
#define STATE_STORE_ENABLED
// Периодические снимки длительности, пока NTP не синхронизирован. Смена
// статуса (авария/норма) пишется сразу. Ресурс flash ~100 тыс. циклов
// стирания сектора, поэтому фоновые записи ограничены одним часом.
#define STATE_STORE_COMMIT_INTERVAL_MS 3600000UL

// Статус при создании новой записи: 0 — «Без аварий», 1 — «Авария».
#define STATE_STORE_START_ALARM 0

// Дата и время начала отсчёта длительности — применяются, пока в EEPROM нет
// валидной записи (новое устройство или EEPROM стёрт). Задаются в UTC
// (МСК = UTC+3). Например, 1 декабря 2026, 00:00 UTC:
//   YEAR 2026, MONTH 12, DAY 1, HOUR 0, MINUTE 0, SECOND 0.
// Допустимый год — 1970…2037 (32-битный time_t).
// Все нули — начать отсчёт с нуля.
// Дата хранится вместе с записью и служит её идентификатором. При смене
// статуса точка отсчёта берётся из текущего времени и сразу сохраняется.
// Изменение даты сбрасывает счётчик один раз при следующем запуске: запись
// с другой датой считается устаревшей и заменяется новой.
#define STATE_STORE_START_YEAR 2026
#define STATE_STORE_START_MONTH 11
#define STATE_STORE_START_DAY 27
#define STATE_STORE_START_HOUR 13
#define STATE_STORE_START_MINUTE 22
#define STATE_STORE_START_SECOND 0

// ============================================================================
// Serial
// ============================================================================
#define SERIAL_BAUD 115200
