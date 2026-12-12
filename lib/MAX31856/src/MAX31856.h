#pragma once
#include <Arduino.h>
#include <SPI.h>

// Minimal MAX31856 thermocouple ADC driver on a (shared) hardware SPI bus.
// Configured for type K, continuous conversion, 50 Hz mains rejection,
// 4-sample averaging and open-circuit detection: -210..1372 °C, 0.0078 °C steps.
// SDO is tri-stated while CS is high, so it can share MISO.
class MAX31856 {
public:
    MAX31856(SPIClass &spi, int cs, uint32_t hz = 1000000)
        : spi_(spi), cs_(cs), settings_(hz, MSBFIRST, SPI_MODE1) {}

    // Call after spi.begin(). Returns true if the chip answered.
    bool begin();

    // Reads the latest conversion. Returns true on success and stores °C in
    // `celsius`. Returns false on any fault (open thermocouple, out of range,
    // over/under voltage) or if the chip doesn't respond; it is then
    // reconfigured, so a chip that was reconnected or reset recovers.
    bool read(float &celsius);

    bool isOpen() const { return open_; }
    uint8_t faults() const { return sr_; }      // last fault status register
    float coldJunction() const { return cj_; }  // °C at the board

private:
    void readRegs(uint8_t addr, uint8_t *buf, size_t n);
    void writeReg(uint8_t addr, uint8_t v);
    bool configure();

    SPIClass &spi_;
    int cs_;
    SPISettings settings_;
    bool open_ = false;
    uint8_t sr_ = 0;
    float cj_ = NAN;
};
