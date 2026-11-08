#pragma once

// OLED (SSD1306 0.42" 72x40, on-board, I2C)
constexpr int PIN_OLED_SDA = 5;
constexpr int PIN_OLED_SCL = 6;

// MAX6675 thermocouple module (wire to these pins)
constexpr int PIN_TC_SCK = 4;
constexpr int PIN_TC_CS  = 3;
constexpr int PIN_TC_SO  = 1;

// On-board blue LED (active low)
constexpr int PIN_LED = 8;

// MAX6675 needs >= 220 ms per conversion; 500 ms measured noticeably less noisy than 250 ms
constexpr uint32_t TC_READ_INTERVAL_MS = 500;
