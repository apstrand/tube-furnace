#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <MAX6675.h>
#include "config.h"

// 0.42" 72x40 SSD1306. The _ER variant handles the panel's offset in RAM.
U8G2_SSD1306_72X40_ER_F_HW_I2C display(U8G2_R0, U8X8_PIN_NONE);
MAX6675 thermocouple(PIN_TC_SCK, PIN_TC_CS, PIN_TC_SO);

static void drawTemperature(bool ok, float c) {
    char buf[16];
    display.clearBuffer();

    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(0, 7, "TEMP C");

    if (ok) {
        snprintf(buf, sizeof(buf), "%.1f", c);
        display.setFont(u8g2_font_logisoso16_tn);
        int w = display.getStrWidth(buf);
        display.drawStr((72 - w) / 2, 32, buf);
    } else {
        display.setFont(u8g2_font_6x12_tr);
        display.drawStr(6, 28, "NO PROBE");
    }

    display.sendBuffer();
}

void setup() {
    Serial.begin(115200);
    pinMode(PIN_LED, OUTPUT);
    digitalWrite(PIN_LED, HIGH);  // off

    Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
    Wire.beginTransmission(0x3C);
    Serial.printf("OLED at 0x3C: %s\n", Wire.endTransmission() == 0 ? "found" : "NOT found");
    display.begin();
    display.setContrast(255);
    display.clearBuffer();
    display.setFont(u8g2_font_6x12_tr);
    display.drawStr(0, 12, "Tube");
    display.drawStr(0, 26, "Furnace");
    display.sendBuffer();

    thermocouple.begin();
    delay(500);  // let the MAX6675 finish its first conversion
}

void loop() {
    static uint32_t last = 0;
    uint32_t now = millis();
    if (now - last < TC_READ_INTERVAL_MS) return;
    last = now;

    float c = 0;
    bool ok = thermocouple.read(c);
    drawTemperature(ok, c);

    if (ok) Serial.printf("temp_c=%.2f\n", c);
    else    Serial.println("temp_c=nan (thermocouple open)");

    digitalWrite(PIN_LED, !digitalRead(PIN_LED));  // heartbeat
}
