#include "MAX6675.h"

void MAX6675::begin() {
    pinMode(cs_, OUTPUT);
    digitalWrite(cs_, HIGH);
}

uint16_t MAX6675::readRaw() {
    spi_.beginTransaction(settings_);
    digitalWrite(cs_, LOW);
    delayMicroseconds(1);
    uint16_t v = spi_.transfer16(0);  // MSB first, 16 bits
    digitalWrite(cs_, HIGH);          // starts a new conversion
    spi_.endTransaction();
    return v;
}

bool MAX6675::read(float &celsius) {
    uint16_t v = readRaw();
    // Bit 15 is a dummy sign bit (always 0), bit 1 is device ID (always 0).
    // All ones/zeros on those usually means nothing is connected.
    if (v == 0xFFFF || (v & 0x8002)) {
        open_ = true;
        return false;
    }
    open_ = v & 0x0004;  // bit 2: thermocouple input open
    if (open_) return false;
    celsius = (v >> 3) * 0.25f;
    return true;
}
