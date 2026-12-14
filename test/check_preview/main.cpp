#include <Arduino.h>
#include <Wire.h>
#include <GyverOLED.h>

// Angle study for the chosen L2 check (bundle x3 + filled circles, vertex
// near the bottom of the screen, no frame). The three variants share the
// vertex and thickness and differ only in how steeply the arms converge:
// interior angle at the vertex approx. 71/58/47 degrees.

static GyverOLED<SSD1306_128x64, OLED_BUFFER> oled(0x3C);

// Icon field inside the production status screen.
static const int ICON_X = 0;
static const int ICON_Y = 16;

struct Variant {
    const char* name;
    const char* descr;
    int p1x, p1y;    // left arm end
    int pvx, pvy;    // vertex
    int p2x, p2y;    // right arm end
};

static const Variant VARIANTS[] = {
    {"A", "~71 deg", 11, 24, 22, 43, 52, 8},
    {"B", "~58 deg", 14, 23, 22, 43, 48, 7},
    {"C", "~47 deg", 17, 25, 22, 43, 42, 10},
};
static const int VARIANT_COUNT = 3;
static const unsigned long VARIANT_MS = 3000;

void drawCheck(const Variant& v) {
    const int half = 1;  // L2 bundle: 3 lines shifted -1/0/+1
    for (int dy = -half; dy <= half; ++dy) {
        oled.line(ICON_X + v.p1x, ICON_Y + v.p1y + dy,
                  ICON_X + v.pvx, ICON_Y + v.pvy + dy);
        oled.line(ICON_X + v.pvx, ICON_Y + v.pvy + dy,
                  ICON_X + v.p2x, ICON_Y + v.p2y + dy);
    }
    oled.circle(ICON_X + v.pvx, ICON_Y + v.pvy, half, OLED_FILL);
    oled.circle(ICON_X + v.p1x, ICON_Y + v.p1y, half, OLED_FILL);
    oled.circle(ICON_X + v.p2x, ICON_Y + v.p2y, half, OLED_FILL);
}

void showVariant(int index) {
    const Variant& v = VARIANTS[index];
    oled.clear();
    drawCheck(v);

    oled.setScale(1);
    oled.setCursorXY(70, 24);
    oled.print(v.name);
    oled.setCursorXY(70, 36);
    oled.print(v.descr);

    oled.update();
    Serial.printf("variant %s (%s) p1=(%d,%d) pv=(%d,%d) p2=(%d,%d)\n",
                  v.name, v.descr, v.p1x, v.p1y, v.pvx, v.pvy, v.p2x, v.p2y);
}

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println();
    Serial.println(F("check_preview: L2 angle study A/B/C"));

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
