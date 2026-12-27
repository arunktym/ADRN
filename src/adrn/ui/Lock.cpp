#include "Lock.h"
#include "Shell.h"
#include "LvglPort.h"
#include "../hal/Log.h"
#include <lvgl.h>
#include <Preferences.h>
#include <mbedtls/sha256.h>
#include <esp_mac.h>

namespace adrn {
ScreenLock screenLock;

enum Mode { M_NONE, M_UNLOCK, M_VERIFY, M_NEW, M_REPEAT };
static Mode mode = M_NONE;
static bool removeAfterVerify = false;
static lv_obj_t *pad = nullptr, *lblTitle = nullptr, *lblDots = nullptr, *lblMsg = nullptr;
static lv_timer_t *waitTimer = nullptr;
static String entry, firstEntry;
static uint8_t fails = 0;            // wrong tries in a row, kept across restarts
static uint32_t blockedUntil = 0;    // millis; 0 = not blocked

// The PIN itself is never stored: only a hash tied to this device. With four digits that stops a casual look
// at the settings, not someone who reads the flash chip and tries all 10000 values.
static void pinHash(const String &pin, uint8_t out[32]) {
    uint8_t mac[6] = {}; esp_efuse_mac_get_default(mac);
    mbedtls_sha256_context c; mbedtls_sha256_init(&c); mbedtls_sha256_starts_ret(&c, 0);
    mbedtls_sha256_update_ret(&c, mac, sizeof mac);
    mbedtls_sha256_update_ret(&c, (const unsigned char *)"adrn-pin-v1", 11);
    mbedtls_sha256_update_ret(&c, (const unsigned char *)pin.c_str(), pin.length());
    mbedtls_sha256_finish_ret(&c, out); mbedtls_sha256_free(&c);
}
static bool storedHash(uint8_t out[32]) { Preferences p; bool ok = false; if (p.begin("adrn", true)) { ok = p.isKey("pin_h") && p.getBytes("pin_h", out, 32) == 32; p.end(); } return ok; }
static bool pinMatches(const String &pin) {
    uint8_t want[32], got[32]; if (!storedHash(want)) return false;
    pinHash(pin, got); uint8_t d = 0; for (int i = 0; i < 32; i++) d |= want[i] ^ got[i]; return d == 0;
}
static void saveFails() { Preferences p; if (p.begin("adrn", false)) { p.putUChar("pin_fail", fails); p.end(); } }
// Five free tries, then a wait that doubles with each further wrong one: 30 s, 1 min, 2 min ... 15 min at most.
// The count is stored, so a restart does not hand out new tries.
static uint32_t waitMsFor(uint8_t f) { if (f < 5) return 0; uint32_t s = 30u << (f - 5 > 5 ? 5 : f - 5); return (s > 900 ? 900 : s) * 1000u; }

bool ScreenLock::hasPin() { uint8_t h[32]; return storedHash(h); }
bool ScreenLock::locked() const { return mode == M_UNLOCK; }

static void showDots() {
    char b[40] = ""; for (int i = 0; i < 4; i++) strcat(b, i < (int)entry.length() ? LV_SYMBOL_BULLET "   " : "_   ");
    b[strlen(b) - 3] = 0; lv_label_set_text(lblDots, b);
}
static void showMsg(const char *m) { if (strcmp(lv_label_get_text(lblMsg), m)) lv_label_set_text(lblMsg, m); }
static bool blocked() {
    if (!blockedUntil) return false;
    int32_t left = (int32_t)(blockedUntil - millis());
    if (left <= 0) { blockedUntil = 0; showMsg("Try again."); return false; }
    char b[64]; if (left > 60000) snprintf(b, sizeof b, "Too many wrong tries. Wait %d min.", (int)((left + 59999) / 60000)); else snprintf(b, sizeof b, "Too many wrong tries. Wait %d s.", (int)((left + 9999) / 10000) * 10);
    showMsg(b); return true;
}
static void closePad() {
    if (waitTimer) { lv_timer_del(waitTimer); waitTimer = nullptr; }
    // The finger is still on the last key: without this, the page underneath would take the rest of the touch as a tap.
    for (lv_indev_t *in = lv_indev_get_next(nullptr); in; in = lv_indev_get_next(in)) lv_indev_wait_release(in);
    if (pad) { lv_obj_del_async(pad); pad = nullptr; }
    mode = M_NONE; entry = ""; firstEntry = "";
    lvport.requestFullClean();
}
static void setTitle() { lv_label_set_text(lblTitle, mode == M_UNLOCK ? "Enter PIN" : mode == M_VERIFY ? "Current PIN" : mode == M_NEW ? "New PIN" : "New PIN again"); }

static void complete() {
    String pin = entry; entry = "";
    if (mode == M_UNLOCK || mode == M_VERIFY) {
        if (!pinMatches(pin)) {
            if (fails < 250) fails++; saveFails();
            uint32_t w = waitMsFor(fails); if (w) blockedUntil = millis() + w;
            Log.printf("[lock] wrong PIN, %u in a row\n", fails);
            showDots(); if (!blocked()) showMsg("Wrong PIN.");
            return;
        }
        if (fails) { fails = 0; saveFails(); }
        if (mode == M_UNLOCK) { Log.println("[lock] unlocked"); closePad(); return; }
        if (removeAfterVerify) { Preferences p; if (p.begin("adrn", false)) { p.remove("pin_h"); p.end(); } closePad(); if (shell.currentApp() >= 0) shell.open(shell.currentApp()); shell.toast("Screen PIN removed"); return; }   // reopening the page updates the Settings label
        mode = M_NEW; setTitle(); showDots(); showMsg("Four digits."); return;
    }
    if (mode == M_NEW) { firstEntry = pin; mode = M_REPEAT; setTitle(); showDots(); showMsg(" "); return; }
    if (pin != firstEntry) { mode = M_NEW; firstEntry = ""; setTitle(); showDots(); showMsg("The two did not match. Start again."); return; }
    uint8_t h[32]; pinHash(pin, h); bool ok = false;
    { Preferences p; if (p.begin("adrn", false)) { ok = p.putBytes("pin_h", h, 32) == 32; p.putUChar("pin_fail", 0); p.end(); } }
    fails = 0; closePad(); if (shell.currentApp() >= 0) shell.open(shell.currentApp());
    shell.toast(ok ? "Screen PIN set" : "The PIN could not be saved", 4000);
}

static void keyCb(lv_event_t *e) {
    lv_obj_t *m = lv_event_get_target(e);
    uint16_t id = lv_btnmatrix_get_selected_btn(m); if (id == LV_BTNMATRIX_BTN_NONE) return;
    const char *t = lv_btnmatrix_get_btn_text(m, id); if (!t) return;
    if (!strcmp(t, "Cancel")) { closePad(); return; }
    if (blocked()) return;
    if (!strcmp(t, LV_SYMBOL_BACKSPACE)) { if (entry.length()) entry.remove(entry.length() - 1); showDots(); return; }
    if (t[0] < '0' || t[0] > '9' || entry.length() >= 4) return;
    entry += t[0]; showDots();
    if (entry.length() == 4) { lvport.flushNow(false); complete(); }
}

static void openPad(Mode m) {
    if (pad) { lv_obj_del(pad); pad = nullptr; }
    if (waitTimer) { lv_timer_del(waitTimer); waitTimer = nullptr; }
    mode = m; entry = ""; firstEntry = "";
    pad = lv_obj_create(lv_layer_sys());             // above every page, popup, toast and the quick panel
    lv_obj_remove_style_all(pad);
    lv_obj_set_size(pad, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(pad, lv_color_white(), 0); lv_obj_set_style_bg_opa(pad, LV_OPA_COVER, 0);
    lv_obj_add_flag(pad, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(pad, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *box = lv_obj_create(pad); lv_obj_remove_style_all(box);        // inside the visible glass
    lv_obj_set_pos(box, shell.frameX(), shell.frameY());
    lv_obj_set_size(box, shell.frameWidth(), shell.frameHeight());
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    const bool wide = shell.frameWidth() > shell.frameHeight();
    lv_obj_set_style_pad_row(box, wide ? 8 : 22, 0);
    if (!wide) Shell::makeMark(box, 72);
    lblTitle = lv_label_create(box); lv_obj_set_style_text_font(lblTitle, &lv_font_montserrat_28, 0); lv_obj_set_style_text_color(lblTitle, lv_color_black(), 0);
    lblDots = lv_label_create(box); lv_obj_set_style_text_font(lblDots, &lv_font_montserrat_32, 0); lv_obj_set_style_text_color(lblDots, lv_color_black(), 0);
    lblMsg = lv_label_create(box); lv_label_set_text(lblMsg, " "); lv_obj_set_style_text_font(lblMsg, &lv_font_montserrat_18, 0); lv_obj_set_style_text_color(lblMsg, lv_color_make(60, 60, 60), 0);
    static const char *MAP_LOCK[] = { "1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n", " ", "0", LV_SYMBOL_BACKSPACE, "" };
    static const char *MAP_SET[]  = { "1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n", "Cancel", "0", LV_SYMBOL_BACKSPACE, "" };
    lv_obj_t *keys = lv_btnmatrix_create(box);
    lv_btnmatrix_set_map(keys, m == M_UNLOCK ? MAP_LOCK : MAP_SET);
    if (m == M_UNLOCK) lv_btnmatrix_set_btn_ctrl(keys, 9, LV_BTNMATRIX_CTRL_HIDDEN);
    int kw = shell.frameWidth() - 80; if (kw > 440) kw = 440;
    int kh = wide ? shell.frameHeight() - 150 : 400; if (kh > 400) kh = 400;
    lv_obj_set_size(keys, kw, kh);
    lv_obj_set_style_text_font(keys, &lv_font_montserrat_28, 0);
    lv_obj_set_style_border_width(keys, 0, 0); lv_obj_set_style_pad_all(keys, 0, 0); lv_obj_set_style_pad_gap(keys, 12, 0);
    lv_obj_set_style_radius(keys, 14, LV_PART_ITEMS); lv_obj_set_style_border_width(keys, 2, LV_PART_ITEMS);
    lv_obj_set_style_border_color(keys, lv_color_black(), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(keys, lv_color_white(), LV_PART_ITEMS); lv_obj_set_style_bg_opa(keys, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_text_color(keys, lv_color_black(), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(keys, lv_color_white(), LV_PART_ITEMS | LV_STATE_PRESSED);     // no pressed look: it would cost a refresh per key
    lv_obj_set_style_text_color(keys, lv_color_black(), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_add_event_cb(keys, keyCb, LV_EVENT_VALUE_CHANGED, nullptr);
    setTitle(); showDots();
    if (m == M_NEW) showMsg("Four digits.");
    blocked();
    waitTimer = lv_timer_create([](lv_timer_t *) { if (pad && blockedUntil) blocked(); }, 5000, nullptr);
    lvport.setRefresh(Refresh::Clean);
}

void ScreenLock::lock() {
    if (!hasPin() || mode == M_UNLOCK) return;
    { Preferences p; if (p.begin("adrn", true)) { fails = p.getUChar("pin_fail", 0); p.end(); } }
    uint32_t w = waitMsFor(fails); if (w && !blockedUntil) blockedUntil = millis() + w;
    Shell::closePopup();
    openPad(M_UNLOCK);
}

void ScreenLock::settings() {
    if (!hasPin()) { Shell::closePopup(); openPad(M_NEW); return; }
    lv_obj_t *body = Shell::popup("Screen PIN", 420);
    lv_obj_t *l = lv_label_create(body); lv_label_set_text(l, "A PIN is set. It is asked for at every start and every wake from sleep. Changing or removing it needs the current PIN.");
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_width(l, lv_pct(100));
    auto btn = [&](const char *txt, lv_event_cb_t cb) { lv_obj_t *b = lv_btn_create(body); lv_obj_set_size(b, lv_pct(100), 54); lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr); lv_obj_t *t = lv_label_create(b); lv_label_set_text(t, txt); lv_obj_center(t); };
    btn(LV_SYMBOL_EDIT "  Change PIN", [](lv_event_t *) { Shell::closePopup(); removeAfterVerify = false; openPad(M_VERIFY); });
    btn(LV_SYMBOL_TRASH "  Remove PIN", [](lv_event_t *) { Shell::closePopup(); removeAfterVerify = true; openPad(M_VERIFY); });
}
}
