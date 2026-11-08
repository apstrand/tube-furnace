#pragma once
#include <Arduino.h>

// Minimal bit-banged driver for the MAX6675 K-type thermocouple ADC.
// Output: 12-bit temperature, 0.25 °C resolution, 0..1023.75 °C.
class MAX6675 {
public:
    MAX6675(int sck, int cs, int so) : sck_(sck), cs_(cs), so_(so) {}

    void begin();

    // Reads a conversion. Returns true on success and stores °C in `celsius`.
    // Returns false if the thermocouple is open (disconnected) or the
    // chip doesn't respond.
    bool read(float &celsius);

    bool isOpen() const { return open_; }

private:
    uint16_t readRaw();

    int sck_, cs_, so_;
    bool open_ = false;
};
