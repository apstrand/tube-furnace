#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <driver/gpio.h>
#include <esp_timer.h>
#include <Preferences.h>
#include <MAX6675.h>
#include <MAX31856.h>
#include <FT6x36.h>
#include "config.h"
#include "lcd.h"
#include "app.h"
#include "control.h"
#include "probe.h"
#include "net.h"

// 0.42" 72x40 SSD1306. The _ER variant handles the panel's offset in RAM.
U8G2_SSD1306_72X40_ER_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE);
LGFX lcd;
LGFX_Sprite tempSprite(&lcd);
LGFX_Sprite infoSprite(&lcd);
FT6x36 touch(Wire);
MAX31856 tc1(SPI, PIN_TC1_CS, TC_SPI_HZ);
MAX6675 tc2(SPI, PIN_TC2_CS, TC_SPI_HZ);

static Reading r1, r2;         // compensated (equal to raw when TCx_TAU_S is 0)
static Reading raw1, raw2;     // straight from the converters
static LagComp<TC_SLOPE_SAMPLES> comp1(TC1_TAU_S), comp2(TC2_TAU_S);
static Mode mode = Mode::Off;
static bool heaterOn = false;
static float power = 0;            // 0..1
static float manualPower = 1;      // 0..1, Manual mode
static RampPI pid;
static const char *tripReason = nullptr;
static int ainMv[2] = {0, 0};
static float target = TARGET_MIN_C, rate = RATE_MIN;
static float knobTarget = -1000, knobRate = -1000;   // last values the knobs set
static bool remoteTarget = false;   // target/rate set over the API until a knob moves
static float maxC = HEATER_MAX_C;   // trip temperature; can be lowered over the API

// Landscape layout (480x320)
constexpr int TEMP_Y = 40, TEMP_W = 230, TEMP_H = 110;
constexpr int INFO_X = 5, INFO_Y = 156, INFO_W = 470, INFO_H = 44;
constexpr int STATUS_Y = 202, STATUS_H = 18;
constexpr int BTN_Y = 222, BTN_W = 230, BTN_H = 74;
constexpr int BTN_MAN_X = 5, BTN_AUTO_X = 250;

const char *modeName(Mode m) {
    switch (m) {
        case Mode::Manual: return "manual";
        case Mode::Auto: return "auto";
        default: return "off";
    }
}

// Heater output: slow time-proportioning. Every HEATER_WINDOW_MS the heater is
// switched on for power × window, then off by a one-shot timer, so even 0.1%
// is one clean 10 ms pulse instead of a stream of 100 µs ones. Pulses shorter
// than HEATER_MIN_ON_MS are carried over until they add up to one.
static bool heaterOk = false;              // heater timers created
static esp_timer_handle_t windowTimer, offTimer;
static volatile float heaterPower = 0;  // 0..1, read at each window start
static float heaterCarryUs = 0;         // energy owed from skipped short pulses

static void heaterOffCb(void *) { gpio_set_level((gpio_num_t)PIN_HEATER, 0); }

static void heaterWindowCb(void *) {
    float p = heaterPower;
    if (p <= 0) {
        heaterCarryUs = 0;
        gpio_set_level((gpio_num_t)PIN_HEATER, 0);
        return;
    }
    const float windowUs = HEATER_WINDOW_MS * 1000.0f;
    float onUs = fminf(p * windowUs + heaterCarryUs, windowUs);
    if (onUs < HEATER_MIN_ON_MS * 1000.0f) {
        heaterCarryUs = onUs;
        return;
    }
    heaterCarryUs = 0;
    esp_timer_stop(offTimer);
    gpio_set_level((gpio_num_t)PIN_HEATER, 1);
    if (onUs < windowUs) esp_timer_start_once(offTimer, (uint64_t)onUs);
    if (heaterPower <= 0) gpio_set_level((gpio_num_t)PIN_HEATER, 0);  // switched off meanwhile
}

// Heater power from `power`, capped at max power; 0 unless Manual or Auto.
// Switching to 0 turns the heater off at once; other changes take effect at the next window.
static void applyOutput(uint32_t) {
    float p = (mode == Mode::Off || !heaterOk) ? 0 : fminf(power, pid.cap);
    if (p == heaterPower) return;
    heaterPower = p;
    heaterOn = p > 0;
    if (p <= 0) {
        if (heaterOk) esp_timer_stop(offTimer);
        gpio_set_level((gpio_num_t)PIN_HEATER, 0);
    }
}

static bool heaterBegin() {
    esp_timer_create_args_t off = {}, win = {};
    off.callback = heaterOffCb;
    off.name = "heater_off";
    win.callback = heaterWindowCb;
    win.name = "heater_win";
    return esp_timer_create(&off, &offTimer) == ESP_OK &&
           esp_timer_create(&win, &windowTimer) == ESP_OK &&
           esp_timer_start_periodic(windowTimer, HEATER_WINDOW_MS * 1000ULL) == ESP_OK;
}

static void drawOled() {
    char buf[16];
    oled.clearBuffer();
    oled.setFont(u8g2_font_5x7_tr);
    if (mode == Mode::Auto) snprintf(buf, sizeof(buf), "TC1 AUTO %3.0f%%", power * 100);
    else snprintf(buf, sizeof(buf), mode == Mode::Manual ? "TC1  MAN ON" : "TC1");
    oled.drawStr(0, 7, buf);
    if (r1.ok) {
        snprintf(buf, sizeof(buf), "%.1f", r1.c);
        oled.setFont(u8g2_font_helvB10_tr);
        int w = oled.getStrWidth(buf);
        oled.drawStr((72 - w) / 2, 21, buf);
    } else {
        oled.setFont(u8g2_font_6x12_tr);
        oled.drawStr(12, 21, "NO PROBE");
    }
    // Bottom line: raw knob readings in mV, AIN1 left, AIN2 right.
    oled.setFont(u8g2_font_8x13_tr);
    snprintf(buf, sizeof(buf), "%d", ainMv[0]);
    oled.drawStr(0, 38, buf);
    snprintf(buf, sizeof(buf), "%d", ainMv[1]);
    oled.drawStr(72 - oled.getStrWidth(buf), 38, buf);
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
    s.drawString(buf, TEMP_W / 2, TEMP_H / 2 + 10);
    s.pushSprite(x, TEMP_Y);
}

// Row under the temperatures: target, max rate, setpoint, power.
static void drawInfo() {
    auto &s = infoSprite;
    s.fillSprite(TFT_BLACK);
    char v[4][16];
    snprintf(v[0], sizeof(v[0]), "%.0f C", target);
    snprintf(v[1], sizeof(v[1]), "%.1f C/min", rate);
    if (mode == Mode::Auto) snprintf(v[2], sizeof(v[2]), "%.0f C", pid.setpoint());
    else snprintf(v[2], sizeof(v[2]), "--");
    snprintf(v[3], sizeof(v[3]), "%.0f%%", power * 100);
    const char *labels[] = {remoteTarget ? "Target (remote)" : "Target", "Max rate", "Setpoint", "Power"};
    static const int xs[] = {0, 105, 245, 360};
    for (int i = 0; i < 4; i++) {
        s.setTextDatum(textdatum_t::top_left);
        s.setFont(&fonts::Font2);
        s.setTextColor(TFT_DARKGREY);
        s.drawString(labels[i], xs[i] + 4, 0);
        s.setFont(&fonts::FreeSansBold12pt7b);
        s.setTextColor(i < 2 ? TFT_YELLOW : (mode == Mode::Off ? TFT_DARKGREY : TFT_WHITE));
        s.drawString(v[i], xs[i] + 4, 18);
    }
    s.pushSprite(INFO_X, INFO_Y);
}

static void drawStatus() {
    lcd.fillRect(0, STATUS_Y, 480, STATUS_H, TFT_BLACK);
    if (tripReason) {
        lcd.setFont(&fonts::FreeSans9pt7b);
        lcd.setTextDatum(textdatum_t::middle_center);
        lcd.setTextColor(TFT_RED);
        lcd.drawString(tripReason, 240, STATUS_Y + STATUS_H / 2);
    }
}

static void drawButton(int x, const char *label, bool active, uint16_t activeBg) {
    uint16_t bg = active ? activeBg : lcd.color565(60, 60, 60);
    lcd.fillRoundRect(x, BTN_Y, BTN_W, BTN_H, 12, bg);
    lcd.setTextDatum(textdatum_t::middle_center);
    lcd.setTextColor(TFT_WHITE);
    lcd.setFont(&fonts::FreeSansBold18pt7b);
    lcd.drawString(label, x + BTN_W / 2, BTN_Y + 28);
    lcd.setFont(&fonts::FreeSans9pt7b);
    lcd.drawString(active ? "ON" : "off", x + BTN_W / 2, BTN_Y + 58);
}

static void drawButtons() {
    drawButton(BTN_MAN_X, "MANUAL", mode == Mode::Manual, TFT_RED);
    drawButton(BTN_AUTO_X, "AUTO", mode == Mode::Auto, lcd.color565(220, 110, 0));
}

// Bottom line: network address, or the setup access point to join.
static void drawNet() {
    lcd.fillRect(0, 302, 480, 18, TFT_BLACK);
    lcd.setFont(&fonts::Font2);
    lcd.setTextDatum(textdatum_t::middle_center);
    lcd.setTextColor(TFT_LIGHTGREY);
    lcd.drawString(netInfo().c_str(), 240, 311);
}

static void drawStatic() {
    lcd.fillScreen(TFT_BLACK);
    lcd.setFont(&fonts::FreeSansBold12pt7b);
    lcd.setTextDatum(textdatum_t::top_center);
    lcd.setTextColor(TFT_CYAN);
    lcd.drawString("TUBE FURNACE  (deg C)", 240, 10);
    drawButtons();
}

static void setMode(Mode m) {
    if (m == mode) return;
    mode = m;
    if (m == Mode::Auto) pid.start(r1.c);
    power = m == Mode::Manual ? fminf(manualPower, pid.cap) : 0;
    applyOutput(millis());
    drawButtons();
    drawInfo();
    Serial.printf("mode %s\n", modeName(m));
}

// Reason the heater may not run now, or nullptr.
static const char *unsafeReason() {
    if (!heaterOk) return "Heater timer failed";
    if (!r1.ok || !r2.ok) return "Thermocouple fault";
    if (raw2.c >= TC2_FULL_SCALE_C) return "TC2 at full scale";
    if (fmaxf(r1.c, raw1.c) > maxC || fmaxf(r2.c, raw2.c) > maxC) return "Over temperature";
    return nullptr;
}

AppStatus appStatus() {
    bool a = mode == Mode::Auto;
    return {r1, r2, raw1, raw2, mode, heaterOn, power, manualPower, target, rate, remoteTarget,
            a ? pid.setpoint() : 0.0f, a ? pid.pTerm() : 0.0f, a ? pid.iTerm() : 0.0f, a ? pid.dTerm() : 0.0f,
            a ? pid.ffTerm() : 0.0f, pid.gains.kp, pid.gains.ki, pid.gains.kd, pid.gains.ffLoss, pid.gains.ffRad, pid.gains.ffHeat, maxC, pid.cap, tripReason, ainMv[0], ainMv[1]};
}

const char *appSetManualPower(float p) {
    if (!(p >= 0 && p <= 1)) return "power must be 0..1";
    manualPower = p;
    if (mode == Mode::Manual) power = fminf(p, pid.cap);
    Serial.printf("manual power %.0f%%\n", p * 100);
    return nullptr;
}

const char *appSetTarget(float t, float r) {
    if (!(t >= TARGET_MIN_C && t <= TARGET_MAX_C)) return "target out of range";
    if (!(r >= 0.1f && r <= 100)) return "rate must be 0.1..100 C/min";
    target = t;
    rate = r;
    remoteTarget = true;
    drawInfo();
    Serial.printf("remote target %.1f C, rate %.1f C/min\n", t, r);
    return nullptr;
}

void appUseKnobs() {
    remoteTarget = false;
    target = knobTarget;
    rate = knobRate;
    drawInfo();
    Serial.println("target and rate back on the knobs");
}

static void loadGains() {
    Preferences p;
    p.begin("ctrl", true);
    pid.gains.kp = p.getFloat("kp", CTRL_KP);
    pid.gains.ki = p.getFloat("ki", CTRL_KI);
    pid.gains.kd = p.getFloat("kd", CTRL_KD);
    pid.gains.ffLoss = p.getFloat("ff_loss", CTRL_FF_LOSS);
    pid.gains.ffRad = p.getFloat("ff_rad", CTRL_FF_RAD);
    pid.gains.ffHeat = p.getFloat("ff_heat", CTRL_FF_HEAT);
    pid.cap = p.getFloat("max_power", CTRL_MAX_POWER);
    p.end();
}

const char *appSetMaxPower(float pw, bool save) {
    if (!(pw > 0 && pw <= 1)) return "max_power must be above 0 and at most 100";
    pid.cap = pw;
    if (mode == Mode::Manual) power = fminf(manualPower, pw);
    if (save) {
        Preferences p;
        p.begin("ctrl", false);
        p.putFloat("max_power", pw);
        p.end();
    }
    Serial.printf("max power %.2f%%%s\n", pw * 100, save ? " (saved)" : "");
    return nullptr;
}

const char *appSetGains(float kp, float ki, float kd, float ffLoss, float ffRad, float ffHeat, bool save) {
    if (!(kp >= 0 && kp <= 10 && ki >= 0 && ki <= 1 && kd >= 0 && kd <= 1000)) return "gain out of range";
    if (!(ffLoss >= 0 && ffLoss <= 0.01f && ffRad >= 0 && ffRad <= 1 && ffHeat >= 0 && ffHeat <= 100000)) return "feed-forward out of range";
    pid.gains = {kp, ki, kd, ffLoss, ffRad, ffHeat};
    if (save) {
        Preferences p;
        p.begin("ctrl", false);
        p.putFloat("kp", kp);
        p.putFloat("ki", ki);
        p.putFloat("kd", kd);
        p.putFloat("ff_loss", ffLoss);
        p.putFloat("ff_rad", ffRad);
        p.putFloat("ff_heat", ffHeat);
        p.end();
    }
    Serial.printf("gains kp=%g ki=%g kd=%g ff_loss=%g ff_rad=%g ff_heat=%g%s\n", kp, ki, kd, ffLoss, ffRad, ffHeat,
                  save ? " (saved)" : "");
    return nullptr;
}

const char *appSetMaxC(float c) {
    if (!(c >= 30 && c <= HEATER_MAX_C)) return "max_c must be 30..HEATER_MAX_C";
    maxC = c;
    Serial.printf("trip temperature %.1f C\n", c);
    return nullptr;
}

const char *appSetMode(Mode m) {
    const char *refuse = m == Mode::Off ? nullptr : unsafeReason();
    tripReason = refuse;
    if (!refuse) setMode(m);
    drawStatus();
    return refuse;
}

void appHeaterOff(const char *why) {
    setMode(Mode::Off);
    tripReason = why;
    drawStatus();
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
        if (y >= BTN_Y && y < BTN_Y + BTN_H) {
            if (x >= BTN_MAN_X && x < BTN_MAN_X + BTN_W)
            {
                if (mode != Mode::Manual) manualPower = 1;   // the touch button is always full power
                appSetMode(mode == Mode::Manual ? Mode::Off : Mode::Manual);
            }
            else if (x >= BTN_AUTO_X && x < BTN_AUTO_X + BTN_W)
                appSetMode(mode == Mode::Auto ? Mode::Off : Mode::Auto);
        }
    }
    wasDown = down;
}

// Smooths a knob reading and maps it to lo..hi in `step` increments. The value
// only changes once the knob moves most of a step, so noise can't make it flicker.
static float knob(float &smoothed, float current, int mv, float lo, float hi, float step) {
    smoothed = smoothed < 0 ? mv : smoothed + AIN_SMOOTHING * (mv - smoothed);
    float frac = constrain(smoothed / AIN_FULL_MV, 0.0f, 1.0f);
    float v = lo + frac * (hi - lo);
    if (fabsf(v - current) < step * 0.75f) return current;
    return constrain(lo + roundf((v - lo) / step) * step, lo, hi);
}

// Reads the knobs; logs and redraws when the target or rate changes.
static void pollAnalog() {
    static const int pins[] = {PIN_AIN1, PIN_AIN2};
    static float smoothed[] = {-1, -1};
    static bool first = true;
    for (int i = 0; i < 2; i++) {
        uint32_t sum = 0;
        for (int n = 0; n < AIN_SAMPLES; n++) sum += analogReadMilliVolts(pins[i]);
        ainMv[i] = sum / AIN_SAMPLES;
    }
    float t = knob(smoothed[0], first ? -1000 : knobTarget, ainMv[0], TARGET_MIN_C, TARGET_MAX_C, TARGET_STEP_C);
    float r = knob(smoothed[1], first ? -1000 : knobRate, ainMv[1], RATE_MIN, RATE_MAX, RATE_STEP);
    first = false;
    if (t != knobTarget || r != knobRate) {
        if (t != knobTarget) Serial.printf("ain1_mv=%d target_c=%.0f\n", ainMv[0], t);
        if (r != knobRate) Serial.printf("ain2_mv=%d rate_c_per_min=%.1f\n", ainMv[1], r);
        knobTarget = t;
        knobRate = r;
        if (remoteTarget) Serial.println("knob moved: target and rate back on the knobs");
        remoteTarget = false;   // turning a knob always takes control back
        target = t;
        rate = r;
        drawInfo();
    }
}

// Forces the heater off on any thermocouple fault or over-temperature.
static void safetyCheck() {
    const char *why = unsafeReason();
    if (why && mode != Mode::Off) {
        setMode(Mode::Off);
        tripReason = why;
        drawStatus();
        Serial.printf("heater tripped: %s\n", why);
    }
}

void setup() {
    // Heater off first thing (gate also has a pull-down for boot/reset).
    pinMode(PIN_HEATER, OUTPUT);
    digitalWrite(PIN_HEATER, LOW);
    heaterOk = heaterBegin();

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
    infoSprite.createSprite(INFO_W, INFO_H);
    drawStatic();

    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);  // ~0-2.5 V usable range on the C3
    pollAnalog();
    drawInfo();

    SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, -1);
    gpio_pullup_en((gpio_num_t)PIN_SPI_MISO);  // no chip answering reads 0xFFFF, not 0 °C
    bool tc1Found = tc1.begin();
    tc2.begin();
    delay(500);  // let both finish their first conversion
    Serial.printf("TC1 MAX31856: %s\n", tc1Found ? "found" : "NOT found");

    Serial.printf("heater window %u ms, min pulse %u ms: %s\n", (unsigned)HEATER_WINDOW_MS, (unsigned)HEATER_MIN_ON_MS, heaterOk ? "ok" : "FAILED, heater disabled");
    if (!heaterOk) tripReason = "Heater timer failed";
    loadGains();
    netBegin();
}

void loop() {
    static uint32_t lastTc = 0, lastTouch = 0, lastAin = 0;
    uint32_t now = millis();

    netLoop();
    applyOutput(now);

    if (now - lastAin >= AIN_READ_INTERVAL_MS) {
        lastAin = now;
        pollAnalog();
    }

    if (now - lastTouch >= 30) {
        lastTouch = now;
        pollTouch();
    }

    if (now - lastTc < TC_READ_INTERVAL_MS) return;
    float dt = (now - lastTc) / 1000.0f;
    lastTc = now;

    raw1.ok = tc1.read(raw1.c);
    raw2.ok = tc2.read(raw2.c);
    auto compensate = [now](const Reading &raw, LagComp<TC_SLOPE_SAMPLES> &c) {
        if (!raw.ok) {
            c.reset();
            return raw;
        }
        return Reading{true, c.update(now / 1000.0f, raw.c)};
    };
    r1 = compensate(raw1, comp1);
    r2 = compensate(raw2, comp2);
    safetyCheck();
    if (mode == Mode::Auto) power = pid.update(r1.c, target, rate, dt);
    applyOutput(now);
    netRecord(appStatus());

    drawTemp(0 * 245 + 5, "TC1", r1);
    drawTemp(1 * 245 + 5, "TC2", r2);
    drawInfo();
    drawOled();
    static String shownNet;
    if (netInfo() != shownNet) {
        shownNet = netInfo();
        drawNet();
    }

    auto fmt = [](const Reading &r, char *b, size_t n) {
        if (r.ok) snprintf(b, n, "%.2f", r.c);
        else snprintf(b, n, "nan");
    };
    char a[12], b[12];
    fmt(r1, a, sizeof(a));
    fmt(r2, b, sizeof(b));
    if (TC1_TAU_S > 0 || TC2_TAU_S > 0)
        Serial.printf("tc1_raw_c=%.2f tc2_raw_c=%.2f ", raw1.c, raw2.c);
    Serial.printf("tc1_c=%s tc2_c=%s mode=%s sp_c=%.1f power=%.0f%% target_c=%.0f rate=%.1f\n", a, b,
                  modeName(mode), mode == Mode::Auto ? pid.setpoint() : NAN, power * 100, target, rate);

    digitalWrite(PIN_LED, !digitalRead(PIN_LED));  // heartbeat
}
