#pragma once
#include <stdint.h>

// --- I2C bus: on-board OLED (0x3C) + touch controller FT6x36 (0x38) ---
constexpr int PIN_I2C_SDA = 5;
constexpr int PIN_I2C_SCL = 6;

// --- Shared SPI bus: 2x MAX6675 + ST7796 LCD ---
constexpr int PIN_SPI_SCK  = 4;
constexpr int PIN_SPI_MISO = 1;   // MAX6675 SO lines only; leave LCD SDO unconnected
constexpr int PIN_SPI_MOSI = 7;   // LCD SDI only

constexpr int PIN_TC1_CS = 9;    // BOOT strap pin: CS idles high, which keeps normal boot
constexpr int PIN_TC2_CS = 20;
constexpr int PIN_LCD_CS = 10;
constexpr int PIN_LCD_DC = 21;
// LCD RESET, LCD backlight and touch RST are tied to 3V3 (no GPIO).

// --- Heater MOSFET gate (active high, 10k pull-down on the gate) ---
constexpr int PIN_HEATER = 0;

// On-board blue LED (active low)
constexpr int PIN_LED = 8;

// --- Analog inputs (ADC1; only GPIO0-4 have an ADC on the C3) ---
// Knobs (potentiometers): AIN1 sets the target temperature, AIN2 the maximum
// rate of change. Wiper voltage is mapped linearly from 0 to AIN_FULL_MV.
constexpr int PIN_AIN1 = 2;   // strapping pin: don't drive it low at reset
constexpr int PIN_AIN2 = 3;
constexpr uint32_t AIN_READ_INTERVAL_MS = 100;
constexpr int AIN_SAMPLES = 16;          // averaged per reading
constexpr float AIN_SMOOTHING = 0.15f;   // exponential smoothing per reading (1 = none)
constexpr int AIN_FULL_MV = 2450;        // reading at the knob's full turn; the C3 ADC tops out near 2.5 V

constexpr float TARGET_MIN_C = 0, TARGET_MAX_C = 1200, TARGET_STEP_C = 5;
constexpr float RATE_MIN = 1, RATE_MAX = 20, RATE_STEP = 0.5f;   // °C per minute

// --- Auto mode controller (regulates TC1; TC2 only takes part in the safety trips) ---
// The furnace is well insulated and the heater very strong (measured at 70 °C:
// full power would heat it ~28 °C/s, holding takes ~0.09%), and heat shows on
// TC1 only 30-60 s later, by an amount that varies. So the controller mostly
// feeds forward the power the setpoint needs (losses + ramp), and the PID only
// trims, gently enough to wait out the delay. Output is 0..1.
constexpr float CTRL_FF_LOSS = 0.000035f;   // hold power per °C above CTRL_AMBIENT_C
constexpr float CTRL_FF_RAD = 0.042f;       // radiated hold power per (K/1000)^4: 10% held 865 °C
constexpr float CTRL_FF_HEAT = 29.2f;       // °C/s the furnace rises per unit of power
constexpr float CTRL_AMBIENT_C = 20.0f;
constexpr float CTRL_KP = 0.0005f;        // output per °C of error
constexpr float CTRL_KI = 0.0000015f;     // output per °C·s of accumulated error
constexpr float CTRL_KD = 0;              // output per °C/s of rise
constexpr float CTRL_D_SMOOTHING = 0.05f; // smoothing of the derivative per reading (1 = none)
constexpr float CTRL_MAX_POWER = 0.10f;   // cap on heater power in Auto and Manual
// These are defaults: gains set over the API with save=1 are kept in NVS.
// Heater output is slow time-proportioning: on for power × window once per window.
// Long pulses switch cleanly (MOSFET, SSR or relay); the furnace smooths the ripple.
constexpr uint32_t HEATER_WINDOW_MS = 10000;
constexpr uint32_t HEATER_MIN_ON_MS = 10;   // shorter pulses are saved up (≥ one mains half-cycle)
constexpr float CTRL_MAX_LEAD_C = 20;     // setpoint waits if TC1 lags it by more than this
constexpr float CTRL_APPROACH_S = 180;    // setpoint eases into the target with this time constant,
                                          // so heat still in transit doesn't overshoot it

// MAX6675 needs >= 220 ms per conversion; 500 ms measured noticeably less noisy than 250 ms
constexpr uint32_t TC_READ_INTERVAL_MS = 500;
// Slow-probe compensation: the probe's time constant in seconds (time to cover
// 63% of a sudden temperature step). 0 = off: show and use the raw reading.
// With it on, display, chart and AUTO use the compensated estimate; the safety
// trips check both raw and compensated values. Measure tau before enabling it
// (see README); too large a value overshoots and amplifies noise.
constexpr float TC1_TAU_S = 0;
constexpr float TC2_TAU_S = 0;
constexpr int TC_SLOPE_SAMPLES = 16;   // slope fitted over this many readings (16 x 0.5 s = 8 s)
constexpr uint32_t TC_SPI_HZ = 1000000;   // MAX6675 max is 4.3 MHz, MAX31856 5 MHz
#ifndef LCD_SPI_HZ_OVERRIDE
constexpr uint32_t LCD_SPI_HZ = 40000000;
#else
constexpr uint32_t LCD_SPI_HZ = LCD_SPI_HZ_OVERRIDE;
#endif

// Heater is forced off if either thermocouple faults or exceeds this.
// TC1 is a MAX31856 (type K to 1372 °C).
constexpr float HEATER_MAX_C = 1250.0f;
static_assert(TARGET_MAX_C < HEATER_MAX_C, "target range must stay below the trip temperature");
static_assert(HEATER_MAX_C < 1372.0f, "trip temperature must be within the MAX31856's type K range");
// TC2 is a MAX6675: it reads at most 1023.75 °C and sticks there when hotter,
// so a TC2 reading at full scale also forces the heater off.
constexpr float TC2_FULL_SCALE_C = 1023.75f;

// LCD: ST7796, 320x480 native portrait, used in landscape (480x320).
constexpr int LCD_ROTATION = 1;
constexpr bool LCD_INVERT = true;     // IPS panels usually need inversion; flip if colours look negative
constexpr bool LCD_BGR = false;       // flip if red and blue are swapped

// Touch: raw FT6x36 coords are native portrait. Adjust until taps land where
// you touch (raw + mapped coords are printed on serial for each tap).
constexpr bool TOUCH_SWAP_XY  = true;
constexpr bool TOUCH_INVERT_X = false;
constexpr bool TOUCH_INVERT_Y = true;

// --- Network. Defaults come from the [furnace] section of platformio.ini
// (or furnace_local.ini) as -DFURNACE_* build flags; the fallbacks here apply
// when building without them. Empty means "use the fallback".
// They take effect on first boot and whenever they change; settings saved on
// the web page win until then.
#ifndef FURNACE_WIFI_SSID
#define FURNACE_WIFI_SSID ""
#endif
#ifndef FURNACE_WIFI_PASS
#define FURNACE_WIFI_PASS ""
#endif
#ifndef FURNACE_AP_SSID
#define FURNACE_AP_SSID ""
#endif
#ifndef FURNACE_AP_PASS
#define FURNACE_AP_PASS ""
#endif
#ifndef FURNACE_HOSTNAME
#define FURNACE_HOSTNAME ""
#endif
#ifndef FURNACE_WEB_USER
#define FURNACE_WEB_USER ""
#endif
#ifndef FURNACE_WEB_PASS
#define FURNACE_WEB_PASS ""
#endif
constexpr const char *orDefault(const char *v, const char *d) { return v[0] ? v : d; }

constexpr const char *FACTORY_WEB_PASS = "furnace";   // the web page warns while this is in use
constexpr const char *DEFAULT_STA_SSID = FURNACE_WIFI_SSID;   // empty = access point only
constexpr const char *DEFAULT_STA_PASS = FURNACE_WIFI_PASS;
constexpr const char *DEFAULT_AP_SSID  = orDefault(FURNACE_AP_SSID, "TubeFurnace");
constexpr const char *DEFAULT_AP_PASS  = orDefault(FURNACE_AP_PASS, "furnace-setup");  // 8..63 chars
constexpr const char *DEFAULT_HOSTNAME = orDefault(FURNACE_HOSTNAME, "tube-furnace");  // <host>.local
constexpr const char *DEFAULT_WEB_USER = orDefault(FURNACE_WEB_USER, "admin");
constexpr const char *DEFAULT_WEB_PASS = orDefault(FURNACE_WEB_PASS, FACTORY_WEB_PASS); // also OTA
constexpr uint32_t STA_CONNECT_TIMEOUT_MS = 20000;  // then open the setup access point
constexpr uint32_t STA_RETRY_MS = 30000;            // keep retrying the network meanwhile
constexpr uint32_t AP_LINGER_MS = 60000;            // keep the access point this long after joining

// Web chart history kept in RAM: 3600 x 2 s = 2 hours.
constexpr uint32_t HISTORY_INTERVAL_MS = 2000;
constexpr int HISTORY_LEN = 3600;
