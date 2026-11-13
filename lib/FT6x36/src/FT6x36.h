#pragma once
#include <Arduino.h>
#include <Wire.h>

// Minimal FT6x36 / FT6336 capacitive touch reader (first touch point only).
// Uses Arduino Wire so it can share the I2C bus with other Wire users.
class FT6x36 {
public:
    explicit FT6x36(TwoWire &wire, uint8_t addr = 0x38) : wire_(wire), addr_(addr) {}

    // Call after wire.begin(). Returns true if the controller answers.
    bool begin();

    // Returns true while touched, with raw (native portrait) coordinates.
    bool read(uint16_t &x, uint16_t &y);

private:
    TwoWire &wire_;
    uint8_t addr_;
};
