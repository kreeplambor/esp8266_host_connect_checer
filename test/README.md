# Тесты Stage 6

В каталоге собраны сценарии проверки прошивки на реальной плате. Все они
работают через Serial и сами перезагружают плату через RTS.

## Требования

- ESP8266 (HW-364A / NodeMCU v3) на порту `COM3` (замените на свой).
- PlatformIO.
- Python 3.10+ и зависимости:

  ```bash
  python -m pip install -r test/requirements.txt
  ```

- Плата и компьютер в одной локальной сети.
- Свободный порт `8443` на компьютере.

## Локальный HTTPS-сервер

Сервер нужен для негативных сценариев: коды 404/500, обрыв TLS и зависание.
Для базовой проверки «интернет и HTTPS работают» достаточно production-сборки
с `TARGET_HOST "example.com"`.

Перед запуском укажите IP компьютера в `test/stage6_test/config.h`
(`TEST_TARGET_HOST`, по умолчанию `192.168.1.3`) и разрешите порт `8443` в
брандмауэре. IP можно переопределить build flag, не редактируя файл:

```bash
pio run -d test/stage6_test -e stage6_test \
  --project-option 'build_flags=-D TEST_TARGET_HOST=\"192.168.1.42\"'
```

```bash
python test/stage6_test/server/server.py
```

При первом запуске сервер сам создаст `cert.pem` и `key.pem` (нужен пакет
`cryptography`). Эти файлы добавлены в `.gitignore` и не должны попадать в
репозиторий. Режим ответа задаётся файлом `test/stage6_test/server/code.txt`:

| Значение | Поведение                                      |
|----------|------------------------------------------------|
| `200`    | успешный ответ                                 |
| `404`    | HTTP 404                                       |
| `500`    | HTTP 500                                       |
| `close`  | принять TLS и закрыть соединение без ответа    |
| `hang`   | задержать ответ (проверка таймаута)            |

## Сборка тестовой прошивки

```bash
pio run -d test/stage6_test -e stage6_test
pio run -d test/stage6_test -e stage6_test -t upload --upload-port COM3
```

Негативная проверка Wi-Fi (SSID, которого нет):

```bash
pio run -d test/stage6_test -e stage6_wifi_error -t upload --upload-port COM3
```

Тестовая сборка использует `app_main.cpp` → `../../src/main.cpp` и
`*_impl.cpp`-обёртки, а `test/stage6_test/config.h` переопределяет целевой
хост и интервалы. Wi-Fi берётся из локального `include/config.h`.

## Сценарии

```bash
python test/stage6_test/driver.py COM3
python test/stage6_test/watchdog_test.py COM3
python test/stage6_test/wifi_outage.py COM3 330
python test/stage6_test/alarm_outage_test.py COM3
python test/stage6_test/persist_test.py COM3
python test/stage6_test/capture.py COM3 40
```

- `driver.py` — полный сценарий Stage 6: 200 → 404 → авария → 200 → обрыв
  TLS → проверка активной аварии → принудительный reconnect.
- `watchdog_test.py` — две транспортные ошибки при подключённом Wi-Fi.
- `wifi_outage.py` — недоступный SSID и восстановление; аргумент — секунды.
- `alarm_outage_test.py` — активная авария переживает 90-секундный обрыв.
- `persist_test.py` — стирание EEPROM, восстановление статуса и счётчика.
- `capture.py` — только лог загрузки и работы в течение N секунд.

Сценарии, которые меняют `code.txt`, запускайте по одному. Перед запуском
закройте Serial Monitor: порт занят.

## Отладочные хуки

Хуки доступны только в сборке с `APP_TEST_HOOKS` (её включает
`stage6_test`). Отправьте символ в Serial:

| Символ | Действие                                   |
|--------|--------------------------------------------|
| `d`    | `WiFi.disconnect()`                        |
| `x`    | переключиться на недоступный SSID          |
| `y`    | вернуть SSID из конфигурации               |
| `p`    | записать состояние в EEPROM                |
| `e`    | стереть EEPROM                             |
| `r`    | стереть EEPROM и перезагрузиться           |
| `s`    | показать сохранённую запись                |
| `?`    | показать состояние и свободный heap        |

## Возврат production-прошивки

```bash
pio run -t upload --upload-port COM3
```
