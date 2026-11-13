#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <driver/gpio.h>
#include <MAX6675.h>
#include <FT6x36.h>
#include "config.h"
#include "lcd.h"

// 0.42" 72x40 SSD1306. The _ER variant handles the panel's offset in RAM.
U8G2_SSD1306_72X40_ER_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE);
LGFX lcd;
LGFX_Sprite tempSprite(&lcd);
FT6x36 touch(Wire);
MAX6675 tc1(SPI, PIN_TC1_CS, TC_SPI_HZ);
MAX6675 tc2(SPI, PIN_TC2_CS, TC_SPI_HZ);

struct Reading {
    bool ok = false;
    float c = 0;
};
static Reading r1, r2;
static bool heaterOn = false;
static const char *tripReason = nullptr;

// Landscape layout (480x320)
constexpr int TEMP_Y = 50, TEMP_W = 230, TEMP_H = 130;
constexpr int BTN_X = 40, BTN_Y = 220, BTN_W = 400, BTN_H = 80;

static void setHeater(bool on) {
    heaterOn = on;
    digitalWrite(PIN_HEATER, on ? HIGH : LOW);
}

static void drawOled() {
    char buf[16];
    oled.clearBuffer();
    oled.setFont(u8g2_font_5x7_tr);
    oled.drawStr(0, 7, heaterOn ? "TC1  HEAT" : "TC1");
    if (r1.ok) {
        snprintf(buf, sizeof(buf), "%.1f", r1.c);
        oled.setFont(u8g2_font_logisoso16_tn);
        int w = oled.getStrWidth(buf);
        oled.drawStr((72 - w) / 2, 32, buf);
    } else {
        oled.setFont(u8g2_font_6x12_tr);
        oled.drawStr(6, 28, "NO PROBE");
    }
    oled.sendBuffer();
}

static void drawTemp(int x, const char *label, const Reading &r) {
    auto &s = tempSprite;
    s.fillSprite(TFT_BLACK);
    s.drawRoundRect(0, 0, TEMP_W, TEMP_H, 8, TFT_DARKGREY);
    s.setTextDatum(textdatum_t::top_left);
    s.setFont(&fonts::FreeSansBold12pt7b);
    s.setTextColor(TFT_LIGHTGREY);
    s.drawString(label, 10, 8);

    s.setTextDatum(textdatum_t::middle_center);
    char buf[16];
    if (r.ok) {
        snprintf(buf, sizeof(buf), "%.1f", r.c);
        s.setFont(&fonts::FreeSansBold24pt7b);
        s.setTextColor(TFT_WHITE);
    } else {
        snprintf(buf, sizeof(buf), "OPEN");
        s.setFont(&fonts::FreeSansBold18pt7b);
        s.setTextColor(TFT_ORANGE);
    }
    s.drawString(buf, TEMP_W / 2, TEMP_H / 2 + 12);
    s.pushSprite(x, TEMP_Y);
}

static void drawStatus() {
    lcd.fillRect(0, 186, 480, 28, TFT_BLACK);
    if (tripReason) {
        lcd.setFont(&fonts::FreeSans12pt7b);
        lcd.setTextDatum(textdatum_t::middle_center);
        lcd.setTextColor(TFT_RED);
        lcd.drawString(tripReason, 240, 200);
    }
}

static void drawButton() {
    uint16_t bg = heaterOn ? TFT_RED : lcd.color565(60, 60, 60);
    lcd.fillRoundRect(BTN_X, BTN_Y, BTN_W, BTN_H, 12, bg);
    lcd.setFont(&fonts::FreeSansBold18pt7b);
    lcd.setTextDatum(textdatum_t::middle_center);
    lcd.setTextColor(TFT_WHITE);
    lcd.drawString(heaterOn ? "HEATER ON" : "HEATER OFF", BTN_X + BTN_W / 2, BTN_Y + BTN_H / 2);
}

static void drawStatic() {
    lcd.fillScreen(TFT_BLACK);
    lcd.setFont(&fonts::FreeSansBold12pt7b);
    lcd.setTextDatum(textdatum_t::top_center);
    lcd.setTextColor(TFT_CYAN);
    lcd.drawString("TUBE FURNACE  (deg C)", 240, 12);
    drawButton();
}

// Maps raw portrait touch coords to screen coords. See TOUCH_* in config.h.
static void mapTouch(uint16_t rx, uint16_t ry, int &x, int &y) {
    int w = lcd.width(), h = lcd.height();
    x = rx;
    y = ry;
    if (TOUCH_SWAP_XY) std::swap(x, y);
    if (TOUCH_INVERT_X) x = w - 1 - x;
    if (TOUCH_INVERT_Y) y = h - 1 - y;
}

static void pollTouch() {
    static bool wasDown = false;
    uint16_t rx, ry;
    bool down = touch.read(rx, ry);
    if (down && !wasDown) {  // act on touch-down only
        int x, y;
        mapTouch(rx, ry, x, y);
        Serial.printf("touch raw=(%u,%u) screen=(%d,%d)\n", rx, ry, x, y);
        if (x >= BTN_X && x < BTN_X + BTN_W && y >= BTN_Y && y < BTN_Y + BTN_H) {
            if (!heaterOn && (!r1.ok || !r2.ok)) {
                tripReason = "Thermocouple fault";  // refuse to turn on
            } else {
                tripReason = nullptr;
                setHeater(!heaterOn);
                drawButton();
            }
            drawStatus();
        }
    }
    wasDown = down;
}

// Forces the heater off on any thermocouple fault or over-temperature.
static void safetyCheck() {
    const char *why = nullptr;
    if (!r1.ok || !r2.ok) why = "Thermocouple fault";
    else if (r1.c > HEATER_MAX_C || r2.c > HEATER_MAX_C) why = "Over temperature";
    if (why && heaterOn) {
        setHeater(false);
        tripReason = why;
        drawStatus();
        drawButton();
        Serial.printf("heater tripped: %s\n", why);
    }
}

void setup() {
    // Heater off first thing (gate also has a pull-down for boot/reset).
    pinMode(PIN_HEATER, OUTPUT);
    digitalWrite(PIN_HEATER, LOW);

    Serial.begin(115200);
    pinMode(PIN_LED, OUTPUT);
    digitalWrite(PIN_LED, HIGH);  // off

    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
    Wire.beginTransmission(0x3C);
    Serial.printf("OLED at 0x3C: %s\n", Wire.endTransmission() == 0 ? "found" : "NOT found");
    Serial.printf("Touch at 0x38: %s\n", touch.begin() ? "found" : "NOT found");
    oled.begin();
    oled.setBusClock(400000);
    oled.setContrast(255);
    oled.clearBuffer();
    oled.setFont(u8g2_font_6x12_tr);
    oled.drawStr(0, 12, "Tube");
    oled.drawStr(0, 26, "Furnace");
    oled.sendBuffer();

    // LCD first, then the Arduino SPI user on the same bus and pins.
    lcd.init();
    lcd.setRotation(LCD_ROTATION);
    tempSprite.createSprite(TEMP_W, TEMP_H);
    drawStatic();

    SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, -1);
    gpio_pullup_en((gpio_num_t)PIN_SPI_MISO);  // no chip answering reads 0xFFFF, not 0 °C
    tc1.begin();
    tc2.begin();
    delay(500);  // let the MAX6675s finish their first conversion
}

void loop() {
    static uint32_t lastTc = 0, lastTouch = 0;
    uint32_t now = millis();

    if (now - lastTouch >= 30) {
        lastTouch = now;
        pollTouch();
    }

    if (now - lastTc < TC_READ_INTERVAL_MS) return;
    lastTc = now;

    r1.ok = tc1.read(r1.c);
    r2.ok = tc2.read(r2.c);
    safetyCheck();

    drawTemp(0 * 245 + 5, "TC1", r1);
    drawTemp(1 * 245 + 5, "TC2", r2);
    drawOled();

    auto fmt = [](const Reading &r, char *b, size_t n) {
        if (r.ok) snprintf(b, n, "%.2f", r.c);
        else snprintf(b, n, "nan");
    };
    char a[12], b[12];
    fmt(r1, a, sizeof(a));
    fmt(r2, b, sizeof(b));
    Serial.printf("tc1_c=%s tc2_c=%s heater=%d\n", a, b, heaterOn);

    digitalWrite(PIN_LED, !digitalRead(PIN_LED));  // heartbeat
}
