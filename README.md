# BioSense v2.0 — ESP32-S3 Biometric Monitor

Reads **HR, SpO₂, skin temp, ambient temp, GSR/EDA** and — on any alert condition — simultaneously:
1. **Plays a WAV alert sound** from SD card via I2S DAC
2. **Uploads to Supabase** (`health` table) over HTTPS
3. **Updates the family web dashboard** (auto-refreshing, served from the ESP32)

---

## Complete Pin Map

| Sensor / Module       | Signal        | ESP32-S3 GPIO |
|-----------------------|---------------|--------------|
| MAX30102 VCC          | 3.3V          | —            |
| MAX30102 GND          | GND           | —            |
| MAX30102 SDA          | I2C Data      | GPIO 8       |
| MAX30102 SCL          | I2C Clock     | GPIO 9       |
| MLX90614 VCC          | 3.3V          | —            |
| MLX90614 GND          | GND           | —            |
| MLX90614 SDA          | I2C Data      | GPIO 8 (shared) |
| MLX90614 SCL          | I2C Clock     | GPIO 9 (shared) |
| Grove GSR VCC         | 3.3V          | —            |
| Grove GSR GND         | GND           | —            |
| Grove GSR SIG         | Analog In     | GPIO 4       |
| SD Card CS            | SPI SS        | GPIO 10      |
| SD Card MOSI          | SPI MOSI      | GPIO 11      |
| SD Card SCK           | SPI Clock     | GPIO 12      |
| SD Card MISO          | SPI MISO      | GPIO 13      |
| I2S DAC BCLK (MAX98357A) | I2S Bit Clock | GPIO 14  |
| I2S DAC LRC / WS     | I2S Word Select | GPIO 15    |
| I2S DAC DIN           | I2S Data Out  | GPIO 16      |

> I2C pull-ups (4.7 kΩ) recommended on SDA/SCL if not already on breakout boards.

---

## SD Card Audio Files

Place WAV files in the **root** of the SD card:

| Filename        | Plays on condition |
|-----------------|-------------------|
| `alert.wav`     | Fallback / general alert |
| `spo2_low.wav`  | SpO₂ < 95% |
| `hr_high.wav`   | HR > 100 bpm |
| `hr_low.wav`    | HR < 50 bpm |
| `temp_high.wav` | Skin temp > 37.5 °C |
| `stress.wav`    | GSR stress event |

Format: **16-bit PCM WAV**, mono or stereo, any sample rate (8–44.1 kHz).  
If a specific file is missing, falls back to `alert.wav`.

---

## Family Web Dashboard

After boot, the ESP32 hosts a dashboard on **port 80**:

```
http://<device-IP>/         ← Full dashboard (auto-refresh every 5 s)
http://<device-IP>/data     ← JSON snapshot of current readings
http://<device-IP>/alerts   ← JSON array of recent alert history
```

The IP address is printed on Serial after connecting:
```
[WEB] Server on http://192.168.x.x/
```

**Dashboard features:**
- Color-coded vitals cards (green / amber / red)
- Live alert banner with flashing animation
- Recent alerts table (last 10 alerts)
- Auto-refreshes every 5 seconds via JavaScript fetch

---

## Alert Thresholds (edit in `config.h`)

| Condition | Threshold | Alert Type |
|-----------|-----------|------------|
| SpO₂ | < 95% | `spo2_low` |
| Heart Rate | < 50 bpm | `hr_low` |
| Heart Rate | > 100 bpm | `hr_high` |
| Skin Temp | > 37.5 °C | `temp_high` |
| Skin Temp | < 33.0 °C | `temp_low` |
| GSR delta from baseline | > 300 ADC counts | `stress_event` |
| Multiple conditions | 2 or more | `combined` |

---

## Supabase Setup

1. Go to **SQL Editor** → paste & run `supabase_setup.sql`
2. Table: `health`  · Project: `ymhyqhjelwnaspmlabql.supabase.co`
3. Credentials are already embedded in `config.h`

Routine uploads: every **60 seconds**  
Alert uploads: every **5 seconds** while alert is active

---

## Arduino IDE Settings

- **Board**: ESP32S3 Dev Module
- **Partition Scheme**: Default 4MB with spiffs (or Huge APP)
- **USB Mode**: Hardware CDC and JTAG
- No extra library installs — all built-in with ESP32 Arduino core ≥ 3.x

---

## FreeRTOS Task Layout

| Task | Core | Priority | Description |
|------|------|----------|-------------|
| `loop()` (Arduino) | Core 1 | Default | Sensor collection + algorithm + upload |
| `WebSrv` | Core 0 | 1 | WebServer::handleClient() loop |
| `AudioPlay` | Core 0 | 5 | WAV stream → I2S (created per alert, self-deletes) |
