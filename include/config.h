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
#define NETWORK_FAILURE_THRESHOLD 5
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
// Фоновая загрузка под заставкой (Wi-Fi + NTP + первая проверка) ждёт
// завершения не дольше этого времени, дальше — обычный статус-экран.
#define BOOT_WAIT_TIMEOUT_MS 60000UL
#define STATUS_REFRESH_MS 60000
#define PIN_FLASH_BUTTON 0

// ============================================================================
// flash button (GPIO0), settings menu and display-off (eco) mode
// ============================================================================
// Встроенная кнопка FLASH (NodeMCU: GPIO0, замыкание на GND, INPUT_PULLUP).
// ВНИМАНИЕ: GPIO0 — boot-strap пин: при включении питания/сбросе кнопка
// должна быть отпущена, иначе ESP8266 уйдёт в download-режим прошивки.
// EncButton: клики считаются внутри BUTTON_CLICK_TIMEOUT_MS, удержание
// дольше BUTTON_HOLD_TIMEOUT_MS — событие hold.
#define BUTTON_DEBOUNCE_MS 50
#define BUTTON_CLICK_TIMEOUT_MS 500
#define BUTTON_HOLD_TIMEOUT_MS 600
// Меню настроек закрывается после этого бездействия.
#define MENU_TIMEOUT_MS 180000UL
// Eco-режим (5 кликов): проверка соединения и ресинк NTP делаются редко.
#define DISPLAY_OFF_CHECK_INTERVAL_MS 900000UL
#define DISPLAY_OFF_NTP_INTERVAL_MS 7200000UL
// В eco-режиме часы (HH:MM по центру нижнего блока) видны это окно после
// входа в eco и после каждого нажатия кнопки; дальше экран гаснет.
#define ECO_CLOCK_WINDOW_MS 60000UL
// Яркость дисплея в меню: от MIN с шагом STEP до MAX (проценты). 0% нет:
// нельзя уйти в невидимое меню.
#define BRIGHTNESS_MIN_PERCENT 10
#define BRIGHTNESS_STEP_PERCENT 10
#define BRIGHTNESS_MAX_PERCENT 100

// ============================================================================
// animation on the lower display block (y=16..63)
// ============================================================================
// Анимация нижнего блока дисплея под верхней полосой.
// ANIMATION_ON/ANIMATION_TYPE теперь только фабричный дефолт: после первой
// записи в EEPROM тип анимации выбирается в меню настроек (runtime).
// ANIMATION_ON включает анимацию: 0 — выключена (статичные экраны,
// как раньше), 1 — включена. ANIMATION_TYPE выбирает тип анимации:
// 0 — падающий снег (выбран по железу в test/snow_preview),
// 1 — глитч: случайные прямоугольники с инверсией пикселей под
// ними (выбран по железу в test/glitch_preview_size и
// test/glitch_preview_timing). Параметры анимаций заданы
// константами в src/display_manager.cpp. Анимации взаимоисключаю-
// щие: работает только выбранный тип. Глитч требует OLED_USE_BUFFER.
#define ANIMATION_ON 1
#define ANIMATION_TYPE 1

// ============================================================================
// build-in led blinking
// ============================================================================
// Встроенный светодиод платы (GPIO2/D4, активный низкий уровень;
// инверсия учитывается в src/status_led.cpp).
// STATUS_LED_ENABLED: фабричный дефолт — 1 мигание включено, 0 выключено;
// дальше переключается в меню настроек и хранится в EEPROM.
#ifndef STATUS_LED_ENABLED
#define STATUS_LED_ENABLED 1
#endif
#define PIN_STATUS_LED 2
#define STATUS_LED_PERIOD_MS 1000UL
#define STATUS_LED_PULSE_MS 10UL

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
