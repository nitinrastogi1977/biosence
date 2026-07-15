// ============================================================
//  mlx90614.cpp
// ============================================================

#include "mlx90614.h"

MLX90614::MLX90614(uint8_t addr) : _wire(nullptr), _addr(addr) {}

bool MLX90614::begin(TwoWire &wire) {
    _wire = &wire;
    _wire->beginTransmission(_addr);
    return (_wire->endTransmission() == 0);
}

// ── readRaw: SMBus read-word ──────────────────────────────────
uint16_t MLX90614::readRaw(uint8_t reg) {
    _wire->beginTransmission(_addr);
    _wire->write(reg);
    if (_wire->endTransmission(false) != 0) return 0xFFFF;

    _wire->requestFrom(_addr, (uint8_t)3);   // 2 data bytes + 1 PEC
    if (_wire->available() < 3) return 0xFFFF;

    uint8_t lo  = _wire->read();
    uint8_t hi  = _wire->read();
    _wire->read();   // PEC (not verified here — add CRC if needed)

    uint16_t raw = ((uint16_t)hi << 8) | lo;
    if (raw & 0x8000) return 0xFFFF;   // error bit set
    return raw & 0x7FFF;
}

// ── rawToC ───────────────────────────────────────────────────
// MLX90614 resolution: 0.02 °C/count; offset: 0 K at 0 counts → −273.15 °C
float MLX90614::rawToC(uint16_t raw) {
    return (float)raw * 0.02f - 273.15f;
}

float MLX90614::readObjectTempC() {
    uint16_t raw = readRaw(MLX90614_REG_TOBJ1);
    if (raw == 0xFFFF) return NAN;
    return rawToC(raw);
}

float MLX90614::readAmbientTempC() {
    uint16_t raw = readRaw(MLX90614_REG_TA);
    if (raw == 0xFFFF) return NAN;
    return rawToC(raw);
}
