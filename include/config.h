#pragma once
#include <stdint.h>

// --- I2C bus: on-board OLED (0x3C) + touch controller FT6x36 (0x38) ---
constexpr int PIN_I2C_SDA = 5;
constexpr int PIN_I2C_SCL = 6;

// --- Shared SPI bus: 2x MAX6675 + ST7796 LCD ---
constexpr int PIN_SPI_SCK  = 4;
constexpr int PIN_SPI_MISO = 1;   // MAX6675 SO lines only; leave LCD SDO unconnected
constexpr int PIN_SPI_MOSI = 7;   // LCD SDI only

constexpr int PIN_TC1_CS = 3;
constexpr int PIN_TC2_CS = 20;
constexpr int PIN_LCD_CS = 10;
constexpr int PIN_LCD_DC = 21;
// LCD RESET, LCD backlight and touch RST are tied to 3V3 (no GPIO).

// --- Heater MOSFET gate (active high, 10k pull-down on the gate) ---
constexpr int PIN_HEATER = 0;

// On-board blue LED (active low)
constexpr int PIN_LED = 8;

// MAX6675 needs >= 220 ms per conversion; 500 ms measured noticeably less noisy than 250 ms
constexpr uint32_t TC_READ_INTERVAL_MS = 500;
constexpr uint32_t TC_SPI_HZ = 1000000;   // MAX6675 max is 4.3 MHz
#ifndef LCD_SPI_HZ_OVERRIDE
constexpr uint32_t LCD_SPI_HZ = 40000000;
#else
constexpr uint32_t LCD_SPI_HZ = LCD_SPI_HZ_OVERRIDE;
#endif

// Heater is forced off if either thermocouple faults or exceeds this.
constexpr float HEATER_MAX_C = 900.0f;

// LCD: ST7796, 320x480 native portrait, used in landscape (480x320).
constexpr int LCD_ROTATION = 1;
constexpr bool LCD_INVERT = true;     // IPS panels usually need inversion; flip if colours look negative
constexpr bool LCD_BGR = false;       // flip if red and blue are swapped

// Touch: raw FT6x36 coords are native portrait. Adjust until taps land where
// you touch (raw + mapped coords are printed on serial for each tap).
constexpr bool TOUCH_SWAP_XY  = true;
constexpr bool TOUCH_INVERT_X = false;
constexpr bool TOUCH_INVERT_Y = true;
