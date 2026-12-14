#include "display_manager.h"

#include "config.h"
#include "state_store.h"

#include <string.h>
#include <time.h>

#include <Wire.h>
#include <GyverOLED.h>

#include "../bitmaps/wifi-error-64x48.h"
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
bool displaySuspended = false;
bool ecoPoweredOff = false;
char ecoClockCache[6] = {};
// Часы eco-окна «плавают» по нижнему блоку (Y=16..63) и отскакивают от его
// границ с доворотом на случайные 1–10°. Позиция — левый верхний угол
// текста HH:MM scale 2 (60x16 px); скорость постоянная по модулю.
float ecoClockX = 34.0f;
float ecoClockY = 32.0f;
float ecoClockVx = 0.0f;
float ecoClockVy = 0.0f;
bool ecoClockMoving = false;
int ecoClockLastDrawnX = -1;
int ecoClockLastDrawnY = -1;
bool ecoClockLastBlink = false;
uint32_t lastEcoClockFrameMs = 0;
constexpr uint32_t kEcoClockFrameMs = 50;
constexpr float kEcoClockSpeedPxS = 14.0f;
constexpr int kEcoClockMinX = 0;
constexpr int kEcoClockMaxX = OLED_WIDTH - 60;   // 60 px — ширина "HH:MM" scale 2
constexpr int kEcoClockMinY = 16;                // верх нижнего блока
constexpr int kEcoClockMaxY = 48;                // 48 + 16 px текста = низ блока 63
// Runtime-режим анимации; стартовое значение — фабричный дефолт из config.h,
// дальше им владеет сохранённая настройка (main.cpp при загрузке).
uint8_t currentAnimationMode = ANIMATION_ON
    ? (ANIMATION_TYPE == 0 ? ANIM_MODE_SNOW : ANIM_MODE_GLITCH)
    : ANIM_MODE_OFF;
uint8_t currentContrast = OLED_CONTRAST_VALUE;

// Кэш последнего кадра меню: update() перестраивает его каждый кадр волны.
bool menuParamsValid = false;
uint8_t cachedMenuSelected = 0;
uint8_t cachedMenuAnimation = ANIM_MODE_OFF;
bool cachedMenuLed = false;
uint8_t cachedMenuBrightness = 50;
// Синусоида в пустой нижней полосе меню (Y=48..63): декор именно меню,
// от настройки анимации главного экрана не зависит. Константы здесь —
// подбираются по железу, в config.h не выносятся.
uint8_t menuSinePhase = 0;
uint32_t lastMenuSineFrameMs = 0;
constexpr uint32_t kMenuSineFrameMs = 150;
constexpr int kMenuSineCenterY = 55;
constexpr uint8_t kMenuSinePhaseStep = 2;
// sin(2πi/64) * 5 px, округлённо (-5..5).
const int8_t kMenuSineTable[64] = {
    0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5,
    5, 5, 5, 5, 5, 4, 4, 4, 4, 3, 3, 2, 2, 1, 1, 0,
    0, 0, -1, -1, -2, -2, -3, -3, -4, -4, -4, -4, -5, -5, -5, -5,
    -5, -5, -5, -5, -5, -4, -4, -4, -4, -3, -3, -2, -2, -1, -1, 0,
};

void flush() {
#if OLED_USE_BUFFER
    oled.update();
#endif
}

// Sends only the lower block (y=16..63) — the animated area. The top
// block stays as last fully flushed; animated frames redraw it into
// the RAM buffer only to keep the buffer coherent.
void flushLower() {
#if OLED_USE_BUFFER
    oled.update(0, 16, 127, 63);
#endif
}

// Sends only the menu sine band (y=48..63, pages 6-7).
void flushMenuBand() {
#if OLED_USE_BUFFER
    oled.update(0, 48, 127, 63);
#endif
}

// Sends only the top block (y=0..15) — colon blink in normal mode.
void flushTop() {
#if OLED_USE_BUFFER
    oled.update(0, 0, 127, 15);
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

// Двоеточие в часах верхней строки: на чётной секунде горит, на нечётной
// нет. Секунда — реальная (epoch), пока NTP не синхронизирован — uptime.
bool clockColonOn(bool clockValid) {
    if (clockValid) {
        return (time(nullptr) % 2) == 0;
    }
    return ((millis() / 1000UL) % 2UL) == 0UL;
}

void drawTopLine(const DisplayStatus& status) {
    oled.setScale(1);
    oled.setCursorXY(3, 4);
    oled.print("Wi-Fi");

    if (status.wifiConnected) {
        const char* clockText = status.clockValid ? status.clock : "--:--";
        if (strlen(clockText) < 5) {
            clockText = "--:--";
        }
        char hours[3] = {clockText[0], clockText[1], '\0'};
        char minutes[3] = {clockText[3], clockText[4], '\0'};
        // Ячейки scale 1 по 6 px: часы x=50, двоеточие x=62, минуты x=68.
        // Гаснущее двоеточие не печатаем вовсе (иначе инвертированный
        // пробел при httpWarning дал бы сплошную клетку).
        if (status.httpWarning) {
            oled.invertText(true);
        }
        oled.setCursorXY(50, 4);
        oled.print(hours);
        if (clockColonOn(status.clockValid)) {
            oled.setCursorXY(62, 4);
            oled.print(":");
        }
        oled.setCursorXY(68, 4);
        oled.print(minutes);
        if (status.httpWarning) {
            oled.invertText(false);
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

// Иконка «Wi-Fi недоступен»: битмап 64x48 в поле статуса слева внизу.
// Показывается вместо галочки/крестика при отключённом Wi-Fi.
void drawWifiErrorIcon() {
    oled.drawBitmap(0, 16, wifiErrorIcon, wifiErrorIcon_w, wifiErrorIcon_h,
                    BITMAP_NORMAL, BUF_ADD);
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

// ---------------------------------------------------------------------
// Snowfall animation (lower block y=16..63), chosen in test/snow_preview:
// dense + fast base, slant direction shifting every kSnowShiftPeriodMs,
// no mask (snow under the foreground). Particles
// live in static storage — no allocation per frame. Animation is
// advanced only by DisplayManager::update(); showStatus/showChecking
// redraw the current flake positions as part of their full frame.
// ---------------------------------------------------------------------

enum class ScreenMode : uint8_t { Off, Splash, Status, Checking, Menu };

ScreenMode screenMode = ScreenMode::Off;
DisplayStatus cachedStatus = {};
uint8_t cachedProgress = 0;
char cachedStage[24] = {};
uint32_t lastAnimationFrameMs = 0;
// Последнее отправленное состояние двоеточия верхней строки.
bool topColonOnLast = false;
bool topColonTracked = false;

// Parameters of the chosen snow variant (test/snow_preview, round 1-3):
// dense, fast fall, slant shifting. Internal to this animation; the
// selectable animation itself is the runtime mode (menu setting).
constexpr uint8_t kSnowFlakes = 36;
constexpr uint32_t kSnowFrameMs = 150;
constexpr uint32_t kSnowShiftPeriodMs = 2000;
constexpr uint8_t kSnowSlantDenom = 2;  // 1px x per N px fallen

struct Flake {
    uint8_t x;
    uint8_t y;
    uint8_t counter;   // frames since last step
    uint8_t period;    // frames per step (chosen "fast": 1..2)
    uint8_t step;      // px per step (2 for every 3rd flake)
    uint8_t fallAcc;   // px fallen since last slant shift
};

Flake snowFlakes[kSnowFlakes];
bool snowInitialized = false;
uint32_t snowRngState = 1;

uint32_t snowRngNext() {
    snowRngState = snowRngState * 1664525UL + 1013904223UL;
    return snowRngState >> 16;
}

void snowRespawn(Flake& f, bool anywhere, uint8_t index) {
    f.x = static_cast<uint8_t>(snowRngNext() % 128);
    f.y = anywhere ? static_cast<uint8_t>(16 + snowRngNext() % 48)
                   : static_cast<uint8_t>(16);
    f.period = static_cast<uint8_t>(1 + snowRngNext() % 2);
    f.counter = anywhere ? static_cast<uint8_t>(snowRngNext() % f.period) : 0;
    f.step = (index % 3 == 0) ? 2 : 1;
    f.fallAcc = 0;
}

void initSnowIfNeeded() {
    if (snowInitialized) return;
    snowInitialized = true;
    snowRngState = millis() ^ 0x9E3779B9UL;
    for (uint8_t i = 0; i < kSnowFlakes; ++i) snowRespawn(snowFlakes[i], true, i);
}

// Wind slant sign: cycles right -> vertical -> left -> vertical.
int8_t snowShiftDirection(uint32_t now) {
    if (kSnowShiftPeriodMs == 0) return 0;
    switch ((now / kSnowShiftPeriodMs) % 4UL) {
        case 0: return 1;
        case 2: return -1;
        default: return 0;
    }
}

void advanceSnow(uint32_t now) {
    const int8_t dir = snowShiftDirection(now);
    for (uint8_t i = 0; i < kSnowFlakes; ++i) {
        Flake& f = snowFlakes[i];
        if (++f.counter < f.period) continue;
        f.counter = 0;
        f.y += f.step;
        f.fallAcc += f.step;
        if (dir != 0 && kSnowSlantDenom > 0) {
            while (f.fallAcc >= kSnowSlantDenom) {
                f.fallAcc -= kSnowSlantDenom;
                int x = static_cast<int>(f.x) + dir;
                if (x > 127) x -= 128;
                if (x < 0) x += 128;
                f.x = static_cast<uint8_t>(x);
            }
        } else {
            f.fallAcc = 0;
        }
        if (f.y > 63) {
            uint8_t overshoot = static_cast<uint8_t>(f.y - 64);
            snowRespawn(f, false, i);
            f.y = static_cast<uint8_t>(16 + overshoot);
        }
    }
}

void drawSnow() {
    if (currentAnimationMode != ANIM_MODE_SNOW) {
        return;
    }
    initSnowIfNeeded();
    for (uint8_t i = 0; i < kSnowFlakes; ++i) {
        oled.dot(snowFlakes[i].x, snowFlakes[i].y);
    }
}

// ---------------------------------------------------------------------
// Glitch animation (lower block y=16..63), chosen in
// test/glitch_preview_size (round 1) and test/glitch_preview_timing
// (round 2): bursts of randomly placed rectangles (blocks up to
// 48x18 px plus thin horizontal slices) whose total area reaches
// ~15% of the lower block; every pixel under a rectangle is XOR-
// inverted in the RAM buffer after the foreground is drawn. Both
// the burst length (2..4 frames) and the quiet pause between
// bursts (1..4 s) are re-rolled after every phase. The frame is
// redrawn from scratch every tick, so rectangles never stick.
// ---------------------------------------------------------------------

constexpr uint8_t kGlitchMaxW = 48;
constexpr uint8_t kGlitchMaxH = 18;
constexpr uint8_t kGlitchFillPercent = 15;
constexpr uint32_t kGlitchFrameMs = 150;
constexpr uint32_t kGlitchPauseMinMs = 1000;
constexpr uint32_t kGlitchPauseMaxMs = 4000;
constexpr uint8_t kGlitchBurstMinFrames = 2;
constexpr uint8_t kGlitchBurstMaxFrames = 4;
constexpr uint8_t kGlitchMaxRects = 16;
constexpr int kGlitchLowerArea = 128 * 48;

struct GlitchRect {
    uint8_t x;
    uint8_t y;  // absolute, 16..63
    uint8_t w;
    uint8_t h;
};

GlitchRect glitchRects[kGlitchMaxRects];
uint8_t glitchRectCount = 0;

enum class GlitchPhase : uint8_t { Quiet, Burst };

GlitchPhase glitchPhase = GlitchPhase::Quiet;
uint32_t glitchQuietUntilMs = 0;
uint8_t glitchFramesLeft = 0;
bool glitchInitialized = false;
uint32_t glitchRngState = 1;

uint32_t glitchRngNext() {
    glitchRngState = glitchRngState * 1664525UL + 1013904223UL;
    return glitchRngState >> 16;
}

int glitchRngRange(int minValue, int maxValue) {
    if (maxValue <= minValue) return minValue;
    return minValue +
           static_cast<int>(glitchRngNext() % (maxValue - minValue + 1));
}

void initGlitchIfNeeded(uint32_t now) {
    if (glitchInitialized) return;
    glitchInitialized = true;
    glitchRngState = now ^ 0x9E3779B9UL;
    glitchPhase = GlitchPhase::Quiet;
    glitchRectCount = 0;
    glitchFramesLeft = 0;
    glitchQuietUntilMs =
        now + glitchRngRange(kGlitchPauseMinMs, kGlitchPauseMaxMs);
}

void generateGlitchRects() {
    const int targetArea =
        static_cast<int>(kGlitchFillPercent) * kGlitchLowerArea / 100;
    int areaSum = 0;
    uint8_t count = 0;
    while (areaSum < targetArea && count < kGlitchMaxRects) {
        int w, h;
        if (glitchRngNext() % 3 == 0) {  // thin horizontal slice
            w = kGlitchMaxW;
            const int sliceMaxH = kGlitchMaxH < 8 ? kGlitchMaxH : 8;
            h = glitchRngRange(2, sliceMaxH);
        } else {  // free block
            w = glitchRngRange(4, kGlitchMaxW);
            h = glitchRngRange(3, kGlitchMaxH);
        }
        GlitchRect& r = glitchRects[count];
        r.w = static_cast<uint8_t>(w);
        r.h = static_cast<uint8_t>(h);
        r.x = static_cast<uint8_t>(glitchRngRange(0, 128 - w));
        r.y = static_cast<uint8_t>(16 + glitchRngRange(0, 48 - h));
        areaSum += w * h;
        ++count;
    }
    glitchRectCount = count;
}

// Advances the quiet <-> burst phase machine once per animation
// frame. On burst frames a fresh rectangle set is generated; when
// the burst ends the next quiet pause is rolled.
void advanceGlitch(uint32_t now) {
    initGlitchIfNeeded(now);
    if (glitchPhase == GlitchPhase::Quiet) {
        if (static_cast<int32_t>(now - glitchQuietUntilMs) < 0) {
            glitchRectCount = 0;
            return;
        }
        glitchPhase = GlitchPhase::Burst;
        glitchFramesLeft = static_cast<uint8_t>(glitchRngRange(
            kGlitchBurstMinFrames, kGlitchBurstMaxFrames));
    }
    generateGlitchRects();
    if (--glitchFramesLeft == 0) {
        glitchPhase = GlitchPhase::Quiet;
        glitchQuietUntilMs =
            now + glitchRngRange(kGlitchPauseMinMs, kGlitchPauseMaxMs);
    }
}

// Inverts every pixel under the active rectangles by XOR-ing the
// SSD1306 RAM buffer. Relies on the GyverOLED 1.6.4 buffer layout
// (public _oled_buffer, verified on hardware in the glitch
// previews): byte index = x*8 + (y>>3), each byte holds 8 vertical
// pixels of one column, LSB on top. Pages fully inside a rectangle
// use mask 0xFF, edge pages a partial bit mask. Rectangles are
// clamped to the lower block, so the top block is never touched.
void applyGlitch() {
    if (currentAnimationMode != ANIM_MODE_GLITCH) {
        return;
    }
#if OLED_USE_BUFFER
    for (uint8_t i = 0; i < glitchRectCount; ++i) {
        const GlitchRect& r = glitchRects[i];
        const int x0 = r.x;
        const int x1 = r.x + r.w - 1;
        const int y0 = r.y;
        const int y1 = r.y + r.h - 1;
        const int page0 = y0 >> 3;
        const int page1 = y1 >> 3;
        for (int x = x0; x <= x1; ++x) {
            for (int page = page0; page <= page1; ++page) {
                const int top = y0 > (page << 3) ? y0 : (page << 3);
                const int bottom =
                    y1 < ((page << 3) + 7) ? y1 : ((page << 3) + 7);
                const int span = bottom - top + 1;
                const uint8_t mask =
                    span >= 8
                        ? 0xFF
                        : static_cast<uint8_t>(
                              ((1u << span) - 1u) << (top - (page << 3)));
                oled._oled_buffer[x * 8 + page] ^= mask;
            }
        }
    }
#endif
}

// Синусоида по всей ширике полосы Y=48..63: две полные волны на экран,
// фаза задаёт сдвиг. Рисуется отрезками между соседними точками.
void drawSineWave() {
    int prevY = kMenuSineCenterY + kMenuSineTable[menuSinePhase & 63];
    for (int x = 1; x < OLED_WIDTH; ++x) {
        const int y = kMenuSineCenterY
            + kMenuSineTable[(x + menuSinePhase) & 63];
        oled.line(x - 1, prevY, x, y);
        prevY = y;
    }
}

// Случайное направление скорости часов eco: угол 20–70° к горизонтали
// в случайном квадранте (без почти горизонтальных/вертикальных траекторий).
void randomizeEcoClockVelocity() {
    const float sx = random(0, 2) ? 1.0f : -1.0f;
    const float sy = random(0, 2) ? 1.0f : -1.0f;
    const float ang = (20.0f + random(0, 51)) * 0.0174533f;
    ecoClockVx = cosf(ang) * kEcoClockSpeedPxS * sx;
    ecoClockVy = sinf(ang) * kEcoClockSpeedPxS * sy;
}

// После отражения от стены: доворот скорости на случайные ±1–10°
// (угол отражения = угол падения + 1–10°) с сохранением модуля скорости.
// Если доворот увёл траекторию почти на ось — перевыбрать направление
// в том же квадранте, чтобы часы не «ползли» вдоль стены.
void reflectEcoClockVelocity() {
    // Знак случайный: random(0,2) даёт 0 или 1 равновероятно, поэтому
    // доворот бывает как положительным, так и отрицательным.
    const int deltaDeg = (1 + random(0, 10)) * (random(0, 2) ? 1 : -1);
    const float rad = static_cast<float>(deltaDeg) * 0.0174533f;
    const float c = cosf(rad);
    const float s = sinf(rad);
    const float nvx = ecoClockVx * c - ecoClockVy * s;
    const float nvy = ecoClockVx * s + ecoClockVy * c;
    const float minComponent = kEcoClockSpeedPxS * 0.342f;  // sin(20°)
    const bool reAim = fabsf(nvx) < minComponent || fabsf(nvy) < minComponent;
    if (reAim) {
        const float sx = nvx >= 0.0f ? 1.0f : -1.0f;
        const float sy = nvy >= 0.0f ? 1.0f : -1.0f;
        const float ang = (20.0f + random(0, 51)) * 0.0174533f;
        ecoClockVx = cosf(ang) * kEcoClockSpeedPxS * sx;
        ecoClockVy = sinf(ang) * kEcoClockSpeedPxS * sy;
    } else {
        ecoClockVx = nvx;
        ecoClockVy = nvy;
    }
    // Модуль скорости после всех преобразований — в логе для проверки:
    // отражение и доворот его сохраняют, re-aim выставляет тот же модуль.
    const int speed10 = static_cast<int>(
        sqrtf(ecoClockVx * ecoClockVx + ecoClockVy * ecoClockVy) * 10.0f + 0.5f);
    Serial.printf("[ECO] bounce delta=%+d deg speed10=%d%s\n", deltaDeg, speed10,
                  reAim ? " (re-aimed)" : "");
}

// Кадр часов eco в RAM-буфере: текст scale 2 в текущей позиции,
// двоеточие меняет состояние раз в секунду (1 с горит / 1 с нет).
void drawEcoClockText(const char* text) {
    const char* t = (text != nullptr && strlen(text) >= 5) ? text : "--:--";
    const int x = static_cast<int>(ecoClockX);
    const int y = static_cast<int>(ecoClockY);
    const bool colonOn = (millis() % 2000UL) < 1000UL;
    char hours[3] = {t[0], t[1], '\0'};
    char minutes[3] = {t[3], t[4], '\0'};

    oled.clear();
    oled.setScale(2);
    oled.invertText(false);
    oled.setCursorXY(x, y);
    oled.print(hours);
    oled.setCursorXY(x + 24, y);
    oled.print(colonOn ? ":" : " ");
    oled.setCursorXY(x + 36, y);
    oled.print(minutes);
    ecoClockLastDrawnX = x;
    ecoClockLastDrawnY = y;
    ecoClockLastBlink = colonOn;
}

// Меню настроек кнопки FLASH. Раскладка — как у проверенной заставки:
// заголовок в верхнем блоке 16 px, строки scale 1 кратно 8 px по Y,
// маркер/подпись/значение печатаются в фиксированных колонках X.
// (Рамка вокруг заголовка не используется: текст в режиме replace
// стирает пиксели ранее нарисованной рамки в тех же байтах страницы.)
void drawMenuFrame(uint8_t selectedIndex, uint8_t animationMode,
                   bool ledEnabled, uint8_t brightnessPercent) {
    oled.clear();
    oled.setScale(1);
    oled.invertText(false);
    // "НАСТРОЙКИ": 9 символов = 54 px -> x=(128-54)/2=37; по вертикали
    // строка 8 px в блоке 16 px -> y=4 (как заголовок заставки).
    // Звёздочки по краям верхнего блока: x=4 и x=118 (зазор до краёв
    // экрана по 4 px с обеих сторон).
    oled.setCursorXY(4, 4);
    oled.print("*");
    oled.setCursorXY(118, 4);
    oled.print("*");
    oled.setCursorXY(37, 4);
    oled.print("НАСТРОЙКИ");

    const char* animationText = "ВЫКЛ";
    if (animationMode == ANIM_MODE_SNOW) {
        animationText = "СНЕГ";
    } else if (animationMode == ANIM_MODE_GLITCH) {
        animationText = "ГЛИТЧ";
    }
    char brightnessText[8];
    snprintf(brightnessText, sizeof(brightnessText), "%u%%",
             static_cast<unsigned>(brightnessPercent));

    // Строки Y=16/24/32/40: маркер x=2, подпись x=10, значение x=90.
    // Самая длинная подпись "Светодиод:" — 10 символов (60 px, до x=70),
    // значение из пяти символов от x=90 заканчивается на x=120.
    oled.setCursorXY(2, 16);
    oled.print(selectedIndex == 0 ? ">" : " ");
    oled.setCursorXY(10, 16);
    oled.print("Анимация:");
    oled.setCursorXY(90, 16);
    oled.print(animationText);

    oled.setCursorXY(2, 24);
    oled.print(selectedIndex == 1 ? ">" : " ");
    oled.setCursorXY(10, 24);
    oled.print("Светодиод:");
    oled.setCursorXY(90, 24);
    oled.print(ledEnabled ? "ВКЛ" : "ВЫКЛ");

    oled.setCursorXY(2, 32);
    oled.print(selectedIndex == 2 ? ">" : " ");
    oled.setCursorXY(10, 32);
    oled.print("Яркость:");
    oled.setCursorXY(90, 32);
    oled.print(brightnessText);

    oled.setCursorXY(2, 40);
    oled.print(selectedIndex == 3 ? ">" : " ");
    oled.setCursorXY(10, 40);
    oled.print("Выход");

    drawSineWave();
}

}  // namespace

namespace DisplayManager {

bool init() {
    available = false;
    displaySuspended = false;
    ecoPoweredOff = false;
    ecoClockCache[0] = '\0';
    screenMode = ScreenMode::Off;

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
    oled.setContrast(currentContrast);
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
    if (!available || displaySuspended || screenMode == ScreenMode::Menu) return;
    screenMode = ScreenMode::Splash;
    drawSplash();
}

void showWifiConnecting(const char* ssid, uint8_t attempt) {
    (void)ssid;
    (void)attempt;
    if (!available || displaySuspended || screenMode == ScreenMode::Menu) return;
    screenMode = ScreenMode::Splash;
    drawSplash();
}

// Frame builders draw into the RAM buffer only; callers decide between
// a full flush (events) and a lower-block partial flush (animation).
static void drawCheckingFrame(uint8_t progressPercent, const char* stageText,
                              const DisplayStatus& status) {
    oled.clear();
    drawTopLine(status);
    drawSnow();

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
    applyGlitch();
}

void showChecking(uint8_t progressPercent, const char* stageText,
                  const DisplayStatus& status) {
    if (!available || screenMode == ScreenMode::Menu) return;
    if (progressPercent > 100) progressPercent = 100;

    cachedStatus = status;
    cachedProgress = progressPercent;
    cachedStage[0] = '\0';
    if (stageText) strncpy(cachedStage, stageText, sizeof(cachedStage) - 1);
    // Eco: кадр закэширован выше, но не рисуется и не отправляется.
    if (displaySuspended) return;
    screenMode = ScreenMode::Checking;

    drawCheckingFrame(progressPercent, stageText, status);
    flush();
    topColonOnLast = clockColonOn(status.clockValid);
    topColonTracked = true;
}

static void drawStatusFrame(const DisplayStatus& status) {
    oled.clear();
    drawTopLine(status);
    drawSnow();

    if (!status.wifiConnected) {
        drawWifiErrorIcon();
    } else if (status.alarmActive) {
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
    applyGlitch();
}

void showStatus(const DisplayStatus& status) {
    if (!available || screenMode == ScreenMode::Menu) return;
    cachedStatus = status;
    // Eco: кадр закэширован, но не рисуется и не отправляется.
    if (displaySuspended) return;
    screenMode = ScreenMode::Status;
    drawStatusFrame(status);
    flush();
    topColonOnLast = clockColonOn(status.clockValid);
    topColonTracked = true;
}

void showMenu(uint8_t selectedIndex, uint8_t mode, bool ledEnabled,
              uint8_t brightnessPercent) {
    if (!available || displaySuspended) return;
    cachedMenuSelected = selectedIndex;
    cachedMenuAnimation = mode;
    cachedMenuLed = ledEnabled;
    cachedMenuBrightness = brightnessPercent;
    menuParamsValid = true;
    screenMode = ScreenMode::Menu;
    drawMenuFrame(selectedIndex, mode, ledEnabled, brightnessPercent);
    flush();
}

void exitMenu() {
    if (screenMode == ScreenMode::Menu) {
        screenMode = ScreenMode::Off;
    }
}

void setAnimationMode(uint8_t mode) {
    currentAnimationMode = mode > ANIM_MODE_GLITCH ? ANIM_MODE_OFF : mode;
}

uint8_t animationMode() {
    return currentAnimationMode;
}

void setBrightness(uint8_t percent) {
    if (percent < BRIGHTNESS_MIN_PERCENT) percent = BRIGHTNESS_MIN_PERCENT;
    if (percent > BRIGHTNESS_MAX_PERCENT) percent = BRIGHTNESS_MAX_PERCENT;
    currentContrast = static_cast<uint8_t>(
        static_cast<uint16_t>(percent) * 255 / 100);
    if (available && !displaySuspended) {
        oled.setContrast(currentContrast);
    }
}

void setSuspended(bool on) {
    displaySuspended = on;
    // Новое окно eco начнётся с центра и случайного направления.
    ecoClockMoving = false;
    if (!available) return;
    if (on) {
        // Питание сразу не гасим: main покажет часы eco-окна,
        // погасит OLED по истечении окна через setEcoPowerOff(true).
        ecoPoweredOff = false;
    } else {
        ecoPoweredOff = false;
        oled.setPower(true);
        oled.setContrast(currentContrast);
    }
}

void setEcoPowerOff(bool off) {
    if (!available || !displaySuspended || off == ecoPoweredOff) return;
    ecoPoweredOff = off;
    if (off) {
        ecoClockMoving = false;
        oled.setPower(false);
    } else {
        oled.setPower(true);
        oled.setContrast(currentContrast);
    }
}

void showEcoClock(const char* clockText) {
    if (!available || !displaySuspended) return;
    const char* text = clockText != nullptr ? clockText : "--:--";
    if (!ecoPoweredOff && strcmp(ecoClockCache, text) == 0) {
        return;  // та же минута уже на экране, update() двигает дальше сам
    }
    strncpy(ecoClockCache, text, sizeof(ecoClockCache) - 1);
    ecoClockCache[sizeof(ecoClockCache) - 1] = '\0';
    if (!ecoClockMoving) {
        // Старт окна: центр нижнего блока и случайное направление.
        ecoClockX = 34.0f;
        ecoClockY = 32.0f;
        randomizeEcoClockVelocity();
        ecoClockMoving = true;
        ecoClockLastDrawnX = -1;
        ecoClockLastDrawnY = -1;
        lastEcoClockFrameMs = millis();
    }
    if (ecoPoweredOff) {
        ecoPoweredOff = false;
        oled.setPower(true);
        oled.setContrast(currentContrast);
    }
    drawEcoClockText(text);
    flush();
    lastEcoClockFrameMs = millis();
}

bool suspended() {
    return displaySuspended;
}

static void drawCachedFrame() {
    if (screenMode == ScreenMode::Status) {
        drawStatusFrame(cachedStatus);
    } else if (screenMode == ScreenMode::Checking) {
        drawCheckingFrame(cachedProgress, cachedStage, cachedStatus);
    }
}

void update(uint32_t now) {
    if (!available) return;
    if (displaySuspended) {
        // Часы eco-окна: плавное движение с отскоками от границ
        // нижнего блока; перерисовка только при сдвиге на пиксель
        // или смене фазы мигания двоеточия.
        if (ecoPoweredOff || !ecoClockMoving) return;
        // Знаковая разность: lastEcoClockFrameMs мог выставиться через
        // millis() внутри showEcoClock позже loop-now — беззнаковая
        // разность при этом «взрывается» и часы прыгают к стене.
        const int32_t elapsedMs = static_cast<int32_t>(now - lastEcoClockFrameMs);
        if (elapsedMs < static_cast<int32_t>(kEcoClockFrameMs)) {
            return;
        }
        float dt = static_cast<float>(elapsedMs) / 1000.0f;
        lastEcoClockFrameMs = now;
        // После блокирующих участков (проверка HTTP ~1.5 с) не прыгаем
        // вперёд на весь лаг: скорость визуально остаётся постоянной.
        if (dt > 0.1f) {
            dt = 0.1f;
        }
        ecoClockX += ecoClockVx * dt;
        ecoClockY += ecoClockVy * dt;
        bool bounced = false;
        if (ecoClockX < kEcoClockMinX) {
            ecoClockX = kEcoClockMinX;
            ecoClockVx = -ecoClockVx;
            bounced = true;
        } else if (ecoClockX > kEcoClockMaxX) {
            ecoClockX = kEcoClockMaxX;
            ecoClockVx = -ecoClockVx;
            bounced = true;
        }
        if (ecoClockY < kEcoClockMinY) {
            ecoClockY = kEcoClockMinY;
            ecoClockVy = -ecoClockVy;
            bounced = true;
        } else if (ecoClockY > kEcoClockMaxY) {
            ecoClockY = kEcoClockMaxY;
            ecoClockVy = -ecoClockVy;
            bounced = true;
        }
        if (bounced) {
            reflectEcoClockVelocity();
        }
        const int ix = static_cast<int>(ecoClockX);
        const int iy = static_cast<int>(ecoClockY);
        const bool colonOn = (now % 2000UL) < 1000UL;
        if (ix == ecoClockLastDrawnX && iy == ecoClockLastDrawnY
            && colonOn == ecoClockLastBlink) {
            return;
        }
        drawEcoClockText(ecoClockCache);
        flushLower();
        return;
    }
    if (screenMode == ScreenMode::Menu) {
        // Волна в меню не зависит от настройки анимации главного экрана.
        if (!menuParamsValid) return;
        if (static_cast<uint32_t>(now - lastMenuSineFrameMs) < kMenuSineFrameMs) {
            return;
        }
        lastMenuSineFrameMs = now;
        menuSinePhase = static_cast<uint8_t>((menuSinePhase + kMenuSinePhaseStep) & 63);
        drawMenuFrame(cachedMenuSelected, cachedMenuAnimation,
                      cachedMenuLed, cachedMenuBrightness);
        flushMenuBand();
        return;
    }
    if (screenMode != ScreenMode::Status &&
        screenMode != ScreenMode::Checking) {
        return;
    }
    // Мигание двоеточия верхней строки: чётная секунда — горит,
    // нечётная — нет; верхний блок отправляется только при смене состояния.
    const bool colonOn = clockColonOn(cachedStatus.clockValid);
    const bool colonChanged = !topColonTracked || colonOn != topColonOnLast;
    if (currentAnimationMode != ANIM_MODE_OFF) {
        const uint32_t frameMs = currentAnimationMode == ANIM_MODE_GLITCH
            ? kGlitchFrameMs
            : kSnowFrameMs;
        if (static_cast<uint32_t>(now - lastAnimationFrameMs) >= frameMs) {
            lastAnimationFrameMs = now;
            if (currentAnimationMode == ANIM_MODE_SNOW) {
                initSnowIfNeeded();
                advanceSnow(now);
            } else {
                advanceGlitch(now);
            }
            drawCachedFrame();
            flushLower();
            if (colonChanged) {
                flushTop();
                topColonOnLast = colonOn;
                topColonTracked = true;
            }
            return;
        }
    }
    if (colonChanged) {
        // Анимация выключена или кадр не наступил: перестроить кадр
        // в буфере с новым состоянием двоеточия и отправить только верх.
        drawCachedFrame();
        flushTop();
        topColonOnLast = colonOn;
        topColonTracked = true;
    }
}

void clear() {
    if (!available || displaySuspended) return;
    screenMode = ScreenMode::Off;
    oled.clear();
    flush();
}

void setPower(bool on) {
    if (!available) return;
    ecoPoweredOff = !on;
    oled.setPower(on);
    if (on) {
        oled.setContrast(currentContrast);
    }
}

}  // namespace DisplayManager
