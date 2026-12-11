<p align="right">русский | <a href="README-EN.md">english</a></p>

# ESP8266 Host Connect Checker

## Описание проекта

Прошивка для ESP8266, которая проверяет доступность заданного HTTPS-хоста и
показывает результат на OLED-дисплее 128×64.

Устройство:

- подключается к Wi-Fi в режиме station и автоматически переподключается при
  потере сети;
- синхронизирует время по NTP;
- периодически отправляет HEAD-запрос к целевому домену и читает HTTP-код
  ответа;
- показывает на экране Wi-Fi, текущее время, уровень RSSI, статус
  «Без аварий»/«Авария» и длительность статуса;
- сохраняет статус и счётчик длительности в EEPROM: после перезагрузки и
  потери питания отсчёт продолжается, а не начинается с нуля;
- выводит диагностику в Serial: причину рестарта, состояние Wi-Fi, NTP,
  HTTP-код, время отклика и свободный heap.

Одиночный ответ 4xx/5xx считается предупреждением (без аварии). Активная
авария снимается только после успешного ответа 2xx/3xx. Потеря Wi-Fi не
сбрасывает активную аварию.

TLS-сертификат не проверяется (`setInsecure()`): прошивка показывает
доступность хоста, а не безопасность соединения.

## Быстрый старт

1. Установите [PlatformIO](https://platformio.org/) (IDE или Core).
2. Заполните `include/config.h`:

   ```c
   #define WIFI_SSID "ваша_сеть"
   #define WIFI_PASSWORD "ваш_пароль"
   #define TARGET_HOST "example.com"   // или свой домен
   ```

   При первом запуске также задайте дату/время начала отсчёта в
   `STATE_STORE_START_*` (UTC, год 1970–2037). Все нули — отсчёт с нуля.
3. Соберите и прошейте:

   ```bash
   pio run
   pio run -t upload --upload-port COM3
   pio device monitor -p COM3 -b 115200
   ```

Если `pio` не в PATH, используйте полный путь к `pio.exe` (например,
`C:\Users\<user>\.platformio\penv\Scripts\pio.exe`). `COM3` — порт на вашей
машине; замените его на свой.

### Локальные настройки и Git

`include/config.h` хранится в репозитории как шаблон с заглушками
`"REPLACE_ME"`. После первого коммита файл добавлен в `.gitignore`, чтобы
реальные SSID и пароль не публиковались.

Git не игнорирует изменения уже отслеживаемого файла, поэтому для локальной
защиты выполните один раз:

```bash
git update-index --skip-worktree include/config.h
```

Перед изменением самого шаблона в репозитории снимите флаг:

```bash
git update-index --no-skip-worktree include/config.h
```

## Статус

Этапы 0–6 реализованы и проверены на железе. Этап 7 (надёжность и приёмка)
ещё не закрыт: остаются 24-часовой прогон, 100+ циклов reconnect/check,
реальная потеря питания и утверждение финальных bitmap. Подробности и
чек-лист ведутся локально в `plan.md`; служебные файлы агента в репозиторий
не входят.

Звуковой сигнализации в этой ветке нет: код буззера удалён из основной
ветки и сохранён на ветке `add_buzzer_function`.

## Ветки

- **`test`** — основная (default) ветка репозитория. Здесь актуальная
  прошивка: Wi-Fi → NTP → HTTPS-проверка → OLED → EEPROM, без кода буззера.
  Основная разработка ведётся именно тут.
- **`add_buzzer_function`** — отдельная ветка будущего релиза со звуковой
  сигнализацией. Весь код буззера (модуль `buzzer_manager`, `test/buzzer_test`,
  параметры `BUZZER_*`) сохранён там, в основную ветку не влита; в той ветке
  буззер по умолчанию отключён флагом `BUZZER_ENABLED 0`. Возвращать в
  основную ветку планируется портированием при реализации звука.

## Зависимости и версии

- [PlatformIO](https://platformio.org/) — сборка и загрузка.
- Платформа `espressif8266@4.2.1` (Arduino core 3.1.2).
- Библиотека [GyverOLED](https://github.com/GyverLibs/GyverOLED) `1.6.4` —
  драйвер SSD1306 и встроенный шрифт с кириллицей.
- Встроенные в Arduino core ESP8266: `ESP8266WiFi`, `BearSSL`, `Wire`,
  SNTP/time API, `EEPROM`.
- Python 3 и `pyserial` — только для тестовых сценариев. Для локального
  HTTPS-сервера также нужен `cryptography`.

Версии платформы и библиотеки зафиксированы в `platformio.ini`; обновляйте их
осознанно и перепроверяйте прошивку на железе.

## Плата и подключение

- **HW-364A / NodeMCU v3** на ESP8266 (совместима с `board = nodemcuv2`).
- USB-UART: **CH340**, порт `COM3` на машине разработки.
- Питание и логика: **3.3 В**.
- Дисплей: **SSD1306 128×64**, I2C, адрес `0x3C`.
- Подключение дисплея: SDA — D5 (GPIO14), SCL — D6 (GPIO12).

## Необходимые компоненты

- Плата HW-364A / NodeMCU v3 (ESP8266).
- OLED-дисплей SSD1306 128×64 с I2C.
- Соединительные провода, макетная плата, USB-кабель.
- Сеть Wi-Fi 2.4 ГГц с доступом в интернет (DNS, NTP и HTTPS).
- Компьютер с USB и PlatformIO.

## Настройки

Все параметры находятся в `include/config.h`. Основные:

| Параметр | Назначение |
|----------|------------|
| `WIFI_SSID`, `WIFI_PASSWORD` | Обязательно заполнить; в шаблоне — `"REPLACE_ME"` |
| `TARGET_HOST`, `TARGET_PORT`, `TARGET_PATH` | Проверяемый хост; по умолчанию `example.com:443/` |
| `CHECK_INTERVAL_MS` | Интервал проверок (по умолчанию 60 с) |
| `HTTP_FAILURE_THRESHOLD` | Сколько 4xx/5xx подряд считаются аварией (2) |
| `STATE_STORE_START_ALARM` | Статус при создании новой записи: 0 — норма, 1 — авария |
| `STATE_STORE_START_*` | Дата/время начала отсчёта (UTC) при пустой EEPROM |
| `PIN_I2C_SDA`, `PIN_I2C_SCL` | Пины I2C для OLED |

## Сохранение статуса

`src/state_store.cpp` хранит две копии записи по 32 байта в EEPROM
(`magic`, `version`, `flags`, `statusSinceEpoch`, `durationSec`, `seq`,
`seedEpoch`, `crc32`). Запись идёт по очереди: если питание пропадёт во время
`commit()`, при старте останется предыдущая целая копия.

- При смене статуса точка отсчёта сбрасывается на текущее время и запись
  сохраняется сразу.
- Если NTP синхронизирован, длительность = `time(nullptr) - statusSinceEpoch`;
  время без питания входит в счётчик.
- Без NTP используется сохранённый снимок; фоновые снимки — не чаще
  `STATE_STORE_COMMIT_INTERVAL_MS` (1 час), чтобы не изнашивать flash.
- Дата из `STATE_STORE_START_*` хранится в записи как `seedEpoch`. Изменение
  даты в конфиге автоматически пересоздаёт запись при следующем запуске.

## Тесты

Тестовые сценарии и локальный HTTPS-сервер описаны в
[`test/README.md`](test/README.md).

Коротко:

```bash
python -m pip install -r test/requirements.txt
python test/stage6_test/server/server.py
python test/stage6_test/persist_test.py COM3
python test/stage6_test/wifi_outage.py COM3 330
```

Тестовая прошивка собирается отдельно:

```bash
pio run -d test/stage6_test -e stage6_test -t upload --upload-port COM3
```

После тестов верните production-прошивку:

```bash
pio run -t upload --upload-port COM3
```

## Структура проекта

```text
.
├── platformio.ini          # production-сборка nodemcuv2
├── README.md               # этот файл
├── README-EN.md            # английская версия
├── CHANGELOG.md            # история изменений
├── SECURITY.md             # политика безопасности
├── LICENSE                 # MIT
├── include/
│   ├── config.h            # все настройки (шаблон с заглушками)
│   ├── display_manager.h
│   ├── wifi_manager.h
│   ├── http_checker.h
│   ├── time_manager.h
│   └── state_store.h
├── src/
│   ├── main.cpp            # конечный автомат приложения
│   ├── display_manager.cpp
│   ├── wifi_manager.cpp
│   ├── http_checker.cpp
│   ├── time_manager.cpp
│   └── state_store.cpp
├── test/                   # тестовые PlatformIO-проекты и сценарии
│   ├── README.md
│   ├── requirements.txt
│   ├── stage6_test/        # сценарии Stage 6 + локальный HTTPS-сервер
│   └── ...
├── .github/workflows/      # CI-сборка
└── bitmaps/
    ├── wifi-25.h … wifi-100.h  # RSSI-битмапы 24×8
    ├── status-ok.h             # «галочка»: хост доступен
    └── status-alarm.h          # «крестик»: сервис недоступен
```

> `AGENTS.md`, `plan.md` и исходники макетов `bitmaps/*.vc|*.txt` ведутся
> локально и в репозиторий не входят.

## Ограничения

- TLS-сертификат не проверяется (`setInsecure()`).
- `HttpChecker::check()` блокирует основной цикл на время проверки; TLS-
  рукопожатие в core 3.1.2 может занимать до ~15 с.
- Финальные bitmap 64×48 из локальных макетов `bitmaps/status-ok.vc` и
  `bitmaps/status-alarm.vc` ещё не утверждены; текущие иконки — временные.
- Служебные файлы `AGENTS.md` и `plan.md` не входят в репозиторий и ведутся
  локально на русском.

## Лицензия

[MIT](LICENSE).
