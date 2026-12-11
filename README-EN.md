<p align="right"><a href="README.md">русский</a> | english</p>

# ESP8266 Host Connect Checker

## Project description

Firmware for the ESP8266 that checks whether a configured HTTPS host is
reachable and shows the result on a 128×64 OLED display. The on-screen UI is in
Russian.

The device:

- connects to Wi-Fi in station mode and reconnects automatically after a signal
  loss;
- synchronizes time over NTP;
- periodically sends a HEAD request to the target domain and reads the HTTP
  status code;
- shows Wi-Fi, the current time, the RSSI level, the status
  («Без аварий»/«Авария» — no alarms/alarm) and its duration on the display;
- keeps the status and its duration in EEPROM, so the counter continues after a
  reboot or power loss instead of starting from zero;
- audible alarms on a confirmed failure (a network error or two consecutive
  4xx/5xx responses) are a future-release idea: the buzzer code is kept, but
  disabled in the current build (`BUZZER_ENABLED 0` in `include/config.h`),
  and the pin is not initialized at boot;
- prints diagnostics to Serial: reset reason, Wi-Fi state, NTP, HTTP code,
  response time and free heap.

A single 4xx/5xx response is only a warning and does not sound the alarm. An
active alarm is cleared only by a successful 2xx/3xx response. Losing Wi-Fi does
not clear an active alarm.

TLS certificates are not validated (`setInsecure()`): the firmware reports host
availability, not connection security.

## Quick start

1. Install [PlatformIO](https://platformio.org/) (IDE or Core).
2. Fill in `include/config.h`:

   ```c
   #define WIFI_SSID "your_network"
   #define WIFI_PASSWORD "your_password"
   #define TARGET_HOST "example.com"   // or your own domain
   ```

   On the first run also set the duration start date/time in
   `STATE_STORE_START_*` (UTC, year 1970–2037). All zeros mean "start from
   zero".
3. Build and flash:

   ```bash
   pio run
   pio run -t upload --upload-port COM3
   pio device monitor -p COM3 -b 115200
   ```

If `pio` is not on your PATH, use the full path to `pio.exe` (for example,
`C:\Users\<user>\.platformio\penv\Scripts\pio.exe`). `COM3` is the port on your
machine; replace it with your own.

### Local settings and Git

`include/config.h` is stored in the repository as a template with
`"REPLACE_ME"` placeholders. After the first commit the file is listed in
`.gitignore`, so real SSIDs and passwords are not published.

Git does not ignore changes to an already tracked file, so once per clone run:

```bash
git update-index --skip-worktree include/config.h
```

Before changing the template itself in the repository, clear the flag:

```bash
git update-index --no-skip-worktree include/config.h
```

## Status

Stages 0–6 are implemented and verified on hardware. Only hardware
acceptance remains: approve the final 64×48 bitmaps and verify them on the
OLED; run 24 hours (heap/reset/WDT), 100+ reconnect/check cycles, and status
persistence across a real power loss. The buzzer is a future-release idea:
it is disabled in the current build (`BUZZER_ENABLED 0`), and installing or
testing it is out of scope for now. Details and the checklist are kept
locally in `plan.md`; agent-only files are not part of the repository.

## Dependencies and versions

- [PlatformIO](https://platformio.org/) for building and flashing.
- The `espressif8266@4.2.1` platform (Arduino core 3.1.2).
- [GyverOLED](https://github.com/GyverLibs/GyverOLED) `1.6.4` for the SSD1306
  display and the built-in Cyrillic font.
- Components bundled with the ESP8266 Arduino core: `ESP8266WiFi`, `BearSSL`,
  `Wire`, SNTP/time API, `EEPROM`.
- Python 3 and `pyserial` only for the test scenarios. The local HTTPS test
  server also needs `cryptography`.

Platform and library versions are pinned in `platformio.ini`; update them
deliberately and re-test on hardware.

## Board and wiring

- **HW-364A / NodeMCU v3** based on ESP8266 (compatible with
  `board = nodemcuv2`).
- USB-UART: **CH340**, port `COM3` on the development machine.
- Supply and logic level: **3.3 V**.
- Display: **SSD1306 128×64**, I2C, address `0x3C`.
- Display wiring: SDA — D5 (GPIO14), SCL — D6 (GPIO12).
- Buzzer: D1 (GPIO5), passive — a future release. In the current build the
  buzzer is not installed and disabled (`BUZZER_ENABLED 0`): the module code
  is kept, but the pin is not initialized at boot and there is no sound.

Do not use the boot-strap pins D3/GPIO0, D4/GPIO2 or D8/GPIO15 for the buzzer.

## Required components

- HW-364A / NodeMCU v3 board (ESP8266).
- SSD1306 128×64 I2C OLED display.
- Passive buzzer and transistor switch — only for the future audible release
  (`BUZZER_ENABLED 1`); not needed for the current build. For a buzzer
  drawing more than ~12 mA: an NPN transistor or MOSFET, a base/gate
  resistor, and a flyback diode for an inductive load.
- Jumper wires, breadboard, USB cable.
- A 2.4 GHz Wi-Fi network with internet access (DNS, NTP and HTTPS).
- A computer with USB and PlatformIO.

## Configuration

All settings live in `include/config.h`. The main ones:

| Setting | Purpose |
|---------|---------|
| `WIFI_SSID`, `WIFI_PASSWORD` | Required; the template uses `"REPLACE_ME"` |
| `TARGET_HOST`, `TARGET_PORT`, `TARGET_PATH` | Target host; defaults to `example.com:443/` |
| `CHECK_INTERVAL_MS` | Check interval (60 s by default) |
| `HTTP_FAILURE_THRESHOLD` | Consecutive 4xx/5xx responses that trigger an alarm (2) |
| `STATE_STORE_START_ALARM` | Status when a new record is created: 0 — normal, 1 — alarm |
| `STATE_STORE_START_*` | Start date/time (UTC) when EEPROM has no valid record |
| `PIN_I2C_SDA`, `PIN_I2C_SCL` | OLED I2C pins |
| `PIN_BUZZER` | Buzzer pin |
| `BUZZER_ENABLED` | Future release: `0` (default) — buzzer disabled, pin not initialized; `1` — enable sound |

## Status persistence

`src/state_store.cpp` keeps two 32-byte record copies in EEPROM (`magic`,
`version`, `flags`, `statusSinceEpoch`, `durationSec`, `seq`, `seedEpoch`,
`crc32`). The slots are written alternately, so a power loss during `commit()`
leaves the previous valid copy intact.

- A status change resets the anchor to the current time and is written
  immediately.
- When NTP is synchronized, duration = `time(nullptr) - statusSinceEpoch`;
  time without power is included.
- Without NTP a saved snapshot is used; background snapshots are limited to
  `STATE_STORE_COMMIT_INTERVAL_MS` (1 hour) to reduce flash wear.
- The `STATE_STORE_START_*` date is stored in the record as `seedEpoch`.
  Changing the configured date automatically recreates the record on the next
  boot.

## Testing

Test scenarios and the local HTTPS server are described in
[`test/README.md`](test/README.md).

In short:

```bash
python -m pip install -r test/requirements.txt
python test/stage6_test/server/server.py
python test/stage6_test/persist_test.py COM3
python test/stage6_test/wifi_outage.py COM3 330
```

Build the test firmware separately:

```bash
pio run -d test/stage6_test -e stage6_test -t upload --upload-port COM3
```

Return to the production firmware after testing:

```bash
pio run -t upload --upload-port COM3
```

## Project structure

```text
.
├── platformio.ini          # production nodemcuv2 build
├── README.md               # Russian version
├── README-EN.md            # this file
├── CHANGELOG.md            # change history
├── SECURITY.md             # security policy
├── LICENSE                 # MIT
├── include/
│   ├── config.h            # all settings (template with placeholders)
│   ├── display_manager.h
│   ├── wifi_manager.h
│   ├── http_checker.h
│   ├── time_manager.h
│   ├── buzzer_manager.h
│   └── state_store.h
├── src/
│   ├── main.cpp            # application state machine
│   ├── display_manager.cpp
│   ├── wifi_manager.cpp
│   ├── http_checker.cpp
│   ├── time_manager.cpp
│   ├── buzzer_manager.cpp
│   └── state_store.cpp
├── test/                   # test PlatformIO projects and scenarios
│   ├── README.md
│   ├── requirements.txt
│   ├── stage6_test/        # Stage 6 scenarios + local HTTPS server
│   └── ...
├── .github/workflows/      # CI build
└── bitmaps/
    ├── wifi-25.h … wifi-100.h  # 24×8 RSSI bitmaps
    ├── status-ok.h             # checkmark: host is available
    └── status-alarm.h          # cross: service is unavailable
```

> `AGENTS.md`, `plan.md` and the bitmap design sources `bitmaps/*.vc|*.txt` are
> kept locally and are not part of the repository.

## Limitations

- TLS certificates are not validated (`setInsecure()`).
- `HttpChecker::check()` blocks the main loop during a check; the TLS
  handshake in core 3.1.2 can take up to ~15 s.
- The final 64×48 bitmaps from the local design sources
  `bitmaps/status-ok.vc` and `bitmaps/status-alarm.vc` are not approved yet;
  the current icons are temporary.
- The buzzer is a future release: disabled in the current build
  (`BUZZER_ENABLED 0`), the code is kept but not initialized at boot;
  installation and audible/transistor tests are out of scope for now.
- Agent-only files `AGENTS.md` and `plan.md` are kept locally and are not part
  of the repository.

## License

[MIT](LICENSE).
