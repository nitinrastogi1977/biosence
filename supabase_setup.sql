-- ============================================================
--  BioSense v3.0 — Supabase Table Setup
--  Table: health   (matches SUPABASE_URL in config.h)
-- ============================================================

CREATE TABLE IF NOT EXISTS health (
    id                  BIGSERIAL PRIMARY KEY,
    created_at          TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    device_id           TEXT NOT NULL DEFAULT 'biosense-001',
    session_id          TEXT,

    -- DS18B20 temperature (primary alert field)
    temperature_c       FLOAT,

    -- MAX30102 (optional, null if no finger)
    heart_rate          INTEGER CHECK (heart_rate BETWEEN 0 AND 300),
    spo2                INTEGER CHECK (spo2       BETWEEN 0 AND 100),

    -- Grove GSR
    gsr_raw             INTEGER CHECK (gsr_raw BETWEEN 0 AND 4095),
    gsr_conductance_us  FLOAT,
    stress_level        TEXT,

    -- Alert
    alert_type          TEXT NOT NULL DEFAULT 'routine'
    --  Values: routine | temp_warning | temp_critical | spo2_low
    --          hr_low  | hr_high      | stress_event  | combined
);

ALTER TABLE health ENABLE ROW LEVEL SECURITY;

-- Device writes with anon key
CREATE POLICY "device_insert"
    ON health FOR INSERT TO anon WITH CHECK (true);

-- Dashboard / family reads with authenticated key
CREATE POLICY "auth_select"
    ON health FOR SELECT TO authenticated USING (true);

-- Indexes
CREATE INDEX IF NOT EXISTS idx_health_time
    ON health (created_at DESC);

CREATE INDEX IF NOT EXISTS idx_health_alerts
    ON health (alert_type, created_at DESC)
    WHERE alert_type != 'routine';

-- Live view for Supabase dashboard
CREATE OR REPLACE VIEW health_live AS
SELECT  device_id, session_id, created_at,
        ROUND(temperature_c::NUMERIC,2) AS temp_c,
        heart_rate, spo2,
        gsr_raw,
        ROUND(gsr_conductance_us::NUMERIC,4) AS gsr_us,
        stress_level, alert_type
FROM    health
ORDER BY created_at DESC
LIMIT 200;

-- Quick test insert:
-- INSERT INTO health (device_id, temperature_c, stress_level, alert_type)
-- VALUES ('biosense-001', 31.5, 'normal', 'temp_warning');
