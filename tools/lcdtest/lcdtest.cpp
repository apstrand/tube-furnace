// LCD bring-up test: only the ST7796, no other SPI users. Cycles solid colours.
// Build/flash: pio run -e lcdtest -t upload
#include <Arduino.h>
#include "config.h"
#include "lcd.h"

LGFX lcd;

void setup() {
    pinMode(PIN_HEATER, OUTPUT);
    digitalWrite(PIN_HEATER, LOW);
    Serial.begin(115200);
    while (!Serial && millis() < 4000) delay(10);
    Serial.printf("lcdtest: SPI %lu Hz, init=%d\n", (unsigned long)LCD_SPI_HZ, lcd.init());
    lcd.setRotation(LCD_ROTATION);
}

void loop() {
    static const struct { uint16_t c; const char *n; } cols[] = {
        {TFT_RED, "red"}, {TFT_GREEN, "green"}, {TFT_BLUE, "blue"}, {TFT_WHITE, "white"}};
    for (auto &k : cols) {
        lcd.fillScreen(k.c);
        lcd.setTextColor(TFT_BLACK, k.c);
        lcd.setFont(&fonts::FreeSansBold24pt7b);
        lcd.drawString(k.n, 20, 20);
        Serial.printf("fill %s\n", k.n);
        delay(1500);
    }
}
