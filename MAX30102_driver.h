#pragma once
// ============================================================
//  MAX30102_driver.h — Low-level I2C driver for MAX30102
//  Pulse-oximeter + heart-rate sensor, Maxim Integrated
//  I2C address: 0x57 (fixed)
// ============================================================

#include <Arduino.h>
#include <Wire.h>

// ── I2C Address ──────────────────────────────────────────────
#define MAX30102_I2C_ADDR         0x57

// ── Register Map ─────────────────────────────────────────────
#define MAX30102_REG_INT_STAT1    0x00
#define MAX30102_REG_INT_STAT2    0x01
#define MAX30102_REG_INT_EN1      0x02
#define MAX30102_REG_INT_EN2      0x03
#define MAX30102_REG_FIFO_WR_PTR  0x04
#define MAX30102_REG_FIFO_OVF_CNT 0x05
#define MAX30102_REG_FIFO_RD_PTR  0x06
#define MAX30102_REG_FIFO_DATA    0x07
#define MAX30102_REG_FIFO_CONFIG  0x08
#define MAX30102_REG_MODE_CONFIG  0x09
#define MAX30102_REG_SPO2_CONFIG  0x0A
#define MAX30102_REG_LED1_PA      0x0C   // Red LED pulse amplitude
#define MAX30102_REG_LED2_PA      0x0D   // IR  LED pulse amplitude
#define MAX30102_REG_PILOT_PA     0x10
#define MAX30102_REG_ML_CTRL1     0x11
#define MAX30102_REG_ML_CTRL2     0x12
#define MAX30102_REG_TEMP_INT     0x1F
#define MAX30102_REG_TEMP_FRAC    0x20
#define MAX30102_REG_TEMP_EN      0x21
#define MAX30102_REG_REV_ID       0xFE
#define MAX30102_REG_PART_ID      0xFF   // Should read 0x15

// ── Mode Configuration bits ──────────────────────────────────
#define MAX30102_MODE_HR_ONLY     0x02   // Heart-rate mode  (IR only)
#define MAX30102_MODE_SPO2        0x03   // SpO2 mode        (Red + IR)
#define MAX30102_MODE_MULTI_LED   0x07   // Multi-LED mode
#define MAX30102_RESET            0x40
#define MAX30102_SHDN             0x80

// ── SPO2 Config ──────────────────────────────────────────────
// ADC range: 0=2048, 1=4096, 2=8192, 3=16384  nA full scale
// Sample rate: 50,100,200,400,800,1000,1600,3200 Hz → bits [4:2]
// Pulse width: 69,118,215,411 µs                  → bits [1:0]
#define MAX30102_ADC_RANGE_4096   0x20   // bits[6:5] = 01
#define MAX30102_SR_100HZ         0x04   // bits[4:2] = 001
#define MAX30102_PW_411US         0x03   // bits[1:0] = 11  → 18-bit ADC res

// ── FIFO Configuration ───────────────────────────────────────
#define MAX30102_SMP_AVE_4        0x20   // 4 samples averaged per FIFO entry
#define MAX30102_FIFO_ROLLOVER_EN 0x10

// ── LED Amplitude ────────────────────────────────────────────
// 0x00 = 0.0 mA; 0x1F ≈ 6.2 mA; 0xFF = 50.0 mA
// For fingertip use ~25–50 mA (0x7F–0xFF)
#define MAX30102_LED_POWER        0x6F   // ≈ 34 mA

class MAX30102 {
public:
    // ── Lifecycle ────────────────────────────────────────────
    MAX30102();
    bool begin(TwoWire &wire = Wire);
    void reset();
    void shutdown();
    void wakeUp();

    // ── Configuration ────────────────────────────────────────
    void setup(uint8_t ledPower      = MAX30102_LED_POWER,
               uint8_t sampleAvg    = 4,
               uint8_t ledMode      = 2,     // 2 = SpO2
               uint8_t sampleRate   = 100,
               uint16_t pulseWidth  = 411,
               uint16_t adcRange    = 4096);

    // ── FIFO access ──────────────────────────────────────────
    /**
     * @brief  Read up to `count` samples from FIFO into red_buf / ir_buf.
     * @return Number of samples actually read.
     */
    uint8_t readFIFO(uint32_t *red_buf, uint32_t *ir_buf, uint8_t count);

    /**
     * @brief  Block until `count` samples are available in the FIFO,
     *         then read them all.  Returns false on timeout.
     */
    bool collectSamples(uint32_t *red_buf, uint32_t *ir_buf,
                        uint8_t count, uint32_t timeout_ms = 5000);

    // ── Die Temperature ──────────────────────────────────────
    float readTemperature();       // °C, on-chip die temp (not skin)

    // ── Identification ───────────────────────────────────────
    uint8_t getPartID();           // Should return 0x15
    uint8_t getRevID();

    // ── Low-level I2C helpers (public for testing) ───────────
    uint8_t readReg(uint8_t reg);
    void    writeReg(uint8_t reg, uint8_t val);
    void    bitMask(uint8_t reg, uint8_t mask, uint8_t val);

    // ── FIFO pointer helpers ──────────────────────────────────
    void    clearFIFO();
    uint8_t available();           // samples waiting in FIFO

private:
    TwoWire *_wire;
    uint8_t  _ledPower;
    uint8_t  _ledMode;
};
