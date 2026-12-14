#include <Arduino.h>
#include <Wire.h>
#include <GyverOLED.h>

#include "../../bitmaps/wifi-100.h"

// Glitch preview, round 1 (plan.md): choose max rectangle size and
// area fill of the lower block (y=16..63) on hardware. Four presets
// cycle every 18 s (each shows OK -> Alarm -> Checking foregrounds
// of the production status screen, 6 s each):
//   P1 32x12  ~8%   P2 48x18 ~15%   P3 72x28 ~25%   P4 128x48 ~40%
// Timings are identical for all presets and random: quiet pause
// 1..4 s, burst 1..3 frames (frame 150 ms), both re-rolled after
// every phase. Each burst frame generates a fresh rectangle set
// whose total area reaches the preset fill target (overlaps make
// the actually covered pixel share slightly lower). Rectangles are
// a mix of blocks (w/h random up to the preset maxima) and thin
// horizontal slices (h 2..8 px, w = preset maxW). Inversion is a
// real XOR of the RAM buffer bytes under each rectangle, applied
// after the foreground, before the partial flush of the lower
// block. Partial flush time is measured and printed at switches.

static GyverOLED<SSD1306_128x64, OLED_BUFFER> oled(0x3C);

static const int GLITCH_TOP_Y = 16;
static const int GLITCH_BOTTOM_Y = 63;
static const int GLITCH_HEIGHT = GLITCH_BOTTOM_Y - GLITCH_TOP_Y + 1;  // 48
static const int LOWER_AREA = 128 * GLITCH_HEIGHT;                    // 6144
static const unsigned long FRAME_MS = 150;
static const unsigned long FG_MS = 6000;
static const unsigned long VARIANT_MS = FG_MS * 3;

// Round-1 timings: same random ranges for every preset.
static const uint32_t PAUSE_MIN_MS = 1000;
static const uint32_t PAUSE_MAX_MS = 4000;
static const uint8_t BURST_MIN_FRAMES = 1;
static const uint8_t BURST_MAX_FRAMES = 3;

struct Variant {
    const char* title;
    const char* descr;
    uint8_t maxW;
    uint8_t maxH;
    uint8_t fillPercent;
};

static const Variant VARIANTS[] = {
    {"P1", "32x12 ~8%", 32, 12, 8},
    {"P2", "48x18 ~15%", 48, 18, 15},
    {"P3", "72x28 ~25%", 72, 28, 25},
    {"P4", "128x48 ~40%", 128, 48, 40},
};
static const int VARIANT_COUNT = sizeof(VARIANTS) / sizeof(VARIANTS[0]);

enum FgMode : uint8_t { FG_OK = 0, FG_ALARM = 1, FG_CHECKING = 2 };
static const char* const FG_NAMES[] = {"ok", "alarm", "checking"};

// ---------------------------------------------------------------------
// Glitch state: quiet <-> burst, durations re-rolled every phase
// ---------------------------------------------------------------------

static const uint8_t MAX_RECTS = 16;

struct GlitchRect {
    uint8_t x;
    uint8_t y;  // absolute, 16..63
    uint8_t w;
    uint8_t h;
};

static GlitchRect glitchRects[MAX_RECTS];
static uint8_t glitchRectCount = 0;

enum class GlitchPhase : uint8_t { Quiet, Burst };
static GlitchPhase glitchPhase = GlitchPhase::Quiet;
static uint32_t glitchQuietUntilMs = 0;
static uint8_t glitchFramesLeft = 0;

static uint32_t rngState = 1;

static uint32_t rngNext() {
    rngState = rngState * 1664525UL + 1013904223UL;
    return rngState >> 16;
}

static int rngRange(int minValue, int maxValue) {
    if (maxValue <= minValue) return minValue;
    return minValue + static_cast<int>(rngNext() % (maxValue - minValue + 1));
}

static int variantIndex = 0;

static void generateGlitchRects() {
    const Variant& v = VARIANTS[variantIndex];
    const int targetArea = static_cast<int>(v.fillPercent) * LOWER_AREA / 100;
    int areaSum = 0;
    uint8_t count = 0;
    while (areaSum < targetArea && count < MAX_RECTS) {
        int w, h;
        if (rngNext() % 3 == 0) {  // thin horizontal slice
            w = v.maxW;
            const int sliceMaxH = v.maxH < 8 ? v.maxH : 8;
            h = rngRange(2, sliceMaxH);
        } else {  // free block
            w = rngRange(4, v.maxW);
            h = rngRange(3, v.maxH);
        }
        GlitchRect& r = glitchRects[count];
        r.w = static_cast<uint8_t>(w);
        r.h = static_cast<uint8_t>(h);
        r.x = static_cast<uint8_t>(w >= 128 ? 0 : rngRange(0, 128 - w));
        r.y = static_cast<uint8_t>(GLITCH_TOP_Y + rngRange(0, GLITCH_HEIGHT - h));
        areaSum += w * h;
        ++count;
    }
    glitchRectCount = count;
}

static void resetGlitchPhase(uint32_t now) {
    glitchPhase = GlitchPhase::Quiet;
    glitchRectCount = 0;
    glitchFramesLeft = 0;
    glitchQuietUntilMs = now + rngRange(PAUSE_MIN_MS, PAUSE_MAX_MS);
}

// Advances the phase machine once per animation frame. On burst
// frames a fresh rectangle set is generated (flicker); when the
// burst ends the next quiet pause is rolled.
static void advanceGlitch(uint32_t now) {
    if (glitchPhase == GlitchPhase::Quiet) {
        if (static_cast<int32_t>(now - glitchQuietUntilMs) < 0) {
            glitchRectCount = 0;
            return;
        }
        glitchPhase = GlitchPhase::Burst;
        glitchFramesLeft = static_cast<uint8_t>(
            rngRange(BURST_MIN_FRAMES, BURST_MAX_FRAMES));
    }
    generateGlitchRects();
    if (--glitchFramesLeft == 0) {
        glitchPhase = GlitchPhase::Quiet;
        glitchQuietUntilMs = now + rngRange(PAUSE_MIN_MS, PAUSE_MAX_MS);
    }
}

// Inverts every pixel under the active rectangles by XOR-ing the
// SSD1306 RAM buffer. Relies on the GyverOLED 1.6.4 buffer layout
// (public _oled_buffer): byte index = x*8 + (y>>3), each byte holds
// 8 vertical pixels of one column, LSB on top. Pages fully inside
// a rectangle use mask 0xFF, edge pages a partial bit mask. This
// preview verifies that layout on hardware before production use.
static void applyGlitch() {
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
                const int bottom = y1 < ((page << 3) + 7) ? y1 : ((page << 3) + 7);
                const int span = bottom - top + 1;
                const uint8_t mask = span >= 8
                    ? 0xFF
                    : static_cast<uint8_t>(((1u << span) - 1u) << (top - (page << 3)));
                oled._oled_buffer[x * 8 + page] ^= mask;
            }
        }
    }
}

// ---------------------------------------------------------------------
// Fake production foreground (copied layout/coords from display_manager)
// ---------------------------------------------------------------------

static size_t utf8Length(const char* text) {
    size_t count = 0;
    for (const uint8_t* p = reinterpret_cast<const uint8_t*>(text); *p; ++p) {
        if ((*p & 0xC0) != 0x80) ++count;
    }
    return count;
}

static void printRightAligned(const char* text, int y) {
    int width = static_cast<int>(utf8Length(text)) * 6;
    oled.setCursorXY(126 - width, y);
    oled.print(text);
}

static const char* const STATUS_TEXT_OK = "Без аварий";
static const char* const STATUS_TEXT_ALARM = "Авария";
static const char* const DURATION_LINES[] = {"12 дней", "03 часа", "27 минут"};
static const char* const CHECK_STAGE = "ожидание";
static const int CHECK_PERCENT = 70;

static void drawTopLine(const char* variantTitle) {
    oled.setScale(1);
    oled.setCursorXY(3, 4);
    oled.print(variantTitle);

    oled.setCursorXY(50, 4);
    oled.print("12:34");
    oled.drawBitmap(102, 4, wifiIcon100, 24, 8, BITMAP_NORMAL, BUF_ADD);

    oled.rect(0, 0, 127, 15, OLED_STROKE);
}

static void drawCheck() {  // production coords, absolute y
    for (int dy = -1; dy <= 1; ++dy) {
        oled.line(11, 40 + dy, 22, 59 + dy);
        oled.line(22, 59 + dy, 52, 24 + dy);
    }
    oled.circle(22, 59, 1, OLED_FILL);
    oled.circle(11, 40, 1, OLED_FILL);
    oled.circle(52, 24, 1, OLED_FILL);
}

static void drawCross() {
    for (int dy = -1; dy <= 1; ++dy) {
        oled.line(18, 23 + dy, 46, 57 + dy);
        oled.line(46, 23 + dy, 18, 57 + dy);
    }
    oled.circle(18, 57, 1, OLED_FILL);
    oled.circle(46, 57, 1, OLED_FILL);
    oled.circle(18, 23, 1, OLED_FILL);
    oled.circle(46, 23, 1, OLED_FILL);
}

static void drawForeground(FgMode fg) {
    if (fg == FG_CHECKING) {
        oled.setScale(2);
        oled.setCursorXY(3, 44);
        oled.print(CHECK_STAGE);
        const int xEnd = CHECK_PERCENT * 125 / 100;
        oled.rect(0, 61, xEnd, 61, OLED_FILL);
        oled.rect(0, 62, xEnd + 1, 62, OLED_FILL);
        oled.rect(0, 63, xEnd + 2, 63, OLED_FILL);
        return;
    }

    const bool alarm = (fg == FG_ALARM);
    if (alarm) drawCross(); else drawCheck();

    oled.setScale(1);
    const char* statusText = alarm ? STATUS_TEXT_ALARM : STATUS_TEXT_OK;
    if (alarm) oled.invertText(true);
    printRightAligned(statusText, 24);
    if (alarm) oled.invertText(false);

    printRightAligned(DURATION_LINES[0], 40);
    printRightAligned(DURATION_LINES[1], 48);
    printRightAligned(DURATION_LINES[2], 56);
}

// ---------------------------------------------------------------------
// Frame rendering / variant & foreground switching
// ---------------------------------------------------------------------

static unsigned long flushSumUs = 0;
static unsigned long flushMaxUs = 0;
static unsigned long flushCount = 0;

static void printFlushStats() {
    if (flushCount == 0) return;
    Serial.printf("  partial flush: avg %lu us, max %lu us over %lu frames\n",
                  flushSumUs / flushCount, flushMaxUs, flushCount);
    flushSumUs = 0;
    flushMaxUs = 0;
    flushCount = 0;
}

static FgMode fgMode = FG_OK;
static unsigned long lastVariantMs = 0;
static unsigned long lastFgMs = 0;

// Foreground first, glitch XOR on top, then flush. Animated frames
// send only the lower block; the top block (variant title) is
// refreshed with a full flush on preset switches.
static void drawFrame(bool fullFlush) {
    const Variant& v = VARIANTS[variantIndex];
    oled.clear();
    drawTopLine(v.title);
    drawForeground(fgMode);
    applyGlitch();

    if (fullFlush) {
        oled.update();
    } else {
        unsigned long t0 = micros();
        oled.update(0, GLITCH_TOP_Y, 127, GLITCH_BOTTOM_Y);
        unsigned long dt = micros() - t0;
        flushSumUs += dt;
        if (dt > flushMaxUs) flushMaxUs = dt;
        ++flushCount;
    }
}

static void switchVariant(int index) {
    printFlushStats();
    variantIndex = index;
    fgMode = FG_OK;
    unsigned long now = millis();
    lastVariantMs = now;
    lastFgMs = now;
    resetGlitchPhase(now);
    drawFrame(true);
    const Variant& v = VARIANTS[variantIndex];
    Serial.printf("variant %s (%s) maxRect=%ux%u fill=%u%% fg=ok\n",
                  v.title, v.descr, v.maxW, v.maxH, v.fillPercent);
}

static void switchForeground() {
    fgMode = static_cast<FgMode>((fgMode + 1) % 3);
    drawFrame(false);  // top block unchanged, lower block covers fg
    Serial.printf("  fg=%s\n", FG_NAMES[fgMode]);
}

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println();
    Serial.println(F("glitch_preview_size round 1: rect size/fill presets P1-P4 over ok/alarm/checking"));

    Wire.begin(14, 12);
    Wire.beginTransmission(0x3C);
    bool present = (Wire.endTransmission() == 0);
    Serial.printf("OLED probe 0x3C: %s\n", present ? "OK" : "FAIL");
    if (!present) return;

    oled.init(14, 12);
    Wire.setClock(400000);
    oled.clear();
    oled.setContrast(127);
    oled.autoPrintln(false);
    oled.setPower(true);

    rngState = millis() ^ 0x9E3779B9UL;
    switchVariant(0);
}

void loop() {
    static unsigned long lastFrameMs = 0;
    unsigned long now = millis();

    if (now - lastVariantMs >= VARIANT_MS) {
        lastFrameMs = now;
        switchVariant((variantIndex + 1) % VARIANT_COUNT);
        return;
    }
    if (now - lastFgMs >= FG_MS) {
        lastFgMs = now;
        lastFrameMs = now;
        switchForeground();
        return;
    }
    if (now - lastFrameMs >= FRAME_MS) {
        lastFrameMs = now;
        advanceGlitch(now);
        drawFrame(false);
    }
    yield();
}
