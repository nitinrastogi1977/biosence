// ============================================================
//  BioSense v3.0 — BioSense.ino
//  ESP32-S3 · MAX30102 · DS18B20 · Grove GSR
//  SD Card Audio (MP3 + WAV) · I2S DAC · WebServer · Supabase
//
//  Alert Logic:
//    Temp > 30°C → play /test.mp3  + POST to Supabase
//    Temp > 34°C → play /test.wav  + POST to Supabase
//
//  Required libraries (install via Library Manager):
//    ① OneWire          — by Paul Stoffregen
//    ② DallasTemperature — by Miles Burton
//    ③ ESP8266Audio     — by Earle Philhower
//       (search "ESP8266Audio" or install from
//        https://github.com/earlephilhower/ESP8266Audio)
//
//  Board: ESP32S3 Dev Module
//  Partition: Huge APP (Tools → Partition Scheme)
// ============================================================

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <SD.h>
#include <SPI.h>

// ── DS18B20 ──────────────────────────────────────────────────
#include <OneWire.h>
#include <DallasTemperature.h>

// ── ESP8266Audio (MP3 + WAV via I2S) ─────────────────────────
#include <AudioGeneratorMP3.h>
#include <AudioGeneratorWAV.h>
#include <AudioFileSourceSD.h>
#include <AudioOutputI2S.h>

// ── BioSense modules ─────────────────────────────────────────
#include "config.h"
#include "MAX30102_driver.h"
#include "algorithm.h"
#include "gsr_sensor.h"

// ============================================================
//  SECTION 1 — Hardware objects
// ============================================================

// MAX30102
static MAX30102   g_max30102;

// DS18B20 on OneWire
static OneWire          g_oneWire(DS18B20_PIN);
static DallasTemperature g_ds18b20(&g_oneWire);

// GSR
static GSRSensor  g_gsr(GSR_PIN, GSR_ADC_BITS);

// Web server
static WebServer  g_server(WEB_PORT);

// ── Audio objects (owned by audio task on Core 0) ────────────
static AudioOutputI2S    *g_audio_out  = nullptr;
static AudioFileSourceSD *g_audio_src  = nullptr;
static AudioGeneratorMP3 *g_mp3_gen    = nullptr;
static AudioGeneratorWAV *g_wav_gen    = nullptr;

// ── Audio control (written by Core 1, read by Core 0) ────────
static volatile bool g_audio_request  = false;
static volatile bool g_audio_busy     = false;
static char          g_audio_path[32] = "";    // path to play next
static uint32_t      g_last_audio_ms  = 0;     // cooldown timer

// ── Sample buffers ───────────────────────────────────────────
static uint32_t g_ir_buf[BUFFER_SIZE];
static uint32_t g_red_buf[BUFFER_SIZE];

// ============================================================
//  SECTION 2 — Shared sensor readings (volatile: both cores read)
// ============================================================

static volatile float    g_ds_temp    = 0.0f;    // DS18B20 °C
static volatile int32_t  g_hr         = -1;
static volatile int8_t   g_hr_valid   = 0;
static volatile int32_t  g_spo2       = -1;
static volatile int8_t   g_spo2_valid = 0;
static volatile uint16_t g_gsr_raw    = 0;
static volatile float    g_gsr_cond   = 0.0f;
static volatile uint8_t  g_stress_idx = 2;
static volatile bool     g_alert_active = false;
static char              g_alert_type[24] = "routine";
static char              g_session_id[9]  = "00000000";
static volatile uint32_t g_last_update_ms = 0;

// ── Alert history ────────────────────────────────────────────
struct AlertRecord {
    char     type[24];
    char     time_str[12];
    float    temp;
    int32_t  hr;
    int32_t  spo2;
    uint16_t gsr_raw;
};
static AlertRecord g_alert_history[MAX_ALERT_HISTORY];
static int g_alert_history_count = 0;
static int g_alert_history_head  = 0;

// ── Upload timing ────────────────────────────────────────────
static uint32_t g_last_upload_ms = 0;
static bool     g_force_upload   = false;

// ── Infra flags ──────────────────────────────────────────────
static bool g_sd_ok   = false;
static bool g_wifi_ok = false;

// ── WiFi reconnect ───────────────────────────────────────────
static uint32_t g_last_wifi_try_ms = 0;
static uint8_t  g_wifi_retries     = 0;

// ── Stress labels ─────────────────────────────────────────────
static const char* STRESS_LABELS[] = {
    "very_relaxed","relaxed","normal","elevated","high"
};
static const char* stressLabel(uint8_t i) {
    return STRESS_LABELS[i < 5 ? i : 4];
}

// ============================================================
//  SECTION 3 — Forward declarations
// ============================================================
void connectWiFi();
bool ensureWiFi();
void collectSensorData();
void processAlgorithm();
void evaluateAndAlert();
bool uploadToSupabase();
void requestAudio(const char* path);
void pushAlertHistory(const char* type);
void uptimeString(char* buf, size_t len);
void webHandleRoot();
void webHandleData();
void webHandleAlerts();
void webServerTask(void* param);
void audioTask(void* param);
void generateSessionID();
void debugPrint();
static const char* tempAlertColor();
static const char* hrColor();
static const char* spo2Color();
static const char* stressColor(uint8_t idx);

// ============================================================
//  SECTION 4 — setup()
// ============================================================
void setup() {
    Serial.begin(SERIAL_BAUD);
    delay(400);
    Serial.println(F("\n===================================="));
    Serial.println(F("  BioSense v3.0 — ESP32-S3"));
    Serial.println(F("===================================="));
    generateSessionID();
    Serial.printf("Session: %s\n", g_session_id);

    // ── I2C ──────────────────────────────────────────────────
    Wire.begin(I2C_SDA, I2C_SCL, 100000);   // 100 kHz — more stable with long wires

    // ── MAX30102 ─────────────────────────────────────────────
    if (!g_max30102.begin(Wire)) {
        Serial.println(F("[ERROR] MAX30102 not found. Halting."));
        while (true) delay(1000);
    }
    g_max30102.setup(MAX30102_LED_POWER, 4, 2, SAMPLE_RATE_HZ, 411, 4096);
    Serial.printf("[MAX30102] PartID=0x%02X OK\n", g_max30102.getPartID());

    // ── DS18B20 ──────────────────────────────────────────────
    g_ds18b20.begin();
    uint8_t n = g_ds18b20.getDeviceCount();
    if (n == 0) {
        Serial.println(F("[WARN] DS18B20 not found — check DATA pin and 4.7kΩ pull-up"));
    } else {
        Serial.printf("[DS18B20] Found %u sensor(s) on GPIO%u\n", n, DS18B20_PIN);
    }
    g_ds18b20.setResolution(12);      // 12-bit, ~750 ms conversion
    g_ds18b20.setWaitForConversion(false);  // non-blocking

    // ── GSR ──────────────────────────────────────────────────
    g_gsr.begin();
    Serial.println(F("[GSR] ADC ready"));

    // ── SD Card ──────────────────────────────────────────────
    SPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
    if (!SD.begin(SD_CS)) {
        Serial.println(F("[WARN] SD card not found — audio disabled."));
        g_sd_ok = false;
    } else {
        g_sd_ok = true;
        // Verify audio files exist
        Serial.printf("[SD] Mounted. %.1f MB free\n",
            (float)(SD.totalBytes() - SD.usedBytes()) / 1048576.0f);
        Serial.printf("[SD] test.mp3: %s\n", SD.exists("/test.mp3") ? "FOUND" : "MISSING");
        Serial.printf("[SD] test.wav: %s\n", SD.exists("/test.wav") ? "FOUND" : "MISSING");
    }

    // ── Wi-Fi ─────────────────────────────────────────────────
    connectWiFi();

    // ── GSR baseline calibration ──────────────────────────────
    Serial.println(F("[GSR] Calibrating 5 s baseline — keep still..."));
    g_gsr.calibrate(50, 100);
    Serial.printf("[GSR] Baseline = %u\n", g_gsr.getBaseline());

    // ── Web server routes ─────────────────────────────────────
    g_server.on("/",       HTTP_GET, webHandleRoot);
    g_server.on("/data",   HTTP_GET, webHandleData);
    g_server.on("/alerts", HTTP_GET, webHandleAlerts);
    g_server.begin();
    Serial.printf("[WEB] Dashboard → http://%s/\n",
                  WiFi.localIP().toString().c_str());

    // ── FreeRTOS tasks on Core 0 ──────────────────────────────
    xTaskCreatePinnedToCore(webServerTask, "WebSrv",   8192, NULL, 1, NULL, 0);
    xTaskCreatePinnedToCore(audioTask,     "AudioLoop",8192, NULL, 2, NULL, 0);

    // ── Kick off first DS18B20 conversion ────────────────────
    g_ds18b20.requestTemperatures();

    Serial.println(F("[READY] Sensor loop starting..."));
}

// ============================================================
//  SECTION 5 — loop()  (Core 1 — sensor collection)
// ============================================================
void loop() {
    collectSensorData();
    processAlgorithm();
    evaluateAndAlert();
    debugPrint();
}

// ============================================================
//  SECTION 6 — Sensor collection
// ============================================================
void collectSensorData() {
    // ── DS18B20: read result from previous conversion ─────────
    //   (MAX30102 collection below takes ~1 s, plenty of time)
    float t = g_ds18b20.getTempCByIndex(0);
    if (t != DEVICE_DISCONNECTED_C && t > -50.0f) {
        g_ds_temp = t;
    } else {
        Serial.println(F("[DS18B20] Read error — check wiring + pull-up"));
    }
    // Kick off next conversion immediately (non-blocking)
    g_ds18b20.requestTemperatures();

    // ── GSR ──────────────────────────────────────────────────
    g_gsr_raw    = g_gsr.readRaw(16);
    g_gsr_cond   = g_gsr.readConductanceUS();
    g_stress_idx = (uint8_t)g_gsr.classifyStress(g_gsr_raw);

    // ── MAX30102: blocking ~1 s for 100 samples ───────────────
    if (!g_max30102.collectSamples(g_red_buf, g_ir_buf, BUFFER_SIZE, 3000)) {
        Serial.println(F("[MAX30102] No finger — HR/SpO2 skipped"));
        g_hr_valid   = 0;
        g_spo2_valid = 0;
        g_hr   = -1;
        g_spo2 = -1;
    }

    g_last_update_ms = millis();
}

// ============================================================
//  SECTION 7 — Maxim HR/SpO2 algorithm
// ============================================================
void processAlgorithm() {
    if (!g_hr_valid && !g_spo2_valid && g_hr == -1) return;  // no finger, skip
    int32_t hr = -1, spo2 = -1;
    int8_t  hr_v = 0, spo2_v = 0;
    maxim_heart_rate_and_oxygen_saturation(
        g_ir_buf, BUFFER_SIZE, g_red_buf,
        &spo2, &spo2_v, &hr, &hr_v);
    g_hr         = hr;
    g_hr_valid   = hr_v;
    g_spo2       = spo2;
    g_spo2_valid = spo2_v;
}

// ============================================================
//  SECTION 8 — Alert evaluation  ← CORE LOGIC
//
//  Temperature thresholds (DS18B20):
//    > TEMP_CRITICAL_C (34°C) → play test.wav  + Supabase POST
//    > TEMP_WARNING_C  (30°C) → play test.mp3  + Supabase POST
//    ≤ 30°C            → routine (no audio, 60 s upload cadence)
//
//  Audio plays once per AUDIO_COOLDOWN_MS (30 s) to avoid
//  replaying every sensor cycle while temp remains elevated.
// ============================================================
void evaluateAndAlert() {
    bool alert = false;
    const char* alert_type = "routine";

    float temp = g_ds_temp;

    // ── Temperature: highest threshold wins ───────────────────
    if (temp > TEMP_CRITICAL_C) {
        alert      = true;
        alert_type = "temp_critical";        // > 34°C → WAV
        requestAudio(AUDIO_TEMP_CRITICAL);
        Serial.printf("[ALERT] TEMP CRITICAL: %.2f C\n", temp);
    } else if (temp > TEMP_WARNING_C) {
        alert      = true;
        alert_type = "temp_warning";         // > 30°C → MP3
        requestAudio(AUDIO_TEMP_WARNING);
        Serial.printf("[ALERT] TEMP WARNING: %.2f C\n", temp);
    }

    // ── Other vitals (still tracked, don't trigger audio) ────
    if (g_spo2_valid && g_spo2 < SPO2_LOW_THRESHOLD) {
        alert = true;
        if (strcmp(alert_type, "routine") == 0) alert_type = "spo2_low";
        else alert_type = "combined";
    }
    if (g_hr_valid && (g_hr < HR_BRADYCARDIA || g_hr > HR_TACHYCARDIA)) {
        alert = true;
        if (strcmp(alert_type, "routine") == 0)
            alert_type = (g_hr < HR_BRADYCARDIA) ? "hr_low" : "hr_high";
        else alert_type = "combined";
    }
    if (g_gsr.isStressEvent(g_gsr_raw)) {
        alert = true;
        if (strcmp(alert_type, "routine") == 0) alert_type = "stress_event";
        else alert_type = "combined";
    }

    strncpy(g_alert_type, alert_type, sizeof(g_alert_type) - 1);
    g_alert_active = alert;

    if (alert) pushAlertHistory(alert_type);

    // ── Supabase upload ───────────────────────────────────────
    uint32_t interval = alert ? ALERT_UPLOAD_INTERVAL_MS : NORMAL_UPLOAD_INTERVAL_MS;
    if (millis() - g_last_upload_ms >= interval) {
        Serial.println(F("[UPLOAD] Posting to Supabase..."));
        if (ensureWiFi()) {
            bool ok = uploadToSupabase();
            Serial.printf("[UPLOAD] %s\n", ok ? "201 OK" : "FAILED");
            g_last_upload_ms = millis();
        } else {
            Serial.println(F("[UPLOAD] No WiFi — skipped"));
        }
    }
}

// ============================================================
//  SECTION 9 — Audio request  (called from Core 1)
// ============================================================
void requestAudio(const char* path) {
    if (!g_sd_ok) { Serial.println(F("[AUDIO] SD not mounted")); return; }
    if (millis() - g_last_audio_ms < AUDIO_COOLDOWN_MS) {
        Serial.println(F("[AUDIO] Cooldown — skip"));
        return;
    }
    g_last_audio_ms = millis();
    strncpy(g_audio_path, path, sizeof(g_audio_path) - 1);
    g_audio_request = true;
    Serial.printf("[AUDIO] Queued: %s\n", path);
}

// ============================================================
//  SECTION 10 — Audio task  (Core 0, runs forever)
//  Uses ESP8266Audio for both MP3 and WAV playback via I2S DAC
// ============================================================
void audioTask(void* param) {
    // Initialise I2S output once — ESP8266Audio manages the driver
    g_audio_out = new AudioOutputI2S();
    g_audio_out->SetPinout(I2S_BCK_PIN, I2S_WS_PIN, I2S_DATA_PIN);
    g_audio_out->SetGain(I2S_GAIN);

    while (true) {
        // ── New request: stop any current playback, start new ─
        if (g_audio_request) {
            g_audio_request = false;

            // Stop & clean up whatever is playing
            if (g_mp3_gen && g_mp3_gen->isRunning()) g_mp3_gen->stop();
            if (g_wav_gen && g_wav_gen->isRunning()) g_wav_gen->stop();
            if (g_mp3_gen) { delete g_mp3_gen; g_mp3_gen = nullptr; }
            if (g_wav_gen) { delete g_wav_gen; g_wav_gen = nullptr; }
            if (g_audio_src){ delete g_audio_src; g_audio_src = nullptr; }
            g_audio_busy = false;

            // Verify file exists
            if (!SD.exists(g_audio_path)) {
                Serial.printf("[AUDIO] File not found: %s\n", g_audio_path);
            } else {
                g_audio_src = new AudioFileSourceSD(g_audio_path);
                String p = String(g_audio_path);
                p.toLowerCase();

                if (p.endsWith(".mp3")) {
                    g_mp3_gen = new AudioGeneratorMP3();
                    if (g_mp3_gen->begin(g_audio_src, g_audio_out)) {
                        g_audio_busy = true;
                        Serial.printf("[AUDIO] Playing MP3: %s\n", g_audio_path);
                    } else {
                        Serial.println(F("[AUDIO] MP3 begin() failed"));
                    }
                } else if (p.endsWith(".wav")) {
                    g_wav_gen = new AudioGeneratorWAV();
                    if (g_wav_gen->begin(g_audio_src, g_audio_out)) {
                        g_audio_busy = true;
                        Serial.printf("[AUDIO] Playing WAV: %s\n", g_audio_path);
                    } else {
                        Serial.println(F("[AUDIO] WAV begin() failed"));
                    }
                } else {
                    Serial.printf("[AUDIO] Unknown format: %s\n", g_audio_path);
                }
            }
        }

        // ── Continue streaming current file ──────────────────
        if (g_mp3_gen && g_mp3_gen->isRunning()) {
            if (!g_mp3_gen->loop()) {
                g_mp3_gen->stop();
                Serial.println(F("[AUDIO] MP3 done"));
                g_audio_busy = false;
            }
        } else if (g_wav_gen && g_wav_gen->isRunning()) {
            if (!g_wav_gen->loop()) {
                g_wav_gen->stop();
                Serial.println(F("[AUDIO] WAV done"));
                g_audio_busy = false;
            }
        }

        vTaskDelay(1);   // yield to web server task on same core
    }
}

// ============================================================
//  SECTION 11 — Supabase HTTPS upload
// ============================================================
bool uploadToSupabase() {
    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(10);

    HTTPClient https;
    if (!https.begin(client, SUPABASE_URL)) {
        Serial.println(F("[UPLOAD] https.begin() failed"));
        return false;
    }
    https.addHeader("Content-Type",  "application/json");
    https.addHeader("apikey",        SUPABASE_KEY);
    https.addHeader("Authorization", String("Bearer ") + SUPABASE_KEY);
    https.addHeader("Prefer",        "return=minimal");
    https.setTimeout(10000);

    char json[512];
    snprintf(json, sizeof(json),
        "{"
        "\"device_id\":\"%s\","
        "\"session_id\":\"%s\","
        "\"temperature_c\":%.2f,"
        "\"heart_rate\":%s,"
        "\"spo2\":%s,"
        "\"gsr_raw\":%u,"
        "\"gsr_conductance_us\":%.4f,"
        "\"stress_level\":\"%s\","
        "\"alert_type\":\"%s\""
        "}",
        DEVICE_ID,
        g_session_id,
        g_ds_temp,
        g_hr_valid   ? String((int)g_hr).c_str()   : "null",
        g_spo2_valid ? String((int)g_spo2).c_str() : "null",
        (unsigned)g_gsr_raw,
        g_gsr_cond,
        stressLabel(g_stress_idx),
        g_alert_type
    );

    Serial.printf("[UPLOAD] %s\n", json);

    int code = https.POST(json);
    if (code != 200 && code != 201) {
        String body = https.getString();
        Serial.printf("[UPLOAD] Error body: %s\n", body.c_str());
    }
    https.end();
    return (code == 200 || code == 201);
}

// ============================================================
//  SECTION 12 — Wi-Fi
// ============================================================
void connectWiFi() {
    Serial.printf("[WiFi] Connecting to %s", WIFI_SSID);
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    uint32_t t = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - t > WIFI_TIMEOUT_MS) {
            Serial.println(F(" TIMEOUT"));
            return;
        }
        delay(500); Serial.print('.');
    }
    Serial.printf("\n[WiFi] Connected — http://%s/\n",
                  WiFi.localIP().toString().c_str());
    g_wifi_retries = 0;
}

bool ensureWiFi() {
    if (WiFi.status() == WL_CONNECTED) return true;
    uint32_t backoff = (g_wifi_retries >= 10) ? 30000UL : (uint32_t)WIFI_RETRY_DELAY;
    if (millis() - g_last_wifi_try_ms < backoff) return false;
    g_last_wifi_try_ms = millis();
    WiFi.disconnect(false);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    uint32_t t = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t < 8000) delay(200);
    if (WiFi.status() == WL_CONNECTED) {
        g_wifi_retries = 0; return true;
    }
    g_wifi_retries++;
    return false;
}

// ============================================================
//  SECTION 13 — Web server task (Core 0)
// ============================================================
void webServerTask(void* param) {
    while (true) { g_server.handleClient(); vTaskDelay(1); }
}

// ── Colour helpers ───────────────────────────────────────────
static const char* tempAlertColor() {
    float t = g_ds_temp;
    if (t > TEMP_CRITICAL_C)   return "#e74c3c";
    if (t > TEMP_WARNING_C)    return "#f39c12";
    if (t > 0.0f)              return "#2ecc71";
    return "#888";
}
static const char* hrColor() {
    if (!g_hr_valid) return "#888";
    if (g_hr < HR_BRADYCARDIA || g_hr > HR_TACHYCARDIA) return "#e74c3c";
    if (g_hr < 60 || g_hr > 90) return "#f39c12";
    return "#2ecc71";
}
static const char* spo2Color() {
    if (!g_spo2_valid) return "#888";
    if (g_spo2 < 90)  return "#e74c3c";
    if (g_spo2 < SPO2_LOW_THRESHOLD) return "#f39c12";
    return "#2ecc71";
}
static const char* stressColor(uint8_t i) {
    if (i <= 1) return "#2ecc71";
    if (i == 2) return "#3498db";
    if (i == 3) return "#f39c12";
    return "#e74c3c";
}

// ── GET / — Family dashboard ──────────────────────────────────
void webHandleRoot() {
    String html = F(
"<!DOCTYPE html><html lang='en'><head>"
"<meta charset='UTF-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>BioSense Family Monitor</title>"
"<style>"
"*{box-sizing:border-box;margin:0;padding:0}"
"body{font-family:'Segoe UI',sans-serif;background:#0f1117;color:#e0e0e0;min-height:100vh}"
"header{background:#1a1d27;padding:16px 24px;display:flex;align-items:center;"
"  justify-content:space-between;border-bottom:2px solid #2c3e50}"
"h1{font-size:1.35rem;color:#fff;letter-spacing:1px}"
".sub{font-size:.72rem;color:#555;margin-top:3px}"
".badge{padding:5px 14px;border-radius:20px;font-size:.78rem;font-weight:700}"
".ok{background:#1a3d2b;color:#2ecc71}"
".warn{background:#3d2e00;color:#f39c12;animation:pulse 1.2s infinite}"
".crit{background:#3d0000;color:#e74c3c;animation:pulse 0.7s infinite}"
"@keyframes pulse{0%,100%{opacity:1}50%{opacity:.4}}"
".alert-bar{margin:12px 24px;padding:14px 20px;border-radius:10px;"
"  background:#2a0000;border-left:4px solid #e74c3c;display:none}"
".alert-bar.show{display:block}"
".alert-bar h3{color:#e74c3c;margin-bottom:5px;font-size:.95rem}"
".alert-bar p{color:#ccc;font-size:.82rem}"
".grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(155px,1fr));"
"  gap:14px;padding:20px 24px}"
".card{background:#1a1d27;border-radius:12px;padding:18px;text-align:center;"
"  border:2px solid #22273a}"
".lbl{font-size:.7rem;text-transform:uppercase;letter-spacing:1px;color:#666;margin-bottom:8px}"
".val{font-size:2rem;font-weight:700;transition:color .4s}"
".unit{font-size:.75rem;color:#555;margin-top:4px}"
".temp-bar{margin:0 24px 8px;padding:14px 20px;border-radius:10px;"
"  border:1px solid #2c3e50;background:#12151f}"
".temp-big{font-size:2.8rem;font-weight:700;text-align:center;transition:color .4s}"
".temp-label{text-align:center;font-size:.78rem;color:#666;margin-top:4px}"
"section{padding:0 24px 20px}"
"h2{font-size:.85rem;color:#555;margin-bottom:10px;text-transform:uppercase;letter-spacing:1px}"
"table{width:100%;border-collapse:collapse;font-size:.8rem}"
"th{text-align:left;padding:7px 10px;background:#1a1d27;color:#666;"
"  border-bottom:1px solid #22273a}"
"td{padding:7px 10px;border-bottom:1px solid #1a1d27}"
".pill{padding:2px 9px;border-radius:12px;font-size:.72rem;font-weight:700}"
".temp_critical{background:#3d0000;color:#e74c3c}"
".temp_warning{background:#3d2e00;color:#f39c12}"
".spo2_low,.hr_low,.hr_high{background:#3d2000;color:#f39c12}"
".stress_event{background:#002040;color:#3498db}"
".combined{background:#2d003d;color:#9b59b6}"
"footer{text-align:center;padding:14px;color:#333;font-size:.72rem}"
"@media(max-width:480px){.grid{grid-template-columns:1fr 1fr}.val{font-size:1.6rem}}"
"</style></head><body>"
"<header>"
"  <div><h1>&#9749; BioSense Monitor</h1>"
"  <div class='sub'>Device: " DEVICE_ID "</div></div>"
"  <span id='badge' class='badge ok'>Loading...</span>"
"</header>"
"<div id='alertBar' class='alert-bar'>"
"  <h3 id='alertTitle'></h3><p id='alertDetail'></p>"
"</div>"
"<div class='temp-bar'>"
"  <div id='tempBig' class='temp-big'>--</div>"
"  <div class='temp-label'>Body Temperature (DS18B20) &deg;C"
"    &nbsp;&nbsp;&#9679;&nbsp; Warning &gt;30&deg;C &nbsp;&#9679;&nbsp; Critical &gt;34&deg;C</div>"
"</div>"
"<div class='grid'>"
"  <div class='card'><div class='lbl'>Heart Rate</div>"
"    <div class='val' id='hrVal'>--</div><div class='unit'>bpm</div></div>"
"  <div class='card'><div class='lbl'>SpO2</div>"
"    <div class='val' id='spo2Val'>--</div><div class='unit'>%</div></div>"
"  <div class='card'><div class='lbl'>GSR Raw</div>"
"    <div class='val' id='gsrVal'>--</div><div class='unit'>ADC</div></div>"
"  <div class='card'><div class='lbl'>Stress</div>"
"    <div class='val' id='stressVal' style='font-size:1rem;padding-top:14px'>--</div>"
"    <div class='unit'>&nbsp;</div></div>"
"</div>"
"<section>"
"  <h2>Recent Alerts</h2>"
"  <table><thead><tr><th>Time</th><th>Type</th><th>Temp</th><th>HR</th><th>SpO2</th></tr></thead>"
"  <tbody id='tbl'><tr><td colspan='5' style='color:#333;text-align:center'>"
"    No alerts yet</td></tr></tbody></table>"
"</section>"
"<footer id='foot'>Connecting...</footer>"
"<script>"
"async function refresh(){"
"  try{"
"    const d=await(await fetch('/data')).json();"
"    document.getElementById('tempBig').textContent=d.temp>0?d.temp.toFixed(1)+'°':'--';"
"    document.getElementById('tempBig').style.color=d.temp_color;"
"    document.getElementById('hrVal').textContent=d.hr_valid?d.hr:'--';"
"    document.getElementById('hrVal').style.color=d.hr_color;"
"    document.getElementById('spo2Val').textContent=d.spo2_valid?d.spo2:'--';"
"    document.getElementById('spo2Val').style.color=d.spo2_color;"
"    document.getElementById('gsrVal').textContent=d.gsr_raw;"
"    document.getElementById('stressVal').textContent=d.stress;"
"    document.getElementById('stressVal').style.color=d.stress_color;"
"    const ab=document.getElementById('alertBar');"
"    const badge=document.getElementById('badge');"
"    if(d.alert_active){"
"      const t=d.alert_type;"
"      ab.classList.add('show');"
"      document.getElementById('alertTitle').textContent="
"        (t==='temp_critical'?'🔴 CRITICAL: Temperature '+d.temp.toFixed(1)+'°C — above 34°C!'"
"        :t==='temp_warning'?'🟡 WARNING: Temperature '+d.temp.toFixed(1)+'°C — above 30°C'"
"        :'⚠ Alert: '+t.replace(/_/g,' ').toUpperCase());"
"      document.getElementById('alertDetail').textContent="
"        'HR: '+(d.hr_valid?d.hr+' bpm':'N/A')+' | SpO2: '+(d.spo2_valid?d.spo2+'%':'N/A')"
"        +' | Stress: '+d.stress;"
"      badge.className='badge '+(t==='temp_critical'?'crit':'warn');"
"      badge.textContent=t==='temp_critical'?'🔴 CRITICAL':'🟡 WARNING';"
"    } else {"
"      ab.classList.remove('show');"
"      badge.className='badge ok';"
"      badge.textContent='✓ Normal';"
"    }"
"    document.getElementById('foot').textContent="
"      'Last update: '+new Date().toLocaleTimeString()+' | Uptime: '+d.uptime;"
"    const ar=await(await fetch('/alerts')).json();"
"    const tb=document.getElementById('tbl');"
"    if(!ar.length){tb.innerHTML='<tr><td colspan=5 style=\"color:#333;text-align:center\">No alerts</td></tr>';return;}"
"    tb.innerHTML=ar.map(a=>"
"      '<tr><td>'+a.time+'</td>'"
"      +'<td><span class=\"pill '+(a.type||'')+'\">'+a.type.replace(/_/g,' ')+'</span></td>'"
"      +'<td>'+(a.temp?a.temp.toFixed(1)+'°C':'-')+'</td>'"
"      +'<td>'+(a.hr>0?a.hr+' bpm':'-')+'</td>'"
"      +'<td>'+(a.spo2>0?a.spo2+'%':'-')+'</td></tr>'"
"    ).join('');"
"  }catch(e){console.error(e);}"
"}"
"refresh();setInterval(refresh,5000);"
"</script></body></html>");

    g_server.send(200, "text/html", html);
}

// ── GET /data — JSON ─────────────────────────────────────────
void webHandleData() {
    char ut[12]; uptimeString(ut, sizeof(ut));
    char json[512];
    snprintf(json, sizeof(json),
        "{"
        "\"temp\":%.2f,\"temp_color\":\"%s\","
        "\"hr\":%d,\"hr_valid\":%s,\"hr_color\":\"%s\","
        "\"spo2\":%d,\"spo2_valid\":%s,\"spo2_color\":\"%s\","
        "\"gsr_raw\":%u,\"gsr_cond\":%.4f,"
        "\"stress\":\"%s\",\"stress_color\":\"%s\","
        "\"alert_active\":%s,\"alert_type\":\"%s\","
        "\"audio_busy\":%s,\"uptime\":\"%s\""
        "}",
        g_ds_temp, tempAlertColor(),
        (int)g_hr,   g_hr_valid  ?"true":"false", hrColor(),
        (int)g_spo2, g_spo2_valid?"true":"false", spo2Color(),
        (unsigned)g_gsr_raw, g_gsr_cond,
        stressLabel(g_stress_idx), stressColor(g_stress_idx),
        g_alert_active?"true":"false", g_alert_type,
        g_audio_busy?"true":"false", ut
    );
    g_server.sendHeader("Access-Control-Allow-Origin","*");
    g_server.send(200, "application/json", json);
}

// ── GET /alerts — ring-buffer JSON ───────────────────────────
void webHandleAlerts() {
    String json = "[";
    int total = min(g_alert_history_count, (int)MAX_ALERT_HISTORY);
    for (int i = 0; i < total; i++) {
        int idx = (g_alert_history_head - 1 - i + MAX_ALERT_HISTORY) % MAX_ALERT_HISTORY;
        AlertRecord& r = g_alert_history[idx];
        if (i) json += ",";
        char e[200];
        snprintf(e, sizeof(e),
            "{\"time\":\"%s\",\"type\":\"%s\","
            "\"temp\":%.2f,\"hr\":%d,\"spo2\":%d}",
            r.time_str, r.type, r.temp, r.hr, r.spo2);
        json += e;
    }
    json += "]";
    g_server.sendHeader("Access-Control-Allow-Origin","*");
    g_server.send(200, "application/json", json);
}

// ============================================================
//  SECTION 14 — Helpers
// ============================================================
void pushAlertHistory(const char* type) {
    AlertRecord& r = g_alert_history[g_alert_history_head % MAX_ALERT_HISTORY];
    strncpy(r.type, type, sizeof(r.type)-1);
    uptimeString(r.time_str, sizeof(r.time_str));
    r.temp = g_ds_temp;
    r.hr   = g_hr;
    r.spo2 = g_spo2;
    r.gsr_raw = g_gsr_raw;
    g_alert_history_head++;
    if (g_alert_history_count < MAX_ALERT_HISTORY) g_alert_history_count++;
}

void uptimeString(char* buf, size_t len) {
    uint32_t s = millis() / 1000;
    snprintf(buf, len, "%02u:%02u:%02u", s/3600, (s%3600)/60, s%60);
}

void generateSessionID() {
    snprintf(g_session_id, sizeof(g_session_id), "%08X", esp_random());
}

void debugPrint() {
    if (!DEBUG_VERBOSE) return;
    Serial.println(F("─────────────────────────────────────────"));
    Serial.printf("Temp   : %.2f C   [%s]\n", g_ds_temp, g_alert_type);
    Serial.printf("HR     : %s bpm  |  SpO2 : %s %%\n",
                  g_hr_valid   ? String((int)g_hr).c_str()   : "N/A",
                  g_spo2_valid ? String((int)g_spo2).c_str() : "N/A");
    Serial.printf("GSR    : %u raw  |  Cond : %.3f uS  |  %s\n",
                  (unsigned)g_gsr_raw, g_gsr_cond, stressLabel(g_stress_idx));
    Serial.printf("SD: %s  |  Audio: %s  |  WiFi: %s\n",
                  g_sd_ok?"OK":"no",
                  g_audio_busy?"playing":"idle",
                  WiFi.status()==WL_CONNECTED?"OK":"offline");
    Serial.println(F("─────────────────────────────────────────"));
}
