// ============================================================
//  MAX30102_driver.cpp
// ============================================================

#include "MAX30102_driver.h"
#include "config.h"

MAX30102::MAX30102() : _wire(nullptr), _ledPower(MAX30102_LED_POWER), _ledMode(2) {}

// ── begin ────────────────────────────────────────────────────
bool MAX30102::begin(TwoWire &wire) {
    _wire = &wire;
    // Quick ping
    _wire->beginTransmission(MAX30102_I2C_ADDR);
    if (_wire->endTransmission() != 0) return false;
    if (getPartID() != 0x15) return false;
    return true;
}

// ── setup ────────────────────────────────────────────────────
void MAX30102::setup(uint8_t ledPower, uint8_t sampleAvg, uint8_t ledMode,
                     uint8_t sampleRate, uint16_t pulseWidth, uint16_t adcRange)
{
    _ledPower = ledPower;
    _ledMode  = ledMode;

    reset();
    delay(50);

    // ── FIFO config ──────────────────────────────────────────
    uint8_t smpAvgBits = 0;
    switch (sampleAvg) {
        case 1:  smpAvgBits = 0x00; break;
        case 2:  smpAvgBits = 0x20; break;
        case 4:  smpAvgBits = 0x40; break;
        case 8:  smpAvgBits = 0x60; break;
        case 16: smpAvgBits = 0x80; break;
        case 32: smpAvgBits = 0xA0; break;
        default: smpAvgBits = 0x00;
    }
    writeReg(MAX30102_REG_FIFO_CONFIG,
             smpAvgBits | MAX30102_FIFO_ROLLOVER_EN | 0x0F);  // 0x0F = 32 almost-full threshold

    // ── Mode config ──────────────────────────────────────────
    uint8_t modeBits = (ledMode == 1) ? MAX30102_MODE_HR_ONLY : MAX30102_MODE_SPO2;
    writeReg(MAX30102_REG_MODE_CONFIG, modeBits);

    // ── SpO2 config ───────────────────────────────────────────
    // ADC range
    uint8_t adcBits = 0;
    if      (adcRange <=  2048) adcBits = 0x00;
    else if (adcRange <=  4096) adcBits = 0x20;
    else if (adcRange <=  8192) adcBits = 0x40;
    else                         adcBits = 0x60;

    // Sample rate
    uint8_t srBits = 0x04;  // 100 Hz default
    if      (sampleRate <=   50) srBits = 0x00;
    else if (sampleRate <=  100) srBits = 0x04;
    else if (sampleRate <=  200) srBits = 0x08;
    else if (sampleRate <=  400) srBits = 0x0C;
    else if (sampleRate <=  800) srBits = 0x10;
    else if (sampleRate <= 1000) srBits = 0x14;
    else if (sampleRate <= 1600) srBits = 0x18;
    else                          srBits = 0x1C;  // 3200

    // Pulse width
    uint8_t pwBits = 0x03;  // 411 µs default
    if      (pulseWidth <=  69) pwBits = 0x00;
    else if (pulseWidth <= 118) pwBits = 0x01;
    else if (pulseWidth <= 215) pwBits = 0x02;
    else                         pwBits = 0x03;

    writeReg(MAX30102_REG_SPO2_CONFIG, adcBits | srBits | pwBits);

    // ── LED amplitude ─────────────────────────────────────────
    writeReg(MAX30102_REG_LED1_PA, ledPower);  // Red
    writeReg(MAX30102_REG_LED2_PA, ledPower);  // IR

    // ── Multi-LED slot assignment (SpO2 mode) ─────────────────
    if (ledMode == 2) {
        writeReg(MAX30102_REG_ML_CTRL1, 0x21);  // Slot1=Red(1), Slot2=IR(2)
    }

    clearFIFO();
}

// ── readFIFO ─────────────────────────────────────────────────
uint8_t MAX30102::readFIFO(uint32_t *red_buf, uint32_t *ir_buf, uint8_t count) {
    uint8_t wr_ptr = readReg(MAX30102_REG_FIFO_WR_PTR);
    uint8_t rd_ptr = readReg(MAX30102_REG_FIFO_RD_PTR);
    int8_t  num_avail = (int8_t)wr_ptr - (int8_t)rd_ptr;
    if (num_avail < 0) num_avail += 32;
    if (num_avail > (int8_t)count) num_avail = (int8_t)count;
    if (num_avail <= 0) return 0;

    _wire->beginTransmission(MAX30102_I2C_ADDR);
    _wire->write(MAX30102_REG_FIFO_DATA);
    _wire->endTransmission(false);

    uint8_t read_count = 0;
    // Each sample in SpO2 mode: 3 bytes Red + 3 bytes IR = 6 bytes
    uint8_t bytes_to_read = (uint8_t)num_avail * 6;

    _wire->requestFrom((uint8_t)MAX30102_I2C_ADDR, bytes_to_read);
    for (int i = 0; i < num_avail && _wire->available() >= 6; i++) {
        uint8_t b0 = _wire->read();
        uint8_t b1 = _wire->read();
        uint8_t b2 = _wire->read();
        uint8_t b3 = _wire->read();
        uint8_t b4 = _wire->read();
        uint8_t b5 = _wire->read();

        // 18-bit values, MSB first, upper 6 bits of first byte unused
        red_buf[read_count] = ((uint32_t)(b0 & 0x03) << 16) | ((uint32_t)b1 << 8) | b2;
        ir_buf[read_count]  = ((uint32_t)(b3 & 0x03) << 16) | ((uint32_t)b4 << 8) | b5;
        read_count++;
    }
    return read_count;
}

// ── collectSamples ───────────────────────────────────────────
bool MAX30102::collectSamples(uint32_t *red_buf, uint32_t *ir_buf,
                               uint8_t count, uint32_t timeout_ms)
{
    uint8_t collected = 0;
    uint32_t t_start  = millis();

    clearFIFO();

    while (collected < count) {
        if (millis() - t_start > timeout_ms) return false;
        uint8_t got = readFIFO(red_buf + collected, ir_buf + collected, count - collected);
        collected += got;
        if (got == 0) delay(1);   // yield before polling again
    }
    return true;
}

// ── Temperature ──────────────────────────────────────────────
float MAX30102::readTemperature() {
    writeReg(MAX30102_REG_TEMP_EN, 0x01);
    delay(29);   // conversion time ≤ 29 ms per datasheet
    int8_t  ti   = (int8_t)readReg(MAX30102_REG_TEMP_INT);
    uint8_t tf   = readReg(MAX30102_REG_TEMP_FRAC) & 0x0F;
    return (float)ti + ((float)tf * 0.0625f);
}

// ── Identification ───────────────────────────────────────────
uint8_t MAX30102::getPartID() { return readReg(MAX30102_REG_PART_ID); }
uint8_t MAX30102::getRevID()  { return readReg(MAX30102_REG_REV_ID);  }

// ── Control ──────────────────────────────────────────────────
void MAX30102::reset()    { bitMask(MAX30102_REG_MODE_CONFIG, 0x3F, MAX30102_RESET); delay(50); }
void MAX30102::shutdown() { bitMask(MAX30102_REG_MODE_CONFIG, 0x7F, MAX30102_SHDN); }
void MAX30102::wakeUp()   { bitMask(MAX30102_REG_MODE_CONFIG, 0x7F, 0x00); }

// ── FIFO helpers ─────────────────────────────────────────────
void MAX30102::clearFIFO() {
    writeReg(MAX30102_REG_FIFO_WR_PTR, 0);
    writeReg(MAX30102_REG_FIFO_OVF_CNT, 0);
    writeReg(MAX30102_REG_FIFO_RD_PTR, 0);
}

uint8_t MAX30102::available() {
    uint8_t wr = readReg(MAX30102_REG_FIFO_WR_PTR);
    uint8_t rd = readReg(MAX30102_REG_FIFO_RD_PTR);
    int8_t  n  = (int8_t)wr - (int8_t)rd;
    if (n < 0) n += 32;
    return (uint8_t)n;
}

// ── Low-level I2C ─────────────────────────────────────────────
uint8_t MAX30102::readReg(uint8_t reg) {
    _wire->beginTransmission(MAX30102_I2C_ADDR);
    _wire->write(reg);
    _wire->endTransmission(false);
    _wire->requestFrom((uint8_t)MAX30102_I2C_ADDR, (uint8_t)1);
    return _wire->available() ? _wire->read() : 0xFF;
}

void MAX30102::writeReg(uint8_t reg, uint8_t val) {
    _wire->beginTransmission(MAX30102_I2C_ADDR);
    _wire->write(reg);
    _wire->write(val);
    _wire->endTransmission();
}

void MAX30102::bitMask(uint8_t reg, uint8_t mask, uint8_t val) {
    uint8_t old = readReg(reg);
    old &= mask;
    writeReg(reg, old | val);
}
