#include "MAX31856.h"

namespace {
constexpr uint8_t REG_CR0 = 0x00, REG_CR1 = 0x01, REG_MASK = 0x02, REG_CJTH = 0x0A, REG_SR = 0x0F;
// CR0: automatic conversion, open-circuit detection (OCFAULT=01), 50 Hz filter.
constexpr uint8_t CR0 = 0x80 | 0x10 | 0x01;
// CR1: 4 samples averaged (AVGSEL=010), type K (0011).
constexpr uint8_t CR1 = 0x20 | 0x03;
// Status bits that make a reading unusable.
constexpr uint8_t SR_CJ_RANGE = 0x80, SR_TC_RANGE = 0x40, SR_OVUV = 0x02, SR_OPEN = 0x01;
}

void MAX31856::readRegs(uint8_t addr, uint8_t *buf, size_t n) {
    spi_.beginTransaction(settings_);
    digitalWrite(cs_, LOW);
    spi_.transfer(addr & 0x7F);
    for (size_t i = 0; i < n; i++) buf[i] = spi_.transfer(0);
    digitalWrite(cs_, HIGH);
    spi_.endTransaction();
}

void MAX31856::writeReg(uint8_t addr, uint8_t v) {
    spi_.beginTransaction(settings_);
    digitalWrite(cs_, LOW);
    spi_.transfer(addr | 0x80);
    spi_.transfer(v);
    digitalWrite(cs_, HIGH);
    spi_.endTransaction();
}

bool MAX31856::configure() {
    writeReg(REG_CR0, 0);      // stop conversions while changing settings
    writeReg(REG_CR1, CR1);
    writeReg(REG_MASK, 0xFF);  // FLT pin unused
    writeReg(REG_CR0, CR0);
    uint8_t r[2];
    readRegs(REG_CR0, r, 2);
    return r[0] == CR0 && r[1] == CR1;
}

bool MAX31856::begin() {
    pinMode(cs_, OUTPUT);
    digitalWrite(cs_, HIGH);
    return configure();
}

bool MAX31856::read(float &celsius) {
    uint8_t r[16];
    readRegs(0x00, r, sizeof(r));
    // A missing chip reads all ones (MISO pull-up); a reset one has default settings.
    if (r[REG_CR0] != CR0 || r[REG_CR1] != CR1) {
        open_ = true;
        sr_ = 0xFF;
        configure();
        return false;
    }
    sr_ = r[REG_SR];
    open_ = sr_ & SR_OPEN;
    int16_t cj = (int16_t)((r[REG_CJTH] << 8) | r[REG_CJTH + 1]);
    cj_ = (cj >> 2) / 64.0f;
    if (sr_ & (SR_CJ_RANGE | SR_TC_RANGE | SR_OVUV | SR_OPEN)) return false;
    // LTCBH..LTCBL (0x0C..0x0E): 19-bit two's complement in the top bits, 1/128 °C.
    int32_t raw = ((int32_t)r[0x0C] << 24) | ((int32_t)r[0x0D] << 16) | ((int32_t)r[0x0E] << 8);
    celsius = (raw >> 13) / 128.0f;
    return true;
}
