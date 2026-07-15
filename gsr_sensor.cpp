// ============================================================
//  gsr_sensor.cpp
// ============================================================

#include "gsr_sensor.h"

GSRSensor::GSRSensor(uint8_t pin, uint8_t adc_bits)
    : _pin(pin), _adc_bits(adc_bits),
      _adc_max((1 << adc_bits) - 1),
      _baseline(2048),   // mid-range default until calibrate() is called
      _prev_raw(2048) {}

void GSRSensor::begin() {
    pinMode(_pin, INPUT);
    analogReadResolution(_adc_bits);
    // Allow ADC to settle
    for (int i = 0; i < 5; i++) { analogRead(_pin); delay(20); }
}

void GSRSensor::calibrate(uint16_t n_samples, uint16_t sample_delay_ms) {
    Serial.print("[GSR] Calibrating baseline over ");
    Serial.print((n_samples * sample_delay_ms) / 1000);
    Serial.println(" s — keep still...");

    uint32_t sum = 0;
    for (uint16_t i = 0; i < n_samples; i++) {
        sum += analogRead(_pin);
        delay(sample_delay_ms);
    }
    _baseline = (uint16_t)(sum / n_samples);
    _prev_raw  = _baseline;

    Serial.print("[GSR] Baseline = ");
    Serial.println(_baseline);
}

uint16_t GSRSensor::readRaw(uint8_t n_avg) {
    uint32_t sum = 0;
    for (uint8_t i = 0; i < n_avg; i++) {
        sum += analogRead(_pin);
        delayMicroseconds(200);
    }
    uint16_t raw = (uint16_t)(sum / n_avg);
    _prev_raw = raw;
    return raw;
}

float GSRSensor::readConductanceUS() {
    uint16_t raw = readRaw();
    // Voltage at sensor output proportional to ADC reading
    // R_skin = R_ref * (V_max - V_out) / V_out
    //        = R_ref * (ADC_max - ADC) / ADC
    // G_skin [S] = 1 / R_skin = ADC / (R_ref * (ADC_max - ADC))
    if (raw == 0 || raw >= _adc_max) return 0.0f;
    float G = (float)raw / (GSR_REF_OHMS * (float)(_adc_max - raw));
    return G * 1e6f;   // convert to µS
}

StressLevel GSRSensor::classifyStress(uint16_t raw) {
    // Lower ADC = more conductance = more stressed
    if (raw > 3500)       return STRESS_VERY_RELAXED;
    else if (raw > 2500)  return STRESS_RELAXED;
    else if (raw > 1500)  return STRESS_NORMAL;
    else if (raw > 500)   return STRESS_ELEVATED;
    else                  return STRESS_HIGH;
}

const char *GSRSensor::stressLabel(StressLevel level) {
    switch (level) {
        case STRESS_VERY_RELAXED: return "very_relaxed";
        case STRESS_RELAXED:      return "relaxed";
        case STRESS_NORMAL:       return "normal";
        case STRESS_ELEVATED:     return "elevated";
        case STRESS_HIGH:         return "high";
        default:                  return "unknown";
    }
}

bool GSRSensor::isStressEvent(uint16_t raw) {
    int32_t delta = (int32_t)_baseline - (int32_t)raw;
    return abs(delta) > GSR_CHANGE_THRESHOLD;
}
