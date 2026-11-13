#pragma once
#include <Arduino.h>
#include <SPI.h>

// Minimal MAX6675 K-type thermocouple ADC driver on a (shared) hardware SPI bus.
// Output: 12-bit temperature, 0.25 °C resolution, 0..1023.75 °C.
// The MAX6675 tri-states SO while CS is high, so several can share MISO.
class MAX6675 {
public:
    MAX6675(SPIClass &spi, int cs, uint32_t hz = 1000000)
        : spi_(spi), cs_(cs), settings_(hz, MSBFIRST, SPI_MODE0) {}

    // Call after spi.begin().
    void begin();

    // Reads a conversion. Returns true on success and stores °C in `celsius`.
    // Returns false if the thermocouple is open (disconnected) or the
    // chip doesn't respond.
    bool read(float &celsius);

    bool isOpen() const { return open_; }

private:
    uint16_t readRaw();

    SPIClass &spi_;
    int cs_;
    SPISettings settings_;
    bool open_ = false;
};
