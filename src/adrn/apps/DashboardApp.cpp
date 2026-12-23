// Dashboard: clock, date, battery, weather, monitor summary, mesh/notes counters. Low-power mode
// redraws it every N minutes from deep sleep.
#include "Apps.h"
#include "../ui/Shell.h"
#include "../ui/LvglPort.h"
#include "../hal/Board.h"
#include "../hal/Log.h"
#include "../net/WifiManager.h"
#include "../net/Monitor.h"
#include "../net/Weather.h"
#include <Preferences.h>
#include <SD.h>

namespace adrn {
static lv_obj_t *buildDashboard(lv_obj_t *parent);
static void rebuild() { lv_obj_clean(shell.content()); buildDashboard(shell.content()); lvport.setRefresh(Refresh::Clean); }
static uint16_t lowPowerMin() { Preferences p; uint16_t m = 15; if (p.begin("adrn", true)) { m = p.getUShort("dash_min", 15); p.end(); } return m; }
static void setLowPowerMin(uint16_t m) { Preferences p; if (p.begin("adrn", false)) { p.putUShort("dash_min", m); p.end(); } }
bool dashboardLowPowerArmed() { Preferences p; bool a = false; if (p.begin("adrn", true)) { a = p.getBool("dash_mode", false); p.end(); } return a; }
void dashboardArm(bool on) { Preferences p; if (p.begin("adrn", false)) { p.putBool("dash_mode", on); p.end(); } }

static void refreshWeather(bool force) {
    GpsFix f = gps.fix(); double lat = f.lat, lng = f.lng;
    Preferences p;
    if (f.valid) { if (p.begin("adrn", false)) { p.putFloat("last_lat", lat); p.putFloat("last_lng", lng); p.end(); } }
    else if (p.begin("adrn", true)) { lat = p.getFloat("last_lat", 0); lng = p.getFloat("last_lng", 0); p.end(); }
    if (lat == 0 && lng == 0) return;
    if (!force && weather.info().valid && millis() - weather.info().fetched < 30 * 60000UL) return;
    if (wifi.connected()) weather.fetch(lat, lng);
}

static lv_obj_t *buildDashboard(lv_obj_t *parent) {
    Shell::makeHeader(parent, "Dashboard");
    lv_obj_t *col = uiColumn(parent); lv_obj_set_style_pad_row(col, 10, 0);
    char b[220];
    time_t now = time(nullptr); struct tm t; localtime_r(&now, &t);
    strftime(b, sizeof b, "%H:%M", &t); lv_obj_t *clk = lv_label_create(col); lv_label_set_text(clk, b); lv_obj_set_style_text_font(clk, &lv_font_montserrat_48, 0);
    strftime(b, sizeof b, "%A, %d %B %Y", &t); lv_obj_t *d = uiText(col, b); lv_obj_set_style_text_font(d, &lv_font_montserrat_24, 0);
    BatteryInfo bi = power.last();
    snprintf(b, sizeof b, LV_SYMBOL_BATTERY_FULL "  %u%%  %s      " LV_SYMBOL_WIFI "  %s", bi.soc, bi.chargeDone ? "full" : bi.charging ? "charging" : (String(bi.remainMah) + " mAh left").c_str(), wifi.connected() ? wifi.ssid().c_str() : "off");
    uiText(col, b);
    refreshWeather(false);
    const WeatherInfo &w = weather.info();
    if (w.valid) snprintf(b, sizeof b, "%s   %.0f°C   (%.0f to %.0f)   wind %.0f km/h", Weather::describe(w.code), w.tempC, w.minC, w.maxC, w.windKmh);
    else strcpy(b, wifi.connected() ? "Weather: no position yet. Wait for GPS or set a location below." : "Weather: needs Wi-Fi");
    lv_obj_t *wl = uiText(col, b); lv_obj_set_style_text_font(wl, &lv_font_montserrat_24, 0);
    GpsFix f = gps.fix();
    if (f.valid) { snprintf(b, sizeof b, LV_SYMBOL_GPS "  %.4f, %.4f   %u sats", f.lat, f.lng, f.sats); uiText(col, b); }
    auto cs = monitor.checks(); int down = 0; String downNames;
    for (auto &c : cs) if (c.known && !c.up) { down++; if (downNames.length() < 120) downNames += (downNames.isEmpty() ? "" : ", ") + c.name; }
    if (!cs.empty()) { if (down) snprintf(b, sizeof b, LV_SYMBOL_WARNING "  %d of %u services DOWN: %s", down, (unsigned)cs.size(), downNames.c_str()); else snprintf(b, sizeof b, LV_SYMBOL_OK "  All %u services up", (unsigned)cs.size()); lv_obj_t *m = uiText(col, b); lv_obj_set_style_text_font(m, &lv_font_montserrat_24, 0); if (down) { lv_obj_set_style_bg_color(m, lv_color_black(), 0); lv_obj_set_style_bg_opa(m, LV_OPA_COVER, 0); lv_obj_set_style_text_color(m, lv_color_white(), 0); lv_obj_set_style_pad_all(m, 8, 0); } }
    uint32_t notes = storage.countFiles("/notes"), books = storage.countFiles("/books");
    snprintf(b, sizeof b, LV_SYMBOL_FILE "  %lu books   " LV_SYMBOL_EDIT "  %lu notes   " LV_SYMBOL_SHUFFLE "  LoRa rx %u", (unsigned long)books, (unsigned long)notes, radio.rxCount()); uiText(col, b);
    uiButton(col, LV_SYMBOL_REFRESH "  Refresh", [](lv_event_t *) { refreshWeather(true); monitor.runNow(SIZE_MAX); rebuild(); });
    uiButton(col, LV_SYMBOL_GPS "  Set weather location (lat, lng)", [](lv_event_t *) {
        char cur[40] = ""; Preferences p; if (p.begin("adrn", true)) { float la = p.getFloat("last_lat", 0), ln = p.getFloat("last_lng", 0); if (la != 0 || ln != 0) snprintf(cur, sizeof cur, "%.4f, %.4f", la, ln); p.end(); }
        promptText(shell.content(), "Location: latitude, longitude", cur, false, [](const String &t) {
            int c = t.indexOf(','); if (c < 0) { shell.toast("Enter latitude, longitude e.g. -34.93, 138.60"); return; }
            float la = t.substring(0, c).toFloat(), ln = t.substring(c + 1).toFloat();
            if (la < -90 || la > 90 || ln < -180 || ln > 180) { shell.toast("Out of range"); return; }
            Preferences p; if (p.begin("adrn", false)) { p.putFloat("last_lat", la); p.putFloat("last_lng", ln); p.end(); }
            weather.invalidate(); refreshWeather(true); rebuild();
        });
    });
    snprintf(b, sizeof b, LV_SYMBOL_POWER "  Low power: redraw every %u min", lowPowerMin());
    uiButton(col, b, [](lv_event_t *e) { static const uint16_t v[] = { 5, 15, 30, 60 }; int i = 0; for (int k = 0; k < 4; k++) if (v[k] == lowPowerMin()) i = k; setLowPowerMin(v[(i + 1) % 4]); char t[96]; snprintf(t, sizeof t, LV_SYMBOL_POWER "  Low power: redraw every %u min", lowPowerMin()); lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), t); });
    uiButton(col, LV_SYMBOL_POWER "  Start low-power dashboard", [](lv_event_t *) { dashboardArm(true); shell.toast("Low-power dashboard. Touch or BOOT returns to normal."); lv_timer_handler(); lvport.tick(); delay(1200); sleeper.deep(lowPowerMin() * 60, true); });
    uiText(col, "Low-power mode sleeps between redraws (days of battery). Wi-Fi is used briefly each cycle for the clock, weather and checks.");
    return col;
}
void registerDashboardApp() { shell.registerApp({ "Dashboard", LV_SYMBOL_HOME, buildDashboard }); }

// Called from setup() when woken by the timer in low-power mode: render once, sleep again.
void dashboardLowPowerCycle() {
    uint32_t t0 = millis();
    while (!wifi.connected() && millis() - t0 < 15000) { wifi.tick(); delay(100); }
    if (wifi.connected()) { refreshWeather(false); monitor.runAllBlocking(20000); }
    shell.open(shell.appIndex("Dashboard"));
    lvport.setRefresh(Refresh::Clean); lv_timer_handler(); lvport.tick(); delay(1500);
    Log.println("[dash] cycle done, sleeping");
    sleeper.deep(lowPowerMin() * 60, true);
}
}
