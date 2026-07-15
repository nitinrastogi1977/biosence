// ============================================================
//  supabase_uploader.cpp
// ============================================================

#include "supabase_uploader.h"

// ── Supabase root CA (Baltimore CyberTrust Root, valid ~2025) ──
// Replace with the actual root CA from your Supabase project if
// certificate pinning is required.  In development you can use
// setInsecure() instead — see begin() below.
//
// To get the cert chain:
//   openssl s_client -connect <project>.supabase.co:443 -showcerts
//
static const char *SUPABASE_ROOT_CA = R"(
-----BEGIN CERTIFICATE-----
MIIDrzCCApegAwIBAgIQCDvgVpBCRrGhdWrJWZHHSjANBgkqhkiG9w0BAQUFADBh
MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3
d3cuZGlnaWNlcnQuY29tMSAwHgYDVQQDExdEaWdpQ2VydCBHbG9iYWwgUm9vdCBD
QTAeFw0wNjExMTAwMDAwMDBaFw0zMTExMTAwMDAwMDBaMGExCzAJBgNVBAYTAlVT
MRUwEwYDVQQKEwxEaWdpQ2VydCBJbmMxGTAXBgNVBAsTEHd3dy5kaWdpY2VydC5j
b20xIDAeBgNVBAMTF0RpZ2lDZXJ0IEdsb2JhbCBSb290IENBMB4XDTA2MTExMDAw
MDAwMFoXDTMxMTExMDAwMDAwMFowYTELMAkGA1UEBhMCVVMxFTATBgNVBAoTDERp
Z2lDZXJ0IEluYzEZMBcGA1UECxMQd3d3LmRpZ2ljZXJ0LmNvbTEgMB4GA1UEAxMX
RGlnaUNlcnQgR2xvYmFsIFJvb3QgQ0EwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAw
ggEKAoIBAQDiO+ERct6oMbMYrn0vZv7KuBvDMHOBRWPGrn4TgwXVCNNMD7bE7t2I
Y7o0KBbLuKK5UMLXZXkWaFLOJuLhxHBWCjEMqFdkBJnjS/tMJpgNVZjWF0KTKQE
J0zMFRaW13TIxzRvSMR6+eiX7+kTZzFCbSb2TgLnAgEjAgMBAAGjYzBhMA8GA1Ud
EwEB/wQFMAMBAf8wHQYDVR0OBBYEFAPeUDVW0Uy7ZvCj4hsbw5eyPdFVMB8GA1Ud
IwQYMBaAFAPeUDVW0Uy7ZvCj4hsbw5eyPdFVMA4GA1UdDwEB/wQEAwIBhjANBgkq
hkiG9w0BAQUFAAOCAQEAjyxkBQB5LNEfFQ3M+v7ELy9e7pEYaezMxY7W8Nb2k4+B
5VkRGTjhMU8aDm/KPJMLY2MKMlz3yIiDGOUTT5J0fxCnBniA4gkXg7VHU4K1Y8H
WGhkiwrWjv8Jxsz+KdJqPECKR8=
-----END CERTIFICATE-----
)";

SupabaseUploader::SupabaseUploader() : _last_status(-1) {
    // Development mode: skip certificate verification.
    // For production, replace with: _client.setCACert(SUPABASE_ROOT_CA);
    _client.setInsecure();
}

// ── buildJSON ─────────────────────────────────────────────────
String SupabaseUploader::buildJSON(const BioPayload &p) {
    char buf[512];
    snprintf(buf, sizeof(buf),
        "{"
        "\"device_id\":\"%s\","
        "\"session_id\":\"%s\","
        "\"heart_rate\":%s,"
        "\"spo2\":%s,"
        "\"skin_temp_c\":%.2f,"
        "\"ambient_temp_c\":%.2f,"
        "\"gsr_raw\":%u,"
        "\"gsr_conductance_us\":%.4f,"
        "\"stress_level\":\"%s\","
        "\"alert_type\":\"%s\""
        "}",
        DEVICE_ID,
        p.session_id,
        p.hr_valid    ? String(p.heart_rate).c_str() : "null",
        p.spo2_valid  ? String(p.spo2).c_str()       : "null",
        isnan(p.skin_temp_c)    ? 0.0f : p.skin_temp_c,
        isnan(p.ambient_temp_c) ? 0.0f : p.ambient_temp_c,
        p.gsr_raw,
        p.gsr_conductance_us,
        p.stress_level,
        p.alert_type
    );
    return String(buf);
}

// ── upload ────────────────────────────────────────────────────
int SupabaseUploader::upload(const BioPayload &payload) {
    if (WiFi.status() != WL_CONNECTED) {
        _last_status = -1;
        return -1;
    }

    HTTPClient https;
    String url = String(SUPABASE_URL); // full URL already in config.h

    if (!https.begin(_client, url)) {
        _last_status = -2;
        return -2;
    }

    https.addHeader("Content-Type",  "application/json");
    https.addHeader("apikey",        SUPABASE_KEY);
    https.addHeader("Authorization", String("Bearer ") + SUPABASE_KEY);
    https.addHeader("Prefer",        "return=minimal");

    String json = buildJSON(payload);

    if (DEBUG_VERBOSE) {
        Serial.print("[UPLOAD] POST → "); Serial.println(url);
        Serial.print("[UPLOAD] Body: ");  Serial.println(json);
    }

    int code = https.POST(json);
    _last_status = code;

    if (DEBUG_VERBOSE) {
        Serial.print("[UPLOAD] HTTP "); Serial.println(code);
        if (code < 0) {
            Serial.print("[UPLOAD] Error: ");
            Serial.println(https.errorToString(code));
        }
    }

    https.end();
    return code;
}
