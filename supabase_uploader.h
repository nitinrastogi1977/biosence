#pragma once
// ============================================================
//  supabase_uploader.h — HTTPS POST to Supabase REST API
//  Uses ESP32 WiFiClientSecure + HTTPClient
// ============================================================

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "config.h"

// ── Alert type identifiers ───────────────────────────────────
#define ALERT_ROUTINE    "routine"
#define ALERT_SPO2_LOW   "spo2_low"
#define ALERT_HR_LOW     "hr_low"
#define ALERT_HR_HIGH    "hr_high"
#define ALERT_TEMP_HIGH  "temp_high"
#define ALERT_TEMP_LOW   "temp_low"
#define ALERT_STRESS     "stress_event"
#define ALERT_COMBINED   "combined"

// ── Payload struct ───────────────────────────────────────────
struct BioPayload {
    int32_t  heart_rate;          // bpm; -1 if invalid
    int8_t   hr_valid;
    int32_t  spo2;                // %; -1 if invalid
    int8_t   spo2_valid;
    float    skin_temp_c;         // MLX90614 object channel
    float    ambient_temp_c;      // MLX90614 ambient
    uint16_t gsr_raw;             // 12-bit ADC
    float    gsr_conductance_us;  // µS
    const char *stress_level;     // "normal", "elevated", etc.
    const char *alert_type;       // ALERT_* constants above
    char     session_id[9];       // 8-char hex random session tag
};

// ── Supabase table DDL (run once in SQL editor) ──────────────
// CREATE TABLE biosense_readings (
//   id                  bigserial primary key,
//   created_at          timestamptz default now(),
//   device_id           text,
//   session_id          text,
//   heart_rate          integer,
//   spo2                integer,
//   skin_temp_c         float,
//   ambient_temp_c      float,
//   gsr_raw             integer,
//   gsr_conductance_us  float,
//   stress_level        text,
//   alert_type          text
// );
// ALTER TABLE biosense_readings ENABLE ROW LEVEL SECURITY;
// CREATE POLICY "anon insert" ON biosense_readings FOR INSERT TO anon WITH CHECK (true);

class SupabaseUploader {
public:
    SupabaseUploader();

    /**
     * @brief  Post one BioPayload row to Supabase REST API.
     * @return HTTP status code (201 = success), or -1 on connection error.
     */
    int upload(const BioPayload &payload);

    /** @brief  Last HTTP status code from previous upload attempt. */
    int  lastStatus() const { return _last_status; }
    bool lastSuccess() const { return _last_status == 201 || _last_status == 200; }

private:
    WiFiClientSecure _client;
    int              _last_status;

    String buildJSON(const BioPayload &payload);
};
