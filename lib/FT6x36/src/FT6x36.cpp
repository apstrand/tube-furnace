#include "FT6x36.h"

bool FT6x36::begin() {
    wire_.beginTransmission(addr_);
    return wire_.endTransmission() == 0;
}

bool FT6x36::read(uint16_t &x, uint16_t &y) {
    // 0x02 TD_STATUS, 0x03 P1_XH, 0x04 P1_XL, 0x05 P1_YH, 0x06 P1_YL
    wire_.beginTransmission(addr_);
    wire_.write(0x02);
    if (wire_.endTransmission(false) != 0) return false;
    if (wire_.requestFrom(addr_, (uint8_t)5) != 5) return false;
    uint8_t b[5];
    for (auto &c : b) c = wire_.read();

    uint8_t n = b[0] & 0x0F;
    if (n == 0 || n > 2) return false;
    x = ((b[1] & 0x0F) << 8) | b[2];
    y = ((b[3] & 0x0F) << 8) | b[4];
    return true;
}
