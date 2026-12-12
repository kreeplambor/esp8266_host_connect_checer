#include "display_manager.h"

#include "config.h"

#include <Wire.h>
#include <GyverOLED.h>

#include "../bitmaps/wifi-25.h"
#include "../bitmaps/wifi-50.h"
#include "../bitmaps/wifi-75.h"
#include "../bitmaps/wifi-100.h"
#include "../bitmaps/status-ok.h"
#include "../bitmaps/status-alarm.h"

namespace {

#if OLED_USE_BUFFER
GyverOLED<SSD1306_128x64, OLED_BUFFER> oled(OLED_I2C_ADDR);
#else
GyverOLED<SSD1306_128x64, OLED_NO_BUFFER> oled(OLED_I2C_ADDR);
#endif

bool available = false;

void flush() {
#if OLED_USE_BUFFER
    oled.update();
#endif
}

size_t utf8Length(const char* text) {
    if (!text) return 0;
    size_t count = 0;
    for (const uint8_t* p = reinterpret_cast<const uint8_t*>(text); *p; ++p) {
        if ((*p & 0xC0) != 0x80) ++count;
    }
    return count;
}

void printRightAligned(const char* text, int y, int rightX) {
    if (!text) return;
    int width = static_cast<int>(utf8Length(text)) * 6;
    oled.setCursorXY(rightX - width, y);
    oled.print(text);
}

void printTruncated(const char* text, size_t maxChars, int x, int y) {
    if (!text) return;
    char buffer[96];
    size_t out = 0;
    size_t chars = 0;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(text);
    while (*p && chars < maxChars && out + 4 < sizeof(buffer)) {
        uint8_t c = *p++;
        buffer[out++] = static_cast<char>(c);
        if ((c & 0xC0) != 0x80) ++chars;
        while (*p && (*p & 0xC0) == 0x80 && out + 1 < sizeof(buffer)) {
            buffer[out++] = static_cast<char>(*p++);
        }
    }
    buffer[out] = '\0';
    oled.setCursorXY(x, y);
    oled.print(buffer);
}

const char* pluralDays(unsigned n) {
    unsigned mod100 = n % 100;
    if (mod100 >= 11 && mod100 <= 14) return "дней";
    switch (n % 10) {
        case 1: return "день";
        case 2:
        case 3:
        case 4: return "дня";
        default: return "дней";
    }
}

const char* pluralHours(unsigned n) {
    unsigned mod100 = n % 100;
    if (mod100 >= 11 && mod100 <= 14) return "часов";
    switch (n % 10) {
        case 1: return "час";
        case 2:
        case 3:
        case 4: return "часа";
        default: return "часов";
    }
}

const char* pluralMinutes(unsigned n) {
    unsigned mod100 = n % 100;
    if (mod100 >= 11 && mod100 <= 14) return "минут";
    switch (n % 10) {
        case 1: return "минута";
        case 2:
        case 3:
        case 4: return "минуты";
        default: return "минут";
    }
}

void formatDuration(uint64_t ms,
                    char* days, size_t daysSize,
                    char* hours, size_t hoursSize,
                    char* minutes, size_t minutesSize) {
    uint64_t totalMinutes = ms / 60000ULL;
    unsigned d = static_cast<unsigned>(totalMinutes / 1440ULL);
    unsigned h = static_cast<unsigned>((totalMinutes / 60ULL) % 24ULL);
    unsigned m = static_cast<unsigned>(totalMinutes % 60ULL);

    if (d > 99) {
        snprintf(days, daysSize, "99+ %s", pluralDays(99));
    } else {
        snprintf(days, daysSize, "%02u %s", d, pluralDays(d));
    }
    snprintf(hours, hoursSize, "%02u %s", h, pluralHours(h));
    snprintf(minutes, minutesSize, "%02u %s", m, pluralMinutes(m));
}

const uint8_t* rssiIcon(int8_t rssi) {
    if (rssi >= -55) return wifiIcon100;
    if (rssi >= -65) return wifiIcon75;
    if (rssi >= -75) return wifiIcon50;
    return wifiIcon25;
}

void drawTopLine(const DisplayStatus& status) {
    oled.setScale(1);
    oled.setCursorXY(3, 4);
    oled.print("Wi-Fi");

    if (status.wifiConnected) {
        const char* clockText = status.clockValid ? status.clock : "--:--";
        oled.setCursorXY(50, 4);
        if (status.httpWarning) {
            oled.invertText(true);
            oled.print(clockText);
            oled.invertText(false);
        } else {
            oled.print(clockText);
        }
        oled.drawBitmap(102, 4, rssiIcon(status.rssi), 24, 8, BITMAP_NORMAL, BUF_ADD);
    } else {
        oled.setCursorXY(50, 4);
        oled.print("Ошибка");
        oled.setCursorXY(102, 4);
        oled.print("XXXX");
    }

    // Draw the 16 px top block outline last: text uses replace mode and
    // would otherwise clear the frame pixels in the same buffer bytes.
    oled.rect(0, 0, 127, 15, OLED_STROKE);
}

}  // namespace

namespace DisplayManager {

bool init() {
    available = false;

    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.beginTransmission(OLED_I2C_ADDR);
    bool present = (Wire.endTransmission() == 0);
    if (!present) {
        Serial.println(F("OLED: no response at 0x3C"));
        return false;
    }

    oled.init(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.setClock(I2C_CLOCK_HZ);

    oled.clear();
    flush();
    oled.setContrast(OLED_CONTRAST_VALUE);
    oled.autoPrintln(false);
    oled.setPower(true);

    available = true;
    Serial.println(F("OLED: SSD1306 128x64 initialized"));
    return true;
}

bool isAvailable() {
    return available;
}

void showBoot() {
    if (!available) return;
    oled.clear();
    oled.setScale(2);
    oled.setCursorXY(0, 0);
    oled.print("ПРОВЕРКА");
    oled.setCursorXY(0, 16);
    oled.print("ХОСТА");
    oled.setScale(1);
    oled.setCursorXY(0, 40);
    oled.print("HW-364A");
    oled.setCursorXY(0, 48);
    oled.print("v");
    oled.print(FW_VERSION);
    flush();
}

void showWifiConnecting(const char* ssid, uint8_t attempt) {
    if (!available) return;
    oled.clear();
    oled.setScale(2);
    oled.setCursorXY(0, 0);
    oled.print("WI-FI");
    oled.setScale(1);
    oled.setCursorXY(0, 20);
    oled.print("ПОДКЛЮЧЕНИЕ");
    printTruncated(ssid, 21, 0, 32);
    char attemptText[24];
    snprintf(attemptText, sizeof(attemptText), "попытка %u", static_cast<unsigned>(attempt));
    oled.setCursorXY(0, 44);
    oled.print(attemptText);
    flush();
}

void showChecking(uint8_t progressPercent, const char* stageText,
                  const DisplayStatus& status) {
    if (!available) return;
    if (progressPercent > 100) progressPercent = 100;

    oled.clear();
    drawTopLine(status);

    // Статус проверки — крупным шрифтом (scale 2, высота 16 px), лежит
    // на полосе прогресса: глифы y=44..59, строка y=60 пустая (зазор 1 px),
    // полоса начинается с y=61. Scale 2 вмещает не более 10 символов.
    oled.setScale(2);
    oled.setCursorXY(3, 44);
    if (stageText) oled.print(stageText);

    // Полоса 3 px у нижнего края без отступов; вторая строка на 1 px
    // длиннее, третья на 2 px. Скос считается от 125 px, чтобы на 100%
    // строки заканчивались на x=125/126/127 и ступеньки не срезались краем.
    if (progressPercent > 0) {
        const int xEnd = static_cast<int>(progressPercent) * 125 / 100;
        oled.rect(0, 61, xEnd, 61, OLED_FILL);
        oled.rect(0, 62, xEnd + 1, 62, OLED_FILL);
        oled.rect(0, 63, xEnd + 2, 63, OLED_FILL);
    }
    flush();
}

void showStatus(const DisplayStatus& status) {
    if (!available) return;

    oled.clear();
    drawTopLine(status);

    const uint8_t* icon = status.alarmActive ? alarmIcon64x48 : statusIcon64x48;
    oled.drawBitmap(0, 16, icon, 64, 48, BITMAP_NORMAL, BUF_ADD);

    oled.setScale(1);
    const char* statusText = status.alarmActive ? "Авария" : "Без аварий";
    int statusX = 126 - static_cast<int>(utf8Length(statusText)) * 6;
    oled.setCursorXY(statusX, 24);
    if (status.alarmActive) {
        oled.invertText(true);
        oled.print(statusText);
        oled.invertText(false);
    } else {
        oled.print(statusText);
    }

    char days[16];
    char hours[16];
    char minutes[16];
    formatDuration(status.statusDurationMs,
                   days, sizeof(days),
                   hours, sizeof(hours),
                   minutes, sizeof(minutes));
    printRightAligned(days, 40, 126);
    printRightAligned(hours, 48, 126);
    printRightAligned(minutes, 56, 126);
    flush();
}

void clear() {
    if (!available) return;
    oled.clear();
    flush();
}

void setPower(bool on) {
    if (!available) return;
    oled.setPower(on);
}

}  // namespace DisplayManager
