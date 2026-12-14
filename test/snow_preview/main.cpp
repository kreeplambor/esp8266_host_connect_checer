#include <Arduino.h>
#include <Wire.h>
#include <GyverOLED.h>

#include "../../bitmaps/wifi-100.h"

// Snowfall preview, stage 2 (plan.md): chosen snow base from stage 1
// (36 flakes, fast fall, slant direction shifting every 2s) over
// NON-EMPTY screens, comparing readability corrections:
//
//   A base   no correction: snow drawn first, foreground over it
//            (text erase snow inside glyph cells, icon drawn additive)
//   B strokes snow skipped within 1px of text rects and 2px of icon
//            strokes; flakes flow around glyphs and icon lines
//   C zones  snow skipped inside whole foreground zones (icon bbox
//            and text rows expanded); flakes visibly pass *behind*
//            the foreground blocks
//
// Foreground cycles every 6s: OK (check) -> Alarm (cross, inverted
// title) -> Checking (scale-2 stage text + progress bar). Variant
// cycles every 18s (3 foregrounds). The top block shows the variant
// code instead of "Wi-Fi"; clock and RSSI icon stay as in production.
// Snow parameters are identical in every variant: 36 flakes, period
// 1-2 frames/px (every 3rd flake 2px steps), frame 150ms, wind slant
// +1/-1 px per 2px fallen switching right->none->left->none every 2s.
// Particles persist across foreground switches, reinit per variant.
// Partial flush time is measured and printed at variant switches.

static GyverOLED<SSD1306_128x64, OLED_BUFFER> oled(0x3C);

static const int SNOW_TOP_Y = 16;
static const int SNOW_BOTTOM_Y = 63;
static const int SNOW_HEIGHT = SNOW_BOTTOM_Y - SNOW_TOP_Y + 1;  // 48
static const uint8_t MAX_FLAKES = 36;
static const unsigned long FRAME_MS = 150;
static const unsigned long FG_MS = 6000;
static const unsigned long VARIANT_MS = FG_MS * 3;

enum MaskMode : uint8_t {
    MASK_NONE = 0,     // snow under foreground, no skipping
    MASK_STROKES = 1,  // skip near text rects / icon strokes
    MASK_ZONES = 2,    // skip inside whole foreground zones
};

struct Variant {
    const char* title;   // shown in the top block instead of "Wi-Fi"
    const char* descr;   // Serial log
    MaskMode mask;
};

// Snow base is fixed for all variants (chosen stage-1 variant D).
static const Variant VARIANTS[] = {
    {"A база",  "no mask, snow under foreground",        MASK_NONE},
    {"B маска", "skip near text rects and icon strokes", MASK_STROKES},
    {"C зоны",  "skip inside icon/text zones",           MASK_ZONES},
};
static const int VARIANT_COUNT = sizeof(VARIANTS) / sizeof(VARIANTS[0]);

enum FgMode : uint8_t { FG_OK = 0, FG_ALARM = 1, FG_CHECKING = 2 };
static const char* const FG_NAMES[] = {"ok", "alarm", "checking"};

struct Flake {
    uint8_t x;
    uint8_t y;
    uint8_t counter;   // frames since last step
    uint8_t period;    // frames per step (1..2)
    uint8_t step;      // px per step (1 or 2)
    uint8_t fallAcc;   // px fallen since last slant shift
};

static Flake flakes[MAX_FLAKES];
static uint32_t rngState = 1;

static uint32_t rngNext() {
    rngState = rngState * 1664525UL + 1013904223UL;
    return rngState >> 16;
}

static void respawn(Flake& f, bool anywhere, uint8_t index) {
    f.x = static_cast<uint8_t>(rngNext() % 128);
    f.y = anywhere ? static_cast<uint8_t>(SNOW_TOP_Y + rngNext() % SNOW_HEIGHT)
                   : static_cast<uint8_t>(SNOW_TOP_Y);
    f.period = static_cast<uint8_t>(1 + rngNext() % 2);
    f.counter = anywhere ? static_cast<uint8_t>(rngNext() % f.period) : 0;
    f.step = (index % 3 == 0) ? 2 : 1;
    f.fallAcc = 0;
}

static void initFlakes() {
    rngState = millis() ^ 0x9E3779B9UL;
    for (uint8_t i = 0; i < MAX_FLAKES; ++i) respawn(flakes[i], true, i);
}

// Wind slant of the chosen base: sign cycles every 2s through
// right -> vertical -> left -> vertical, +1px x per 2px fallen.
static int8_t shiftDirection() {
    switch ((millis() / 2000UL) % 4UL) {
        case 0: return 1;
        case 2: return -1;
        default: return 0;
    }
}

static void advanceFlakes() {
    const int8_t dir = shiftDirection();
    for (uint8_t i = 0; i < MAX_FLAKES; ++i) {
        Flake& f = flakes[i];
        if (++f.counter < f.period) continue;
        f.counter = 0;
        f.y += f.step;
        f.fallAcc += f.step;
        if (dir != 0) {
            while (f.fallAcc >= 2) {
                f.fallAcc -= 2;
                int x = static_cast<int>(f.x) + dir;
                if (x > 127) x -= 128;
                if (x < 0) x += 128;
                f.x = static_cast<uint8_t>(x);
            }
        } else {
            f.fallAcc = 0;
        }
        if (f.y > SNOW_BOTTOM_Y) {
            uint8_t overshoot = static_cast<uint8_t>(f.y - SNOW_BOTTOM_Y - 1);
            respawn(f, false, i);
            f.y = static_cast<uint8_t>(SNOW_TOP_Y + overshoot);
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

static void drawCheck() {  // production coords, origin adapted to absolute y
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
    oled.circle(18, 23, 1, OLED_FILL);
    oled.circle(46, 23, 1, OLED_FILL);
    oled.circle(18, 57, 1, OLED_FILL);
    oled.circle(46, 57, 1, OLED_FILL);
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
// Readability masks
// ---------------------------------------------------------------------

struct Rect {
    int x0, y0, x1, y1;
};

static bool inRect(int x, int y, const Rect& r, int expand) {
    return x >= r.x0 - expand && x <= r.x1 + expand &&
           y >= r.y0 - expand && y <= r.y1 + expand;
}

static float pointSegDist2(int px, int py, int x0, int y0, int x1, int y1) {
    float vx = static_cast<float>(x1 - x0);
    float vy = static_cast<float>(y1 - y0);
    float wx = static_cast<float>(px - x0);
    float wy = static_cast<float>(py - y0);
    float len2 = vx * vx + vy * vy;
    float t = len2 > 0 ? (wx * vx + wy * vy) / len2 : 0.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    float dx = wx - t * vx;
    float dy = wy - t * vy;
    return dx * dx + dy * dy;
}

static bool nearIconStrokes(int x, int y, FgMode fg) {
    const float maxDist2 = 4.0f;  // 2 px
    if (fg == FG_OK) {
        return pointSegDist2(x, y, 11, 40, 22, 59) <= maxDist2 ||
               pointSegDist2(x, y, 22, 59, 52, 24) <= maxDist2;
    }
    if (fg == FG_ALARM) {
        return pointSegDist2(x, y, 18, 23, 46, 57) <= maxDist2 ||
               pointSegDist2(x, y, 46, 23, 18, 57) <= maxDist2;
    }
    return false;
}

static bool nearText(int x, int y, FgMode fg, int expand) {
    if (fg == FG_CHECKING) {
        Rect stage{3, 44, 3 + static_cast<int>(utf8Length(CHECK_STAGE)) * 12 - 1, 59};
        return inRect(x, y, stage, expand);
    }
    const char* statusText = (fg == FG_ALARM) ? STATUS_TEXT_ALARM : STATUS_TEXT_OK;
    Rect status{126 - static_cast<int>(utf8Length(statusText)) * 6, 24, 126, 31};
    if (inRect(x, y, status, expand)) return true;
    for (int i = 0; i < 3; ++i) {
        Rect line{126 - static_cast<int>(utf8Length(DURATION_LINES[i])) * 6,
                  40 + i * 8, 126, 47 + i * 8};
        if (inRect(x, y, line, expand)) return true;
    }
    return false;
}

static bool snowMasked(int x, int y, MaskMode mask, FgMode fg) {
    if (mask == MASK_NONE) return false;
    if (mask == MASK_STROKES) {
        return nearText(x, y, fg, 1) || nearIconStrokes(x, y, fg);
    }
    // MASK_ZONES: whole icon bbox expanded + text rects with margin,
    // progress bar zone on the Checking screen.
    if (fg != FG_CHECKING) {
        Rect iconZone{8, 20, 55, 62};
        if (inRect(x, y, iconZone, 0)) return true;
    } else {
        const int xEnd = CHECK_PERCENT * 125 / 100;
        Rect bar{0, 61, xEnd + 2, 63};
        if (inRect(x, y, bar, 2)) return true;
    }
    return nearText(x, y, fg, 2);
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

static int variantIndex = 0;
static FgMode fgMode = FG_OK;
static unsigned long lastVariantMs = 0;
static unsigned long lastFgMs = 0;

// Snow first, foreground over it; mask variants additionally skip
// masked flakes. Animated frames send only the lower block; the top
// block (variant title) is refreshed with a full flush on switches.
static void drawFrame(bool fullFlush) {
    const Variant& v = VARIANTS[variantIndex];
    oled.clear();
    drawTopLine(v.title);

    for (uint8_t i = 0; i < MAX_FLAKES; ++i) {
        if (!snowMasked(flakes[i].x, flakes[i].y, v.mask, fgMode)) {
            oled.dot(flakes[i].x, flakes[i].y);
        }
    }
    drawForeground(fgMode);

    if (fullFlush) {
        oled.update();
    } else {
        unsigned long t0 = micros();
        oled.update(0, SNOW_TOP_Y, 127, SNOW_BOTTOM_Y);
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
    initFlakes();
    drawFrame(true);
    const Variant& v = VARIANTS[variantIndex];
    Serial.printf("variant %s (%s) fg=%s\n", v.title, v.descr, FG_NAMES[fgMode]);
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
    Serial.println(F("snow_preview stage2: readability masks A-C over ok/alarm/checking"));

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
        advanceFlakes();
        drawFrame(false);
    }
    yield();
}
