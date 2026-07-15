#pragma once
// ============================================================
//  BioSense v3.0 — config.h
// ============================================================

// ── Wi-Fi ────────────────────────────────────────────────────
#define WIFI_SSID         "betterthanyesterday"
#define WIFI_PASSWORD     "credosofabillion"
#define WIFI_TIMEOUT_MS   15000
#define WIFI_RETRY_DELAY  5000

// ── Supabase (table: health) ──────────────────────────────────
#define SUPABASE_URL  "https://ymhyqhjelwnaspmlabql.supabase.co/rest/v1/health"
#define SUPABASE_KEY  "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJzdXBhYmFzZSIsInJlZiI6InltaHlxaGplbHduYXNwbWxhYnFsIiwicm9sZSI6ImFub24iLCJpYXQiOjE3ODIwNTExNzksImV4cCI6MjA5NzYyNzE3OX0._RDvJsP2X4cSfnT4OyHO9ylZLuBBzm0cFqUcbAt0GM4"
#define DEVICE_ID     "biosense-001"

// ── I2C — MAX30102 ────────────────────────────────────────────
#define I2C_SDA   8
#define I2C_SCL   9

// ── DS18B20 OneWire (GPIO 15) ─────────────────────────────────
//   Wiring: DATA → GPIO15, 4.7kΩ pull-up to 3.3V required
#define DS18B20_PIN  15

// ── GSR Sensor ───────────────────────────────────────────────
#define GSR_PIN        4
#define GSR_ADC_BITS   12
#define GSR_ADC_MAX    4095
#define GSR_REF_OHMS   100000.0f
#define GSR_VCC        3.3f

// ── SD Card SPI ───────────────────────────────────────────────
#define SD_CS    10
#define SD_MOSI  11
#define SD_SCK   12
#define SD_MISO  13

// ── I2S DAC (MAX98357A)  ──────────────────────────────────────
//   GPIO 15 is now DS18B20 → WS moved to GPIO 17
#define I2S_BCK_PIN   14
#define I2S_WS_PIN    17     // ← moved from 15 to free that pin for DS18B20
#define I2S_DATA_PIN  16
#define I2S_GAIN      0.5f   // 0.0–4.0

// ── Audio files on SD card root ───────────────────────────────
#define AUDIO_TEMP_WARNING  "/test.mp3"   // plays when temp > 30 °C
#define AUDIO_TEMP_CRITICAL "/test.wav"   // plays when temp > 34 °C

// ── Temperature alert thresholds (DS18B20) ────────────────────
#define TEMP_WARNING_C   30.0f   // → MP3 + Supabase upload
#define TEMP_CRITICAL_C  34.0f   // → WAV + Supabase upload (overrides warning)

// ── Other physiological thresholds (MAX30102 / GSR) ───────────
#define SPO2_LOW_THRESHOLD   95
#define HR_BRADYCARDIA       50
#define HR_TACHYCARDIA      100
#define GSR_CHANGE_THRESHOLD 300
#define GSR_STRESS_THRESHOLD 1500

// ── Upload intervals ─────────────────────────────────────────
#define NORMAL_UPLOAD_INTERVAL_MS   60000UL
#define ALERT_UPLOAD_INTERVAL_MS     5000UL

// ── Audio cooldown — prevents replay every sensor cycle ───────
#define AUDIO_COOLDOWN_MS  30000UL   // min 30 s between audio triggers

// ── Web server ────────────────────────────────────────────────
#define WEB_PORT           80
#define MAX_ALERT_HISTORY  10

// ── MAX30102 ─────────────────────────────────────────────────
#define BUFFER_SIZE      100
#define SAMPLE_RATE_HZ   100

// ── Misc ─────────────────────────────────────────────────────
#define SERIAL_BAUD    115200
#define DEBUG_VERBOSE  true
