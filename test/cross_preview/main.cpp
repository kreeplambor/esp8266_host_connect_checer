#include <Arduino.h>
#include <Wire.h>
#include <GyverOLED.h>

// Width study for the status-alarm cross drawn with GyverOLED primitives,
// the same way as the final status-ok check: each diagonal is a bundle of
// 3 lines shifted -1/0/+1 px vertically, ends closed with filled circles
// r=1. Height (y=7..41 in the 64x48 field at (0,16)) and thickness stay
// fixed; only the horizontal span narrows: 36 / 28 / 20 px.

static GyverOLED<SSD1306_128x64, OLED_BUFFER> oled(0x3C);

static const int ICON_X = 0;
static const int ICON_Y = 16;
static const int TOP_Y = 7;
static const int BOTTOM_Y = 41;

struct Variant {
    const char* name;
    const char* descr;
    int leftX;
    int rightX;
};

static const Variant VARIANTS[] = {
    {"A", "w36", 14, 50},
    {"B", "w28", 18, 46},
    {"C", "w20", 22, 42},
};
static const int VARIANT_COUNT = 3;
static const unsigned long VARIANT_MS = 3000;

void drawCross(const Variant& v) {
    const int half = 1;
    for (int dy = -half; dy <= half; ++dy) {
        oled.line(ICON_X + v.leftX, ICON_Y + TOP_Y + dy,
                  ICON_X + v.rightX, ICON_Y + BOTTOM_Y + dy);
        oled.line(ICON_X + v.rightX, ICON_Y + TOP_Y + dy,
                  ICON_X + v.leftX, ICON_Y + BOTTOM_Y + dy);
    }
    oled.circle(ICON_X + v.leftX, ICON_Y + TOP_Y, half, OLED_FILL);
    oled.circle(ICON_X + v.rightX, ICON_Y + TOP_Y, half, OLED_FILL);
    oled.circle(ICON_X + v.leftX, ICON_Y + BOTTOM_Y, half, OLED_FILL);
    oled.circle(ICON_X + v.rightX, ICON_Y + BOTTOM_Y, half, OLED_FILL);
}

void showVariant(int index) {
    const Variant& v = VARIANTS[index];
    oled.clear();
    drawCross(v);

    oled.setScale(1);
    oled.setCursorXY(70, 24);
    oled.print(v.name);
    oled.setCursorXY(70, 36);
    oled.print(v.descr);

    oled.update();
    Serial.printf("variant %s (%s) x=%d..%d\n", v.name, v.descr, v.leftX, v.rightX);
}

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println();
    Serial.println(F("cross_preview: width study A/B/C"));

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

    showVariant(0);
}

void loop() {
    static int index = 0;
    static unsigned long lastMs = 0;
    unsigned long now = millis();
    if (now - lastMs >= VARIANT_MS) {
        lastMs = now;
        index = (index + 1) % VARIANT_COUNT;
        showVariant(index);
    }
}
