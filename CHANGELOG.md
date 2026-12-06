# Changelog

Все заметные изменения проекта. Формат близок к
[Keep a Changelog](https://keepachangelog.com/ru/1.1.0/), версии — по
[SemVer](https://semver.org/lang/ru/).

## [Unreleased]

### Added

- Сохранение статуса «Без аварий»/«Авария» и длительности в EEPROM с двумя
  слотами, CRC32 и защитой от потери питания во время записи.
- Настройка точки отсчёта длительности датой/временем в `include/config.h`.
- Тестовые сценарии Stage 6: `driver.py`, `watchdog_test.py`,
  `wifi_outage.py`, `alarm_outage_test.py`, `persist_test.py`, `capture.py`.
- Локальный управляемый HTTPS-сервер для негативных сценариев.
- CI-сборка production и тестового проекта.
- Лицензия MIT, `.gitattributes`, `.editorconfig`, `SECURITY.md`.

### Changed

- Целевой хост по умолчанию — `example.com` вместо личного домена.
- Версия платформы `espressif8266` зафиксирована на `4.2.1`
  (Arduino core 3.1.2), `GyverOLED` — на `1.6.4`.
- `include/config.h` хранится в репозитории как шаблон с заглушками и
  добавлен в `.gitignore` после первого коммита.

### Fixed

- После сетевой ошибки состояние больше не остаётся в `Checking`.
- Wi-Fi переподключается после длительного обрыва без зависания SDK.

[Unreleased]: https://github.com/kreeplambor/esp8266_host_connect_checer/compare/v0.1.0...HEAD
