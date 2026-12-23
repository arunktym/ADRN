#include "../hal/Log.h"
#include "Weather.h"
#include "Https.h"

namespace adrn {
Weather weather;
static float num(const String &j, const char *key, int from = 0) { String k = String("\"") + key + "\":"; int i = j.indexOf(k, from); if (i < 0) return 0; return j.substring(i + k.length()).toFloat(); }
static float arr0(const String &j, const char *key) { String k = String("\"") + key + "\":["; int i = j.indexOf(k); if (i < 0) return 0; return j.substring(i + k.length()).toFloat(); }
bool Weather::fetch(double lat, double lng) {
    char url[260]; snprintf(url, sizeof url, "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f&current=temperature_2m,weather_code,wind_speed_10m&daily=temperature_2m_max,temperature_2m_min&forecast_days=1&timezone=auto", lat, lng);
    HttpsResult r = httpsGet(url, 4096, 10000);
    if (r.status != 200) { Log.printf("[weather] HTTP %d %s\n", r.status, r.error.c_str()); return false; }
    String j = r.body;
    int cur = j.indexOf("\"current\":");
    info_.tempC = num(j, "temperature_2m", cur); info_.code = (int)num(j, "weather_code", cur); info_.windKmh = num(j, "wind_speed_10m", cur);
    info_.maxC = arr0(j, "temperature_2m_max"); info_.minC = arr0(j, "temperature_2m_min");
    info_.valid = true; info_.fetched = millis();
    Log.printf("[weather] %.1f C, code %d, %.0f-%.0f\n", info_.tempC, info_.code, info_.minC, info_.maxC);
    return true;
}
const char *Weather::describe(int c) {
    if (c == 0) return "Clear"; if (c == 1) return "Mostly clear"; if (c == 2) return "Partly cloudy"; if (c == 3) return "Overcast";
    if (c == 45 || c == 48) return "Fog"; if (c >= 51 && c <= 57) return "Drizzle"; if (c >= 61 && c <= 67) return "Rain"; if (c >= 71 && c <= 77) return "Snow";
    if (c >= 80 && c <= 82) return "Showers"; if (c == 85 || c == 86) return "Snow showers"; if (c >= 95) return "Thunderstorm"; return "Unknown";
}
}
