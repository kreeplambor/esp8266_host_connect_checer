#include "display_manager.h"

#include "config.h"

#include <Wire.h>
#include <GyverOLED.h>

#include "../bitmaps/wifi-25.h"
#include "../bitmaps/wifi-50.h"
#include "../bitmaps/wifi-75.h"
#include "../bitmaps/wifi-100.h"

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

// Заставка вместо стартовых экранов: арт из UI/power-on.txt, 6 строк
// scale 1 (6x8 px/символ) под верхней полосой 16 px. Самая длинная
// строка — 20 символов (120 px), центрирование: x = (128-120)/2 = 4.
void drawSplash() {
    static const char* const lines[] = {
        " *       _ _      *",
        "    *   | | | *",
        " *   __ | | |",
        "     \\ \\| | |  *   *",
        "  *   >   | |__",
        "     /_/|_|____|  *",
    };
    oled.clear();
    oled.setScale(1);
    // Верхний блок 16 px: подпись одной строкой scale 1 по центру.
    // 19 символов = 114 px -> x=(128-114)/2=7; строка 8 px в блоке
    // 16 px -> y=(16-8)/2=4, сдвиг на 1 px вверх -> y=3.
    oled.setCursorXY(7, 3);
    oled.print("host connect checer");
    for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); ++i) {
        oled.setCursorXY(4, 16 + static_cast<int>(i) * 8);
        oled.print(lines[i]);
    }
    flush();
}

// Финальная галочка для экрана «без аварий» (вариант A из
// test/check_preview, выбран по железу): поле 64x48 с началом (0,16),
// внутренний угол в вершине ~71 градус, вершина у нижнего края поля.
// Рисуется примитивами GyverOLED: line() даёт 1 px, поэтому толщина
// набирается сдвигом линий на -1/0/+1 px по вертикали; стык в вершине
// и концы закрываются залитыми окружностями радиуса 1.
void drawStatusOkCheck() {
    static const int kLeftX = 11, kLeftY = 24;
    static const int kVertexX = 22, kVertexY = 43;
    static const int kRightX = 52, kRightY = 8;
    static const int kOriginY = 16;

    for (int dy = -1; dy <= 1; ++dy) {
        oled.line(kLeftX, kOriginY + kLeftY + dy,
                  kVertexX, kOriginY + kVertexY + dy);
        oled.line(kVertexX, kOriginY + kVertexY + dy,
                  kRightX, kOriginY + kRightY + dy);
    }
    oled.circle(kVertexX, kOriginY + kVertexY, 1, OLED_FILL);
    oled.circle(kLeftX, kOriginY + kLeftY, 1, OLED_FILL);
    oled.circle(kRightX, kOriginY + kRightY, 1, OLED_FILL);
}

// Финальный крестик для экрана аварии (вариант B из test/cross_preview,
// выбран по железу): поле 64x48 с началом (0,16), ширина 28 px
// (x=18..46), высота y=7..41. Рисуется так же, как галочка: пучок из
// 3 линий на диагональ + залитые окружности радиуса 1 на концах.
void drawStatusAlarmCross() {
    static const int kLeftX = 18, kRightX = 46;
    static const int kTopY = 7, kBottomY = 41;
    static const int kOriginY = 16;

    for (int dy = -1; dy <= 1; ++dy) {
        oled.line(kLeftX, kOriginY + kTopY + dy,
                  kRightX, kOriginY + kBottomY + dy);
        oled.line(kRightX, kOriginY + kTopY + dy,
                  kLeftX, kOriginY + kBottomY + dy);
    }
    oled.circle(kLeftX, kOriginY + kTopY, 1, OLED_FILL);
    oled.circle(kRightX, kOriginY + kTopY, 1, OLED_FILL);
    oled.circle(kLeftX, kOriginY + kBottomY, 1, OLED_FILL);
    oled.circle(kRightX, kOriginY + kBottomY, 1, OLED_FILL);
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
    drawSplash();
}

void showWifiConnecting(const char* ssid, uint8_t attempt) {
    (void)ssid;
    (void)attempt;
    if (!available) return;
    drawSplash();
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

    if (status.alarmActive) {
        drawStatusAlarmCross();
    } else {
        drawStatusOkCheck();
    }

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
