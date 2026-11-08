#include "MAX6675.h"

void MAX6675::begin() {
    pinMode(cs_, OUTPUT);
    digitalWrite(cs_, HIGH);
    pinMode(sck_, OUTPUT);
    digitalWrite(sck_, LOW);
    pinMode(so_, INPUT_PULLUP);  // missing chip reads 0xFFFF, not 0 °C
}

uint16_t MAX6675::readRaw() {
    uint16_t v = 0;
    digitalWrite(cs_, LOW);
    delayMicroseconds(10);
    // Data is valid on SCK falling edge; MSB first, 16 bits.
    for (int i = 15; i >= 0; --i) {
        digitalWrite(sck_, HIGH);
        delayMicroseconds(10);
        if (digitalRead(so_)) v |= (1u << i);
        digitalWrite(sck_, LOW);
        delayMicroseconds(10);
    }
    digitalWrite(cs_, HIGH);  // starts a new conversion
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
