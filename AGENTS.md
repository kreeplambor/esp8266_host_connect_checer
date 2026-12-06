# AGENTS.md

## Контекст
- Прошивка ESP8266 (HW-364A / NodeMCU v3, SSD1306 128×64): Wi-Fi → NTP → HTTPS-проверка домена → OLED → буззер.
- `plan.md` — главный источник требований. Этапы 0–6 реализованы и проверены, этап 7 (надёжность/приёмка) не закрыт.
- Пользователь ведёт работу по этапам: перед следующим этапом или крупным рефакторингом нужно подтверждение; результаты и чек-листы обновлять в `plan.md`. Общение — по-русски.
- Все настройки (Wi-Fi, `TARGET_HOST/PORT/PATH`, тайминги, пины) — только в `include/config.h`; в модулях не хардкодить.
- `include/config.h` хранится в репозитории как шаблон с `"REPLACE_ME"` и добавлен в `.gitignore`. Локальные реальные SSID/пароль не коммитить. Для уже отслеживаемого файла Git игнорирует `.gitignore`, поэтому локально используется `git update-index --skip-worktree include/config.h`. Перед `git add/commit/push` проверить историю на секреты; GitHub-репозиторий публичный.
- Исходники и строки UI — UTF-8 (кириллица, `ё`); не перекодировать в cp1251.

## Сборка и прошивка (Windows)
- `pio` не в PATH; использовать `$env:USERPROFILE\.platformio\penv\Scripts\pio.exe`.
- Перед PIO/Python: `$env:PYTHONIOENCODING='utf-8'`, иначе UnicodeEncodeError на кириллице.
- Текущая плата — COM3 (CH340). Проверить: `& $pio device list`.

```powershell
$pio = "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe"
$py  = "$env:USERPROFILE\.platformio\penv\Scripts\python.exe"
$env:PYTHONIOENCODING = "utf-8"

& $pio run
& $pio run -t upload --upload-port COM3
& $pio device monitor -p COM3 -b 115200
```

- Стек: PlatformIO `espressif8266@4.2.1` (Arduino core 3.1.2), `GyverOLED@1.6.4`. Версии зафиксированы во всех `platformio.ini`; обновлять только с проверкой на железе.
- При сбоях загрузки CH340 снизить `upload_speed` в `platformio.ini` (921600 → 460800/115200).

## Тесты Stage 6
- Использовать PlatformIO Python (`$py`): в нём есть pyserial 3.5; системный Python 3.13 — без pyserial. Для локального HTTPS-сервера нужен `cryptography` (`test/requirements.txt`); при необходимости установить: `& $py -m pip install -r test/requirements.txt`.
- Сервер: `& $py test/stage6_test/server/server.py` из корня репозитория. Слушает `0.0.0.0:8443`, сертификат самоподписанный (прошивка использует `setInsecure()`). Если `cert.pem`/`key.pem` нет, сервер сам вызовет `generate_cert.py`. Ключ и сертификат в `.gitignore`. После тестов остановить.
- `test/stage6_test/config.h` указывает на `192.168.1.3:8443`; ПК и плата должны быть в одной LAN. При смене IP ПК обновить конфиг.
- Режим сервера — `test/stage6_test/server/code.txt`: `200`, `404`, `close` (обрыв TLS → `BadResponse`), `hang` (задержка → timeout).
- Драйверы (закрыть Serial Monitor; запускать по одному, они сами перезагружают плату через RTS):
  - `driver.py COM3` — полный сценарий Stage 6.
  - `watchdog_test.py COM3` — две transport-ошибки при подключённом Wi-Fi.
  - `wifi_outage.py COM3 [секунды]` — недоступный SSID и восстановление.
  - `alarm_outage_test.py COM3` — активная авария переживает 90-секундный обрыв.
  - `persist_test.py COM3` — статус и счётчик после сброса (стирание EEPROM, авария, восстановление).
  - `capture.py COM3 [секунды]` — только лог загрузки.
- Тестовая сборка: `& $pio run -d test/stage6_test -e stage6_test -t upload --upload-port COM3`; негативный Wi-Fi: `-e stage6_wifi_error`.
- Тестовый проект компилирует `app_main.cpp` → `../../src/main.cpp`; `*_impl.cpp` и заголовки включают production-файлы, `test/stage6_test/config.h` переопределяет константы. Новый production-модуль требует wrapper-файлов `.cpp`/`.h` в тестовом проекте.
- Хуки только с `APP_TEST_HOOKS`: `d` — `WiFi.disconnect()`, `x` — недоступный SSID, `y` — вернуть SSID, `p` — записать состояние в EEPROM, `e` — стереть EEPROM, `r` — стереть и перезагрузиться, `s` — показать запись, `?` — состояние/heap.
- `APP_DEBUG` включает `[STATE]`, `[UI]`, `[BUZ]`; в production этих строк нет.
- CI `.github/workflows/build.yml` собирает production и `stage6_test`, проверяет Python-скрипты. Hardware-тесты в CI не запускаются.

## Архитектура и инварианты
- `main.cpp` — единственное место решений о состоянии, аварии и звуке; модули отвечают только за свою область.
- `loop()`: `WifiManager::update()` → `TimeManager::update()` → `handleState()` → `BuzzerManager::update()` → `yield()`. Всё на `millis()`; `delay()` в основном цикле запрещён. `HttpChecker::check()` блокирует цикл только в состоянии `Checking`.
- **Не оставлять `Checking` после сетевой ошибки.** `raiseAlarm()` не меняет состояние при уже активной аварии, поэтому после него нужен `setState(Idle)` (или `Alert`, если звук стартовал). Иначе проверки и Wi-Fi-восстановление встают до перезагрузки.
- Watchdog: 2 подряд transport-ошибки при `WL_CONNECTED` (кроме `LowMemory`) → `WifiManager::requestReconnect()`. Счётчик сбрасывается на любой транспортный ответ (включая 4xx/5xx), новом подключении и входе в `WifiError`; `LowMemory` не считать.
- `WifiManager::startConnection()` обязан делать `WiFi.disconnect(false)` перед `WiFi.begin()` — иначе после долгого обрыва SDK залипает. Попытки не прекращаются; backoff 5→60 с, максимальная пауза ~75 с (15 с попытка + 60 с).
- Политика аварии: сетевая ошибка — сразу; 4xx/5xx — только 2 подряд при `transportOk`; активная авария снимается только 2xx/3xx; одиночный 4xx при активной аварии не снимает. Потеря Wi-Fi останавливает звук, но не сбрасывает аварию.
- `statusDurationMs` считается накоплением `millis()` в `loop()`; не использовать `time()`/NTP и не сбрасывать при синхронизации NTP.
- Статус и счётчик переживают перезагрузку и потерю питания: `src/state_store.cpp` хранит две копии по 32 байта в EEPROM (magic/version/crc32). RTC-память не использовать — она не переживает потерю питания. Если NTP синхронизирован, длительность = `time(nullptr) - statusSinceEpoch` (время без питания входит); иначе продолжается сохранённый снимок. Смена статуса пишется сразу; фоновый снимок без NTP — не чаще `STATE_STORE_COMMIT_INTERVAL_MS` (1 ч). При первом запуске без валидной записи, а также после изменения `STATE_STORE_START_*`, статус берётся из `STATE_STORE_START_ALARM`, точка отсчёта — из config (UTC), запись пересоздаётся.

## HTTPS/TLS
- Один статический `BearSSL::WiFiClientSecureCtx`, `setInsecure()`, HEAD по умолчанию, читается только статусная строка (96 Б); без тела, редиректов и `String`. Буферы фиксированные, `snprintf`.
- `HTTP_CONNECT_TIMEOUT_MS` ограничивает только TCP. В core 3.1.2 TLS-хендшейк зашит ~15 с; цикл может блокироваться до 15 с.
- `TLS_RX_BUFFER_SIZE=512`: GET-фолбэк проходит только если первая TLS-запись ≤512 Б, иначе `BadResponse`. Штатный путь — HEAD; поднимать буферы только с проверкой heap.

## Дисплей и железо
- SSD1306 128×64, адрес `0x3C`, SDA=14 (D5), SCL=12 (D6); буззер D1/GPIO5 (сейчас не подключён).
- Обязательно `oled.init(PIN_I2C_SDA, PIN_I2C_SCL)`, затем `Wire.setClock(I2C_CLOCK_HZ)`. Вызов `oled.init()` без пинов переинициализирует I2C на GPIO4/5 и ломает дисплей.
- Правая колонка — максимум 10 символов scale 1; хост, HTTP-код, latency и время последней проверки на OLED не выводить (только Serial). `OLED_BUFFER` выбран; обновлять экран по событиям/раз в минуту.
- Финальные bitmap 64×48 из `maket.vc`/`maket_host-error.vc` ещё не утверждены; текущие иконки — временные. Буззер не установлен: слуховые и транзисторные тесты не закрыты.

## Текущее состояние
- Stage 7 не закрыт: 24-часовой прогон, heap/reset/WDT, 100+ циклов reconnect/check, NTP после ребута, переходы длительности, отсутствие бесконечного писка, фиксация версий.
- После тестовой прошивки возвращать production: `& $pio run -t upload --upload-port COM3`.
