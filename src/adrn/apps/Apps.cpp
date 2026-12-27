// First-stage apps: System status, Settings and placeholders for the rest.
#include <vector>
#include "Apps.h"
#include "../brand.h"
#include <Preferences.h>
#include "../hal/Storage.h"
#include "../hal/Sleep.h"
#include "../hal/Power.h"
#include "../hal/Display.h"
#include <SD.h>
#include <mbedtls/sha256.h>
#include <esp_ota_ops.h>
#include <Update.h>
#include "../update_key.h"
extern "C" {
#include <ed_25519.h>
}
#include "../net/Https.h"
#include "../net/WebService.h"
#include "../hal/Log.h"
#include "../hal/Rtc.h"
#include "../ui/Shell.h"
#include "../ui/LvglPort.h"
#include "../ui/Calibrate.h"
#include "../ui/Lock.h"
#include "../ui/QuickPanel.h"
#include "../ui/AdrnKeyboard.h"
#include "../input/BleKeyboard.h"
#include "../hal/Board.h"
#include <WiFi.h>
#include "../net/WifiManager.h"

namespace adrn {

static lv_obj_t *row(lv_obj_t *parent, const char *k, const char *v) {
    lv_obj_t *r = lv_obj_create(parent);
    lv_obj_remove_style_all(r);
    lv_obj_set_width(r, lv_pct(100)); lv_obj_set_height(r, LV_SIZE_CONTENT); lv_obj_set_style_pad_ver(r, 8, 0);
    lv_obj_set_style_border_side(r, LV_BORDER_SIDE_BOTTOM, 0); lv_obj_set_style_border_width(r, 1, 0); lv_obj_set_style_border_color(r, lv_color_black(), 0);
    lv_obj_t *a = lv_label_create(r); lv_label_set_text(a, k); lv_obj_align(a, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_t *b = lv_label_create(r); lv_label_set_text(b, v); lv_obj_set_width(b, 340); lv_label_set_long_mode(b, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_align(b, LV_ALIGN_TOP_RIGHT, 0, 0);
    return b;
}

lv_obj_t *uiButton(lv_obj_t *parent, const char *txt, lv_event_cb_t cb, void *ud) {
    lv_obj_t *b = lv_btn_create(parent); lv_obj_set_size(b, lv_pct(100), 54); lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    lv_obj_t *l = lv_label_create(b); lv_label_set_text(l, txt); lv_obj_center(l); return b;
}
lv_obj_t *uiText(lv_obj_t *parent, const char *txt) { lv_obj_t *l = lv_label_create(parent); lv_label_set_text(l, txt); lv_obj_set_width(l, lv_pct(100)); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); return l; }
lv_obj_t *uiToggle(lv_obj_t *parent, const char *txt, bool on, lv_event_cb_t cb) {
    lv_obj_t *r = lv_obj_create(parent); lv_obj_remove_style_all(r); lv_obj_set_size(r, lv_pct(100), 50);
    lv_obj_t *l = lv_label_create(r); lv_label_set_text(l, txt); lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *sw = lv_switch_create(r); lv_obj_set_size(sw, 80, 40); lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    return r;
}
lv_obj_t *uiColumn(lv_obj_t *parent) {
    lv_obj_t *col = lv_obj_create(parent); lv_obj_remove_style_all(col);
    lv_obj_set_size(col, lv_pct(100), lv_pct(100)); lv_obj_set_pos(col, 0, 64);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(col, 14, 0);
    lv_obj_add_flag(col, LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_scroll_dir(col, LV_DIR_VER);
    return col;
}

lv_obj_t *buildStatus(lv_obj_t *parent, lv_event_cb_t back) {
    Shell::makeHeader(parent, "System", back);
    lv_obj_t *list = lv_obj_create(parent);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, lv_pct(100), lv_pct(100));
    lv_obj_set_pos(list, 0, 64);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    char b[64];
    const BoardStatus &s = board.status();
    BatteryInfo bi = power.last();
    snprintf(b, sizeof b, "%u mV, %d mA, %u%%, %s", bi.mv, bi.ma, bi.soc, bi.chargeDone ? "full" : bi.charging ? "charging" : "on battery"); row(list, "Battery", b);
    snprintf(b, sizeof b, "%u / %u mAh, %.1f C", bi.remainMah, bi.fullMah, bi.tempC); row(list, "Gauge", b);
    snprintf(b, sizeof b, "%s %u mV", bi.usb ? "USB" : "none", bi.vbusMv); row(list, "Power in", b);
    snprintf(b, sizeof b, "%dx%d, %.0f C, %d partials", display.width(), display.height(), display.temperature(), display.partialCount()); row(list, "Display", b);
    row(list, "Touch", s.touch ? "GT911 ok" : "missing");
    struct tm t; time_t now = time(nullptr); gmtime_r(&now, &t);
    snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d UTC %s", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, rtc.valid() ? "" : "(unset)"); row(list, "Clock", b);
    if (s.sd) snprintf(b, sizeof b, "%llu / %llu MB used", storage.usedMB(), storage.totalMB()); else strcpy(b, "no card"); row(list, "SD card", b);
    if (s.lora) snprintf(b, sizeof b, "%.3f MHz SF%u BW%.0f, rx %u tx %u", radio.params().freqMHz, radio.params().sf, radio.params().bwKHz, radio.rxCount(), radio.txCount()); else strcpy(b, board.loraOn() ? "not found" : "off"); row(list, "LoRa", b);
    GpsFix f = gps.fix();
    if (!s.gps) strcpy(b, gps.enabled() ? "not found" : "off"); else if (f.valid) snprintf(b, sizeof b, "%s fix, %u sats, hdop %.1f", gps.module(), f.sats, f.hdop); else snprintf(b, sizeof b, "%s, %u sats, searching", gps.module(), f.sats); row(list, "GPS", b);
    snprintf(b, sizeof b, "%s", WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "off"); row(list, "Wi-Fi", b);
    snprintf(b, sizeof b, "heap %u KB, psram %u KB free", ESP.getFreeHeap() / 1024, ESP.getFreePsram() / 1024); row(list, "Memory", b);
    snprintf(b, sizeof b, "%u flushes, up %lu s", lvport.flushes(), millis() / 1000); row(list, "UI", b);
    return list;
}

static lv_obj_t *buildCalibrate(lv_obj_t *);
static lv_obj_t *buildSettings(lv_obj_t *parent);
static void settingsBack(lv_event_t *) { lv_obj_clean(shell.content()); buildSettings(shell.content()); lvport.setRefresh(Refresh::Clean); }
static void lightCb(lv_event_t *e) { frontlight.set(lv_slider_get_value(lv_event_get_target(e))); }
static void cleanCb(lv_event_t *) { lvport.requestFullClean(); }
static void modeCb(lv_event_t *e) {
    uint16_t i = lv_dropdown_get_selected(lv_event_get_target(e));
    display.setPolicy(i == 0 ? Refresh::Normal : i == 1 ? Refresh::Fast : Refresh::Clean);
}

static lv_obj_t *buildSettings(lv_obj_t *parent);
static const char *offName(uint16_t s) { return s == 0 ? "never" : s == 30 ? "30 s" : s == 120 ? "2 min" : s == 600 ? "10 min" : "30 min"; }

// ---- power prefs, settings backup, firmware update ----
uint16_t g_idleSleepMin = 0;
void sleepNow() {
    if (!displaySleepPicture()) Shell::showOffScreen("Sleeping", "Press BOOT to wake.");
    sleeper.deep(0);
}
void powerOffNow() {
    Shell::closePopup();
    // USB keeps the board powered whatever the charger does: deep sleep is as far off as it goes
    if (power.read().usb || !power.chargerOk()) { Shell::showOffScreen("Switched off", "Press BOOT to start."); sleeper.deep(0); }
    Shell::showOffScreen("Powered off", "Hold the PWR key for a second to start.");
    display.powerOff();
    sleeper.flush(); storage.end();             // an open note, contacts, and a clean card before the power goes
    if (power.powerOff()) delay(3000);          // the battery path opens and the board loses power here
    sleeper.deep(0);                            // still running (USB just plugged in, charger refused): sleep, BOOT wakes
}
// BOOT key: the power menu. A second press of the key closes it.
static bool powerMenuUp = false;
void powerMenu() {
    if (powerMenuUp && Shell::popupOpen()) { Shell::closePopup(); return; }
    AdrnKeyboard::destroy(); quickPanel.close();
    lv_obj_t *body = Shell::popup("Power", screenLock.hasPin() ? 520 : 450);
    powerMenuUp = true; lv_obj_add_event_cb(body, [](lv_event_t *) { powerMenuUp = false; }, LV_EVENT_DELETE, nullptr);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(body, 12, 0);
    uiButton(body, LV_SYMBOL_POWER "  Sleep (BOOT wakes)", [](lv_event_t *) { Shell::closePopup(); sleepNow(); });
    uiButton(body, power.last().usb ? LV_SYMBOL_CLOSE "  Switch off (BOOT starts)" : LV_SYMBOL_CLOSE "  Power off (PWR key starts)", [](lv_event_t *) { powerOffNow(); });
    if (screenLock.hasPin()) uiButton(body, LV_SYMBOL_EYE_CLOSE "  Lock screen", [](lv_event_t *) { Shell::closePopup(); screenLock.lock(); });
    uiButton(body, LV_SYMBOL_REFRESH "  Restart", [](lv_event_t *) { Shell::closePopup(); shell.toast("Restarting..."); lvport.flushNow(false); sleeper.flush(); delay(500); ESP.restart(); });
    uiButton(body, "Cancel", [](lv_event_t *) { Shell::closePopup(); });
}
void loadPowerPrefs() { Preferences p; if (p.begin("adrn", true)) { g_idleSleepMin = p.getUShort("idle_sleep", 0); p.end(); } }
static void savePowerPrefs() { Preferences p; if (p.begin("adrn", false)) { p.putUShort("idle_sleep", g_idleSleepMin); p.end(); } }
static const char *BACKUP_PATH = "/adrn/settings-backup.txt";

static void batteryPopup() {
    lv_obj_t *body = Shell::popup("Battery and sleep", 820);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(body, 12, 0);
    BatteryInfo b = power.read(); char t[200];
    String est;
    if (b.usb && b.charging && b.ma > 20 && b.fullMah > b.remainMah) { int m = (int)((b.fullMah - b.remainMah) * 60L / b.ma); est = "about " + String(m / 60) + " h " + String(m % 60) + " min to full"; }
    else if (b.usb) est = b.chargeDone ? "charged" : "on USB power";
    else if (b.ma < -5 && b.remainMah) { int m = (int)(b.remainMah * 60L / -b.ma); est = "about " + String(m / 60) + " h " + String(m % 60) + " min left at this rate"; }
    else est = "resting, no estimate yet";
    snprintf(t, sizeof t, "%u%%   %u mV   %+d mA\n%u of %u mAh   %.1f C\n%s", b.soc, b.mv, b.ma, b.remainMah, b.fullMah, b.tempC, est.c_str());
    lv_obj_t *l = uiText(body, t); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    lv_obj_t *bar = lv_bar_create(body); lv_obj_set_size(bar, lv_pct(100), 22); lv_bar_set_range(bar, 0, 100); lv_bar_set_value(bar, b.soc, LV_ANIM_OFF);
    uiText(body, "Deep sleep uses almost no power; the e-paper keeps its image. Only the BOOT key wakes it; a touch never does.");
    auto idleText = [](char *o, size_t n) { if (g_idleSleepMin) snprintf(o, n, LV_SYMBOL_POWER "  Sleep when idle: %u min", g_idleSleepMin); else snprintf(o, n, LV_SYMBOL_POWER "  Sleep when idle: never"); };
    idleText(t, sizeof t);
    uiButton(body, t, [](lv_event_t *e) { static const uint16_t v[] = { 0, 5, 15, 30, 60, 120 }; int i = 0; for (int k = 0; k < 6; k++) if (v[k] == g_idleSleepMin) i = k; g_idleSleepMin = v[(i + 1) % 6]; savePowerPrefs(); char o[64]; if (g_idleSleepMin) snprintf(o, sizeof o, LV_SYMBOL_POWER "  Sleep when idle: %u min", g_idleSleepMin); else snprintf(o, sizeof o, LV_SYMBOL_POWER "  Sleep when idle: never"); lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), o); });
    uiButton(body, LV_SYMBOL_CLOSE "  Power off (PWR key turns it on)", [](lv_event_t *) { powerOffNow(); });
    uiButton(body, LV_SYMBOL_POWER "  Deep sleep now", [](lv_event_t *) { Shell::closePopup(); sleepNow(); });
}

static bool backupToCard() {
    if (!storage.mounted()) return false;
    if (!SD.exists("/adrn")) SD.mkdir("/adrn");
    File f = SD.open(BACKUP_PATH, FILE_WRITE); if (!f) return false;
    String s = web.exportSettings(); f.print(s); f.close(); return s.length() > 0;
}
static bool restoreFromCard() {
    File f = SD.open(BACKUP_PATH); if (!f) return false;
    String s; s.reserve(f.size() + 1); while (f.available()) { char b[256]; int n = f.readBytes(b, sizeof b - 1); b[n] = 0; s += b; } f.close();
    return web.importSettings(s);
}

// release.json: {"version":"1.0.1","file":"https://.../adrn-1.0.1.bin","sha256":"...","notes":"..."}
static String jsonField(const String &j, const char *key) {
    int k = j.indexOf(String("\"") + key + "\""); if (k < 0) return String(); int c = j.indexOf(':', k); int q = j.indexOf('"', c + 1); int e = q >= 0 ? j.indexOf('"', q + 1) : -1;
    if (q < 0 || e < 0) return String(); String v = j.substring(q + 1, e); v.replace("\\n", "\n"); return v;
}
static int verNum(const String &v) { int a = 0, b = 0, c = 0; sscanf(v.c_str(), "%d.%d.%d", &a, &b, &c); return a * 10000 + b * 100 + c; }
static String updateUrl() { Preferences p; String u; if (p.begin("adrn", true)) { u = p.getString("upd_url", ""); p.end(); } return u; }
static String updFile, updVer, updSha, updSig;
static bool signingKeySet() { for (uint8_t b : UPDATE_PUBKEY) if (b) return true; return false; }
static bool unhexN(const String &s, uint8_t *out, size_t n) {
    if (s.length() != n * 2) return false;
    for (size_t i = 0; i < n; i++) { char b[3] = { s[2 * i], s[2 * i + 1], 0 }; char *e; out[i] = strtoul(b, &e, 16); if (*e) return false; }
    return true;
}
static void installUpdate() {
    Shell::closePopup(); shell.toast("Downloading firmware, please wait...", 60000); lvport.flushNow(false);
    HttpsResult r = httpsGet(updFile, 4 * 1024 * 1024, 180000);
    if (r.status != 200 || r.body.length() < 100000) { shell.toast(("Download failed: " + (r.error.isEmpty() ? String(r.status) : r.error)).c_str(), 6000); return; }
    {   // the checksum is required: without one a damaged or swapped file would be installed
        unsigned char h[32]; mbedtls_sha256((const unsigned char *)r.body.c_str(), r.body.length(), h, 0);
        char hex[65]; for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", h[i]); hex[64] = 0;
        if (!updSha.equalsIgnoreCase(hex)) { shell.toast("Checksum does not match, update refused", 6000); Log.printf("[upd] sha256 %s expected %s\n", hex, updSha.c_str()); return; }
    }
    if (signingKeySet()) {   // the checksum comes from the same server as the image; the signature proves who built it
        uint8_t sig[64];
        if (!unhexN(updSig, sig, 64) || !ed25519_verify(sig, (const unsigned char *)r.body.c_str(), r.body.length(), UPDATE_PUBKEY)) {
            shell.toast("Signature does not verify, update refused", 6000); Log.println("[upd] bad or missing signature"); return;
        }
        Log.println("[upd] signature ok");
        // The signature covers the image, not release.json. The image carries its own version: an old signed image
        // offered under a newer version number is refused here.
        const uint8_t *img = (const uint8_t *)r.body.c_str(); char inside[33] = "";
        if (r.body.length() > 0x60 && img[0x20] == 0x32 && img[0x21] == 0x54 && img[0x22] == 0xCD && img[0x23] == 0xAB) { memcpy(inside, img + 0x30, 32); inside[32] = 0; }
        if (verNum(inside) <= verNum(esp_ota_get_app_description()->version)) { shell.toast("The image is not newer than the installed firmware, update refused", 6000); Log.printf("[upd] image version '%s' not newer\n", inside); return; }
    }
    shell.toast("Installing...", 60000); lvport.flushNow(false);
    if (!Update.begin(r.body.length()) || Update.write((uint8_t *)r.body.c_str(), r.body.length()) != r.body.length() || !Update.end(true)) { shell.toast((String("Install failed: ") + Update.errorString()).c_str(), 6000); return; }
    Log.printf("[upd] installed %s, restarting\n", updVer.c_str()); shell.toast("Updated. Restarting...", 5000); lvport.flushNow(false); delay(1500); ESP.restart();
}
static void checkUpdate() {
    String url = updateUrl(); if (url.isEmpty()) { shell.toast("Set the update URL first (the release.json address)", 5000); return; }
    if (!url.startsWith("https://")) { shell.toast("The update URL must start with https://", 6000); return; }   // over plain http anyone on the network could substitute the firmware and its checksum
    if (!wifi.connected()) { shell.toast("Connect to Wi-Fi first"); return; }
    shell.toast("Checking for updates...", 15000); lvport.flushNow(false);
    HttpsResult r = httpsGet(url, 8192, 20000);
    if (r.status != 200) { shell.toast(("Could not read the release file: " + (r.error.isEmpty() ? String(r.status) : r.error)).c_str(), 6000); return; }
    updVer = jsonField(r.body, "version"); updFile = jsonField(r.body, "file"); updSha = jsonField(r.body, "sha256"); updSig = jsonField(r.body, "sig"); String notes = jsonField(r.body, "notes");
    const char *cur = esp_ota_get_app_description()->version;
    if (updVer.isEmpty() || updFile.isEmpty()) { shell.toast("Release file has no version or file entry", 5000); return; }
    if (updSha.length() != 64) { shell.toast("Release file has no SHA-256 checksum, update refused", 6000); return; }
    if (updFile.indexOf("://") < 0) updFile = url.substring(0, url.lastIndexOf('/') + 1) + updFile;   // release.sh writes a bare file name: it sits next to release.json
    if (!updFile.startsWith("https://")) { shell.toast("Firmware address is not https, update refused", 6000); return; }
    if (signingKeySet() && updSig.length() != 128) { shell.toast("Release is not signed, update refused", 6000); return; }
    if (verNum(updVer) <= verNum(cur)) { shell.toast((String("Up to date (") + cur + ")").c_str(), 4000); return; }
    lv_obj_t *body = Shell::popup("Update available", 640); lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(body, 12, 0);
    char t[160]; snprintf(t, sizeof t, "Installed %s, available %s", cur, updVer.c_str()); uiText(body, t);
    if (notes.length()) uiText(body, notes.c_str());
    uiButton(body, LV_SYMBOL_DOWNLOAD "  Download and install", [](lv_event_t *) { installUpdate(); });
}

static const struct { const char *name; const char *posix; } TZ_LIST[] = {
    { "Sydney, Melbourne, Canberra, Hobart", "AEST-10AEDT,M10.1.0,M4.1.0/3" },
    { "Brisbane", "AEST-10" },
    { "Adelaide", "ACST-9:30ACDT,M10.1.0,M4.1.0/3" },
    { "Darwin", "ACST-9:30" },
    { "Perth", "AWST-8" },
    { "New Zealand", "NZST-12NZDT,M9.5.0,M4.1.0/3" },
    { "India", "IST-5:30" },
    { "Singapore, Hong Kong, Manila", "<+08>-8" },
    { "Japan, Korea", "JST-9" },
    { "Dubai", "<+04>-4" },
    { "UK, Ireland", "GMT0BST,M3.5.0/1,M10.5.0" },
    { "Central Europe", "CET-1CEST,M3.5.0,M10.5.0/3" },
    { "US Eastern", "EST5EDT,M3.2.0,M11.1.0" },
    { "US Central", "CST6CDT,M3.2.0,M11.1.0" },
    { "US Pacific", "PST8PDT,M3.2.0,M11.1.0" },
    { "UTC", "UTC0" },
};
static const int TZ_COUNT = sizeof TZ_LIST / sizeof TZ_LIST[0];
void sdCardPopup() {
    lv_obj_t *body = Shell::popup("Memory card", 820);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(body, 12, 0);
    char b[200];
    if (!storage.mounted()) {
        uiText(body, "No card mounted. Insert a card and tap Mount.");
        uiButton(body, LV_SYMBOL_REFRESH "  Mount", [](lv_event_t *) { Shell::closePopup(); shell.toast(storage.begin() ? "Card mounted" : "No card found"); sdCardPopup(); });
        return;
    }
    uint64_t total = storage.totalMB(), used = storage.usedMB();
    snprintf(b, sizeof b, "%s card, %llu MB\n%llu MB used, %llu MB free", storage.cardTypeName(), storage.cardMB(), used, total - used); uiText(body, b);
    lv_obj_t *bar = lv_bar_create(body); lv_obj_set_size(bar, lv_pct(100), 22); lv_bar_set_range(bar, 0, 100); lv_bar_set_value(bar, total ? (int)(used * 100 / total) : 0, LV_ANIM_OFF);
    struct { const char *dir; const char *name; } dirs[] = { { "/books", "Books" }, { "/notes", "Notes" }, { "/pictures", "Pictures" } };
    String rows;
    for (auto &d : dirs) { uint64_t by = 0; uint32_t n = storage.countFiles(d.dir, &by); char r[64]; snprintf(r, sizeof r, "%s: %lu file(s), %.1f MB\n", d.name, (unsigned long)n, by / 1048576.0); rows += r; }
    rows.trim(); lv_obj_t *t = uiText(body, rows.c_str()); lv_obj_set_style_text_font(t, &lv_font_montserrat_18, 0);
    uiButton(body, LV_SYMBOL_DIRECTORY "  Recreate standard folders", [](lv_event_t *) { storage.ensureLayout(); shell.toast("Folders checked"); });
    uiButton(body, LV_SYMBOL_EJECT "  Unmount (safe to remove)", [](lv_event_t *) { storage.end(); Shell::closePopup(); shell.toast("Card unmounted. You can take it out."); sdCardPopup(); });
    uiButton(body, LV_SYMBOL_WARNING "  Format card (erases everything)", [](lv_event_t *e) {
        static uint32_t armed = 0;
        if (millis() - armed < 6000) {
            armed = 0; Shell::closePopup(); shell.toast("Formatting, please wait...", 20000); lvport.flushNow(false); delay(300);
            bool ok = storage.format();
            shell.toast(ok ? "Card formatted" : "Format failed", 4000); sdCardPopup();
        } else { armed = millis(); lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), LV_SYMBOL_WARNING "  Tap again within 6 s to format"); shell.toast("This erases all books, notes and pictures"); }
    });
}
static lv_obj_t *buildSettings(lv_obj_t *parent) {
    Shell::makeHeader(parent, "Settings");
    lv_obj_t *list = uiColumn(parent);
    lv_obj_set_style_pad_row(list, 16, 0);
    char b[96];

    lv_obj_t *l = lv_label_create(list); lv_label_set_text(l, "Security"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    uiButton(list, screenLock.hasPin() ? LV_SYMBOL_EYE_CLOSE "  Screen PIN: on" : LV_SYMBOL_EYE_CLOSE "  Screen PIN: off (tap to set)", [](lv_event_t *) { screenLock.settings(); });

    l = lv_label_create(list); lv_label_set_text(l, "Backlight"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    lv_obj_t *s = lv_slider_create(list); lv_obj_set_width(s, lv_pct(92)); lv_slider_set_range(s, 0, 100);
    lv_slider_set_value(s, frontlight.level(), LV_ANIM_OFF); lv_obj_add_event_cb(s, lightCb, LV_EVENT_VALUE_CHANGED, nullptr);
    snprintf(b, sizeof b, LV_SYMBOL_POWER "  Switch off when idle: %s", offName(frontlight.autoOff()));
    uiButton(list, b, [](lv_event_t *e) { static const uint16_t v[] = { 0, 30, 120, 600, 1800 }; int i = 0; for (int k = 0; k < 5; k++) if (v[k] == frontlight.autoOff()) i = k; frontlight.setAutoOff(v[(i + 1) % 5]); char t[96]; snprintf(t, sizeof t, LV_SYMBOL_POWER "  Switch off when idle: %s", offName(frontlight.autoOff())); lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), t); });

    l = lv_label_create(list); lv_label_set_text(l, "Screen"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    lv_obj_t *dd = lv_dropdown_create(list); lv_dropdown_set_options(dd, "Normal (16 grey)\nFast (black/white)\nClean (flash each time)");
    lv_dropdown_set_selected(dd, display.policy() == Refresh::Normal ? 0 : display.policy() == Refresh::Fast ? 1 : 2);
    lv_obj_set_width(dd, lv_pct(100)); lv_obj_add_event_cb(dd, modeCb, LV_EVENT_VALUE_CHANGED, nullptr);
    uiButton(list, LV_SYMBOL_REFRESH "  Clean screen now", cleanCb);
    uiButton(list, LV_SYMBOL_IMAGE "  Calibrate screen edges", [](lv_event_t *) { buildCalibrate(nullptr); });

    uiToggle(list, "Landscape (restarts)", display.landscape(), [](lv_event_t *e) { bool on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); Display::setLandscape(on); shell.toast("Restarting in the new orientation..."); lvport.flushNow(false); delay(1200); ESP.restart(); });

    l = lv_label_create(list); lv_label_set_text(l, "Storage"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    if (storage.mounted()) snprintf(b, sizeof b, LV_SYMBOL_SD_CARD "  Memory card: %llu of %llu MB used", storage.usedMB(), storage.totalMB()); else strcpy(b, LV_SYMBOL_SD_CARD "  Memory card: not mounted");
    uiButton(list, b, [](lv_event_t *) { sdCardPopup(); });

    l = lv_label_create(list); lv_label_set_text(l, "Device"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    { l = lv_label_create(list); lv_label_set_text(l, "Time zone"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
      lv_obj_t *tz = lv_dropdown_create(list); String opts; int sel = 0; String cur = Rtc::timeZone();
      for (int i = 0; i < TZ_COUNT; i++) { opts += TZ_LIST[i].name; if (i + 1 < TZ_COUNT) opts += "\n"; if (cur == TZ_LIST[i].posix) sel = i; }
      lv_dropdown_set_options(tz, opts.c_str()); lv_dropdown_set_selected(tz, sel); lv_obj_set_width(tz, lv_pct(100));
      lv_obj_add_event_cb(tz, [](lv_event_t *e) { int i = lv_dropdown_get_selected(lv_event_get_target(e)); if (i >= 0 && i < TZ_COUNT) { Rtc::setTimeZone(TZ_LIST[i].posix); shell.refreshStatus(); shell.toast("Time zone changed"); settingsBack(nullptr); } }, LV_EVENT_VALUE_CHANGED, nullptr); }
    { time_t now = time(nullptr); struct tm t; localtime_r(&now, &t); char cur[40]; if (t.tm_year + 1900 >= 2025) strftime(cur, sizeof cur, "%Y-%m-%d %H:%M", &t); else strcpy(cur, "not set");
      snprintf(b, sizeof b, LV_SYMBOL_EDIT "  Date and time: %s", cur);
      uiButton(list, b, [](lv_event_t *) {
          time_t now = time(nullptr); struct tm t; localtime_r(&now, &t); char cur[40]; if (t.tm_year + 1900 >= 2025) strftime(cur, sizeof cur, "%Y-%m-%d %H:%M", &t); else strcpy(cur, "2026-01-01 12:00");
          promptText(shell.content(), "Date and time (YYYY-MM-DD HH:MM)", cur, false, [](const String &v) {
              struct tm t = {}; int Y, M, D, h, m;
              if (sscanf(v.c_str(), "%d-%d-%d %d:%d", &Y, &M, &D, &h, &m) == 5 && Y >= 2025 && Y < 2100 && M >= 1 && M <= 12 && D >= 1 && D <= 31 && h >= 0 && h < 24 && m >= 0 && m < 60) {
                  t.tm_year = Y - 1900; t.tm_mon = M - 1; t.tm_mday = D; t.tm_hour = h; t.tm_min = m; t.tm_isdst = -1;
                  time_t e = mktime(&t);                                   // entered in the local zone
                  struct timeval tv = { .tv_sec = e, .tv_usec = 0 }; settimeofday(&tv, nullptr);
                  rtc.syncRtcFromSystem(); shell.refreshStatus(); shell.toast("Date and time set");
                  Log.printf("[rtc] set by user to %s\n", v.c_str());
              } else if (v.length()) shell.toast("Use the form 2026-12-23 20:15");
              settingsBack(nullptr);
          });
      });
      uiButton(list, LV_SYMBOL_REFRESH "  Sync time from the internet", [](lv_event_t *) { if (!wifi.connected()) { shell.toast("Connect to Wi-Fi first"); return; } wifi.resyncTime(); shell.toast("Asking the time servers..."); }); }
    uiButton(list, LV_SYMBOL_LIST "  System information", [](lv_event_t *) { lv_obj_clean(shell.content()); buildStatus(shell.content(), settingsBack); lvport.setRefresh(Refresh::Clean); });
    uiButton(list, LV_SYMBOL_BATTERY_3 "  Battery and sleep", [](lv_event_t *) { batteryPopup(); });
    uiButton(list, LV_SYMBOL_SAVE "  Back up settings to the card", [](lv_event_t *) { shell.toast(backupToCard() ? "Settings saved to /adrn/settings-backup.txt" : "Backup failed (card?)", 4000); });
    uiButton(list, LV_SYMBOL_UPLOAD "  Restore settings from the card", [](lv_event_t *e) {
        static uint32_t armed = 0;
        if (millis() - armed < 5000) { armed = 0; if (!SD.exists(BACKUP_PATH)) { shell.toast("No backup on the card"); return; } shell.toast("Restoring and restarting...", 5000); lvport.flushNow(false); if (restoreFromCard()) { delay(800); ESP.restart(); } else shell.toast("Backup file not valid", 4000); }
        else { armed = millis(); lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), LV_SYMBOL_WARNING "  Tap again within 5 s to restore"); }
    });
    { snprintf(b, sizeof b, LV_SYMBOL_DOWNLOAD "  Firmware update (%s)", String(esp_ota_get_app_description()->version).substring(0, 5).c_str()); uiButton(list, b, [](lv_event_t *) { checkUpdate(); });
      uiButton(list, LV_SYMBOL_EDIT "  Update URL", [](lv_event_t *) { promptText(shell.content(), "Address of release.json", updateUrl().c_str(), false, [](const String &v) { String u = v; u.trim(); if (!promptCancelled()) { Preferences p; if (p.begin("adrn", false)) { p.putString("upd_url", u); p.end(); } } settingsBack(nullptr); }); }); }
    { char about[160]; snprintf(about, sizeof about, ADRN_BRAND_LINE "\nVersion %s   Free and open source (MIT licence)\n" ADRN_BRAND_SITE, esp_ota_get_app_description()->version); uiText(list, about); }
    uiButton(list, LV_SYMBOL_REFRESH "  Restart", [](lv_event_t *) { shell.toast("Restarting..."); lvport.flushNow(false); delay(500); ESP.restart(); });
    return list;
}

static lv_obj_t *buildCalibrate(lv_obj_t *) {
    calibrate.start([](const Insets &) { delay(1500); ESP.restart(); });
    return nullptr;
}

void registerBuiltinApps() {
    loadPowerPrefs();
    registerReaderApp();
    registerMeshApp();
    registerDashboardApp();
    registerNotesApp();
    registerNetworkApp();
    registerShareApp();
    registerDisplayApp();
    registerFilesApp();
    shell.registerApp({ "Settings",  LV_SYMBOL_SETTINGS, buildSettings });
}
}

namespace adrn {
// ---- Bluetooth keyboard pairing ----
static lv_obj_t *bleBody = nullptr, *bleStatus = nullptr, *bleList = nullptr;
static void bleRefreshStatus() { if (bleStatus) lv_label_set_text(bleStatus, bleKb.status().c_str()); }
static void bleShowResults(const std::vector<BleKbDevice> &devs) {
    if (!bleList) return;
    lv_obj_clean(bleList);
    if (devs.empty()) { lv_obj_t *l = lv_label_create(bleList); lv_label_set_text(l, "No keyboards found. Put the keyboard in pairing mode and scan again."); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_width(bleList, lv_pct(100)); lv_obj_set_width(l, lv_pct(100)); }
    for (auto &d : devs) {
        lv_obj_t *b = lv_btn_create(bleList); lv_obj_set_size(b, lv_pct(100), 56);
        lv_obj_set_user_data(b, strdup(d.addr.c_str()));
        lv_obj_add_event_cb(b, [](lv_event_t *e) {
            const char *addr = (const char *)lv_obj_get_user_data(lv_event_get_target(e));
            shell.toast("Pairing... press a key on the keyboard", 4000);
            lv_refr_now(nullptr);
            bool ok = bleKb.pair(String(addr));
            shell.toast(ok ? "Keyboard paired" : "Pairing failed, try again", 3000);
            bleRefreshStatus();
        }, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(b, [](lv_event_t *e) { free(lv_obj_get_user_data(lv_event_get_target(e))); }, LV_EVENT_DELETE, nullptr);
        lv_obj_t *l = lv_label_create(b); lv_label_set_text_fmt(l, "%s   (%d dBm)", d.name.c_str(), d.rssi); lv_obj_center(l);
    }
    lvport.setRefresh(Refresh::Clean);
}
void showBleKeyboardPopup() {
    bleBody = Shell::popup("Bluetooth keyboard", 760);
    lv_obj_add_event_cb(bleBody, [](lv_event_t *) { bleBody = bleStatus = bleList = nullptr; }, LV_EVENT_DELETE, nullptr);
    lv_obj_set_flex_flow(bleBody, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_gap(bleBody, 10, 0);
    bleStatus = lv_label_create(bleBody); lv_label_set_long_mode(bleStatus, LV_LABEL_LONG_WRAP); lv_obj_set_width(bleStatus, lv_pct(100));
    bleRefreshStatus();
    lv_obj_t *row = lv_obj_create(bleBody); lv_obj_remove_style_all(row); lv_obj_set_size(row, lv_pct(100), 56);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW); lv_obj_set_style_pad_gap(row, 10, 0);
    lv_obj_t *b = lv_btn_create(row); lv_obj_set_size(b, lv_pct(48), 56);
    lv_obj_add_event_cb(b, [](lv_event_t *) {
        if (bleList) { lv_obj_clean(bleList); lv_obj_t *l = lv_label_create(bleList); lv_label_set_text(l, "Scanning for 8 seconds..."); }
        bleKb.scan(8, bleShowResults);
    }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *l = lv_label_create(b); lv_label_set_text(l, LV_SYMBOL_REFRESH "  Scan"); lv_obj_center(l);
    b = lv_btn_create(row); lv_obj_set_size(b, lv_pct(48), 56);
    lv_obj_add_event_cb(b, [](lv_event_t *) { bleKb.forget(); bleRefreshStatus(); shell.toast("Keyboard forgotten"); }, LV_EVENT_CLICKED, nullptr);
    l = lv_label_create(b); lv_label_set_text(l, LV_SYMBOL_TRASH "  Forget"); lv_obj_center(l);
    l = lv_label_create(bleBody); lv_label_set_text(l, "Put the keyboard in pairing mode, tap Scan, then tap it in the list. It reconnects on its own afterwards.");
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_width(l, lv_pct(100)); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    bleList = lv_obj_create(bleBody); lv_obj_remove_style_all(bleList); lv_obj_set_size(bleList, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(bleList, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_gap(bleList, 8, 0);
}
}
