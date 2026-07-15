#pragma once
// ============================================================
//  gsr_sensor.h — Grove GSR Sensor v1.2
//  Galvanic Skin Response (EDA) — analog output on ESP32-S3 ADC1
//
//  Sensor physics:
//    Output voltage ↓  → skin resistance ↓  → conductance ↑  → stress ↑
//    ADC value     ↓  → more stressed
//    ADC value     ↑  → more relaxed
// ============================================================

#include <Arduino.h>
#include "config.h"

// ── Stress level enum ────────────────────────────────────────
enum StressLevel {
    STRESS_VERY_RELAXED = 0,
    STRESS_RELAXED,
    STRESS_NORMAL,
    STRESS_ELEVATED,
    STRESS_HIGH
};

class GSRSensor {
public:
    GSRSensor(uint8_t pin = GSR_PIN,
              uint8_t adc_bits = GSR_ADC_BITS);

    // ── Setup ────────────────────────────────────────────────
    void begin();

    /**
     * @brief  Calibrate baseline. Call once the user is resting quietly.
     *         Samples over ~5 s and computes a running mean.
     */
    void calibrate(uint16_t n_samples = 50, uint16_t sample_delay_ms = 100);

    // ── Reading ──────────────────────────────────────────────
    /**
     * @brief  Read and return the average of `n_avg` raw ADC samples.
     */
    uint16_t readRaw(uint8_t n_avg = 8);

    /**
     * @brief  Conductance in µS (micro-Siemens).
     *         Uses on-board 100 kΩ reference: G = (ADC/ADC_max) / R_ref * 1e6
     */
    float readConductanceUS();

    // ── Derived metrics ──────────────────────────────────────
    StressLevel classifyStress(uint16_t raw);
    const char *stressLabel(StressLevel level);

    /**
     * @brief  Returns true if the latest reading has changed by more than
     *         GSR_CHANGE_THRESHOLD from the baseline — indicates acute event.
     */
    bool isStressEvent(uint16_t raw);

    uint16_t getBaseline() const { return _baseline; }

private:
    uint8_t  _pin;
    uint8_t  _adc_bits;
    uint16_t _adc_max;
    uint16_t _baseline;
    uint16_t _prev_raw;
};
