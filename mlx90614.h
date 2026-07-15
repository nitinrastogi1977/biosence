#pragma once
// ============================================================
//  mlx90614.h — Melexis MLX90614 IR Non-Contact Thermometer
//  I2C, SMBus protocol, default address 0x5A
//  Outputs: ambient temperature + object temperature (°C)
// ============================================================

#include <Arduino.h>
#include <Wire.h>

#define MLX90614_I2C_ADDR   0x5A    // factory default; changeable

// RAM registers (read with 0x00 – 0x1F prefix)
#define MLX90614_REG_TA     0x06    // Ambient temperature raw
#define MLX90614_REG_TOBJ1  0x07    // Object channel 1 raw
#define MLX90614_REG_TOBJ2  0x08    // Object channel 2 (dual-zone models)

// EEPROM registers
#define MLX90614_REG_EMISS  0x24    // Emissivity (EEPROM)

class MLX90614 {
public:
    MLX90614(uint8_t addr = MLX90614_I2C_ADDR);
    bool    begin(TwoWire &wire = Wire);

    float   readObjectTempC();      // skin / surface temperature
    float   readAmbientTempC();     // sensor die / air temperature

    // Low-level: returns raw 15-bit value or 0xFFFF on error
    uint16_t readRaw(uint8_t reg);

private:
    TwoWire *_wire;
    uint8_t  _addr;

    float rawToC(uint16_t raw);     // convert raw counts → °C
};
