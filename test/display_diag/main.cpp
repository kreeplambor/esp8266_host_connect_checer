#include <Arduino.h>
#include <Wire.h>
#include <GyverOLED.h>

static GyverOLED<SSD1306_128x64, OLED_BUFFER> oled(0x3C);

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println();
    Serial.println(F("Nested frames diagnostic"));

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

    // Five nested frames: insets 0, 2, 4, 6, 8 px.
    for (int i = 0; i < 5; i++) {
        int inset = i * 2;
        oled.rect(inset, inset, 127 - inset, 63 - inset, OLED_STROKE);
    }

    oled.setScale(1);
    oled.setCursorXY(52, 28);
    oled.print("FRAMES");

    oled.update();
    Serial.println(F("Nested frames drawn: 0,2,4,6,8 px insets"));
}

void loop() {
    delay(1000);
}
