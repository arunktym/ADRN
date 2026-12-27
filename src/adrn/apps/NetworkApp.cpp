// Network app: Wi-Fi connection, setup hotspot, web access.
#include "Apps.h"
#include "../ui/Shell.h"
#include "../ui/LvglPort.h"
#include "../net/WifiManager.h"
#include "../net/WebService.h"
#include "../ui/AdrnKeyboard.h"
#include "../input/BleKeyboard.h"
#include "../hal/Board.h"
#include <Preferences.h>
#include "../mesh/MeshCore.h"

#ifndef ADRN_SEED_WIFI_PASS
#define ADRN_SEED_WIFI_PASS ""
#endif

namespace adrn {

// ---- on-screen text prompt (textarea + keyboard), reused by other apps ----
static std::function<void(const String &)> promptCb;
static lv_obj_t *promptTa = nullptr;
static Refresh promptPrevPolicy = Refresh::Normal;
static bool promptCancel = false;
bool promptCancelled() { return promptCancel; }
static void promptFinish(const String &v, bool cancelled = false) {
    promptCancel = cancelled;
    AdrnKeyboard::destroy();
    display.setPolicy(promptPrevPolicy);
    lvport.setCoalesce(0);
    auto cb = promptCb; promptCb = nullptr; promptTa = nullptr;
    if (cb) cb(v);
}
void promptText(lv_obj_t *parent, const char *title, const char *initial, bool password, std::function<void(const String &)> cb) {
    AdrnKeyboard::destroy();
    lv_obj_clean(parent);
    promptCb = cb;
    lv_obj_t *hdr = lv_obj_create(parent); lv_obj_remove_style_all(hdr); lv_obj_set_size(hdr, lv_pct(100), 56);
    lv_obj_t *bb = lv_btn_create(hdr); lv_obj_set_size(bb, 110, 48);
    lv_obj_add_event_cb(bb, [](lv_event_t *) { promptFinish(String(), true); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *bl = lv_label_create(bb); lv_label_set_text(bl, LV_SYMBOL_LEFT " Back"); lv_obj_center(bl);
    lv_obj_t *l = lv_label_create(parent); lv_label_set_text(l, title); lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, 66);
    promptTa = lv_textarea_create(parent);
    lv_obj_set_size(promptTa, lv_pct(100), 64); lv_obj_align(promptTa, LV_ALIGN_TOP_LEFT, 0, 100);
    lv_textarea_set_one_line(promptTa, true); lv_textarea_set_text(promptTa, initial);
    // left by BOOT or the side key (the page is cleaned without Back or OK): undo what the prompt changed
    lv_obj_add_event_cb(promptTa, [](lv_event_t *e) { if (lv_event_get_target(e) != promptTa) return; promptTa = nullptr; promptCb = nullptr; display.setPolicy(promptPrevPolicy); lvport.setCoalesce(0); }, LV_EVENT_DELETE, nullptr);
    lv_textarea_set_password_mode(promptTa, password);
    if (password) {
        lv_obj_t *cb = lv_checkbox_create(parent); lv_checkbox_set_text(cb, "Show password"); lv_obj_align(cb, LV_ALIGN_TOP_RIGHT, 0, 176);
        lv_obj_add_event_cb(cb, [](lv_event_t *e) { if (promptTa) lv_textarea_set_password_mode(promptTa, !lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED)); }, LV_EVENT_VALUE_CHANGED, nullptr);
    }
    lv_obj_set_style_text_font(promptTa, &lv_font_montserrat_28, 0);
    AdrnKeyboard::create(parent, promptTa, shell.frameWidth(), 12, [](bool ok) { if (ok && promptTa) promptFinish(String(lv_textarea_get_text(promptTa))); else promptFinish(String(), true); });
    lvport.setRefresh(Refresh::Clean);              // draw the keyboard once, sharp
    promptPrevPolicy = display.policy();
    display.setPolicy(Refresh::Fast);               // then typed characters use the quick black-and-white waveform
    lvport.setCoalesce(350);                        // and quick successive keys merge into one refresh
}


// ---- Network: a menu of Wi-Fi, Bluetooth, LoRa and Web server pages ----
static lv_obj_t *netList = nullptr;
enum NetPage { PAGE_MENU, PAGE_WIFI, PAGE_BT, PAGE_LORA, PAGE_WEB };
static NetPage page = PAGE_MENU;
static lv_obj_t *buildNetwork(lv_obj_t *parent);
void applyLoraPreset(uint8_t i) {
    if (i >= LORA_PRESET_COUNT || i == loraPresetIndex()) return;
    loraPresetSave(i);
    meshcore.presetChanged();                    // presets differ in path hash size
    if (!board.loraOn()) { shell.toast("Preset saved"); return; }
    bool ok = radio.begin(LORA_PRESETS[i].p); if (ok) radio.startReceive();
    board.radioChanged(); shell.toast(ok ? "Radio reconfigured" : "Radio did not accept the preset");
}
static void rebuild() { lv_obj_clean(shell.content()); buildNetwork(shell.content()); lvport.setRefresh(Refresh::Normal); }
static void goPage(NetPage p) { page = p; lv_obj_clean(shell.content()); buildNetwork(shell.content()); lvport.setRefresh(Refresh::Clean); }
static void menuBack(lv_event_t *) { goPage(PAGE_MENU); }
#define button uiButton
#define text uiText
#define toggleRow uiToggle


static void connectTo(const String &ssid, bool open) {
    if (open) { wifi.connect(ssid, ""); shell.toast("Connecting..."); rebuild(); return; }
    static String pendingSsid; pendingSsid = ssid;
    char t[80]; snprintf(t, sizeof t, "Password for %s", ssid.c_str());
    // pre-fill: the saved password for the saved network, the compiled seed only on a fresh device
    const KnownNet *k = wifi.findKnown(ssid);
    String initial = k ? k->pass : String();
    promptText(shell.content(), t, initial.c_str(), true, [](const String &pw) {
        if (pw.length()) { wifi.connect(pendingSsid, pw); shell.toast("Connecting..."); }
        rebuild();
    });
}
static void netClick(lv_event_t *e) {
    lv_obj_t *b = lv_event_get_target(e);
    String ssid = lv_list_get_btn_text(netList, b);
    bool open = (bool)lv_event_get_user_data(e);
    Shell::closePopup(); netList = nullptr;
    connectTo(ssid, open);
}
static lv_timer_t *scanTimer = nullptr;
static void scanPoll(lv_timer_t *t) {
    if (!wifi.scanDone()) return;
    lv_timer_del(t); scanTimer = nullptr;
    auto nets = wifi.scanResults();
    if (!netList || !lv_obj_is_valid(netList)) { netList = nullptr; return; }
    lv_obj_clean(netList);
    if (nets.empty()) lv_list_add_text(netList, "No networks found");
    for (auto &n : nets) {
        if (netList && lv_obj_get_child_cnt(netList) > 12) break;
        char buf[64]; snprintf(buf, sizeof buf, "%s  (%d dBm)%s", n.ssid.c_str(), n.rssi, n.open ? " open" : "");
        lv_obj_t *b = lv_list_add_btn(netList, n.open ? LV_SYMBOL_WIFI : LV_SYMBOL_WIFI, n.ssid.c_str());
        lv_obj_add_event_cb(b, netClick, LV_EVENT_CLICKED, (void *)(intptr_t)n.open);
        lv_obj_t *r = lv_label_create(b); lv_label_set_text_fmt(r, "%d dBm%s", n.rssi, n.open ? " open" : "");
    }
    lvport.setRefresh(Refresh::Normal);
}
static void scanCb(lv_event_t *) {
    lv_obj_t *body = Shell::popup("Networks in range", 760);
    netList = lv_list_create(body); lv_obj_set_size(netList, lv_pct(100), lv_pct(100));
    lv_list_add_text(netList, "Scanning...");
    wifi.startScan();
    if (!scanTimer) scanTimer = lv_timer_create(scanPoll, 500, nullptr);
}
static void autoCb(lv_event_t *e) { wifi.setAutoConnect(lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED)); }
static void apCb(lv_event_t *e) { if (lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED)) wifi.startSetupAp(); else wifi.stopSetupAp(); rebuild(); }
static void webCb(lv_event_t *e) { if (lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED)) web.start(); else web.stop(); rebuild(); }
static void webPassCb(lv_event_t *) {
    promptText(shell.content(), "New web password (8+ characters)", web.password().c_str(), false, [](const String &p) { if (p.length() >= 8) { web.setPassword(p); shell.toast("Password changed"); } rebuild(); });
}
static WebService::Options o;
static const char *scopeName(uint8_t s) { return s == 1 ? "Wi-Fi only" : s == 2 ? "Hotspot only" : "Wi-Fi and hotspot"; }
static String idleName(uint16_t m) { return m ? String(m) + " min idle" : String("never"); }
static String capName(uint16_t mb) { return mb ? String(mb) + " MB" : String("no limit"); }
static void webOptionsCb(lv_event_t *) {
    lv_obj_t *body = Shell::popup("Web server options", 820);
    o = web.options();
    char nb[96];
    snprintf(nb, sizeof nb, LV_SYMBOL_EDIT "  Name: %s  (%s.local)", o.name.c_str(), o.name.c_str());
    button(body, nb, [](lv_event_t *) {
        Shell::closePopup();
        promptText(shell.content(), "Device name (letters, digits, dash)", o.name.c_str(), false, [](const String &n) {
            String s; for (size_t i = 0; i < n.length() && s.length() < 24; i++) { char c = tolower(n[i]); if (isalnum(c) || c == '-') s += c; }
            if (s.length()) { o.name = s; web.setOptions(o); shell.toast("Name saved"); }
            rebuild();
        });
    });
    snprintf(nb, sizeof nb, LV_SYMBOL_EDIT "  Port: %u", o.port);
    button(body, nb, [](lv_event_t *) {
        Shell::closePopup();
        promptText(shell.content(), "Port (1-65535)", String(o.port).c_str(), false, [](const String &n) { int p = n.toInt(); if (p > 0 && p < 65536) { o.port = p; web.setOptions(o); shell.toast("Port saved"); } rebuild(); });
    });
    snprintf(nb, sizeof nb, LV_SYMBOL_WIFI "  Serve on: %s", scopeName(o.scope));
    button(body, nb, [](lv_event_t *e) { o.scope = (o.scope + 1) % 3; web.setOptions(o); char b[64]; snprintf(b, sizeof b, LV_SYMBOL_WIFI "  Serve on: %s", scopeName(o.scope)); lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), b); });
    snprintf(nb, sizeof nb, LV_SYMBOL_POWER "  Switch off: %s", idleName(o.idleOffMin).c_str());
    button(body, nb, [](lv_event_t *e) { static const uint16_t v[] = { 0, 5, 15, 60, 240 }; int i = 0; for (int k = 0; k < 5; k++) if (v[k] == o.idleOffMin) i = k; o.idleOffMin = v[(i + 1) % 5]; web.setOptions(o); char b[64]; snprintf(b, sizeof b, LV_SYMBOL_POWER "  Switch off: %s", idleName(o.idleOffMin).c_str()); lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), b); });
    lv_obj_t *l = lv_label_create(body); lv_label_set_text(l, "Shared folders");
    toggleRow(body, "Books (/books)", o.shareBooks, [](lv_event_t *e) { o.shareBooks = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); web.setOptions(o); });
    toggleRow(body, "Notes (/notes)", o.shareNotes, [](lv_event_t *e) { o.shareNotes = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); web.setOptions(o); });
    toggleRow(body, "Pictures (/pictures)", o.sharePictures, [](lv_event_t *e) { o.sharePictures = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); web.setOptions(o); });
    toggleRow(body, "Whole SD card", o.shareAll, [](lv_event_t *e) { o.shareAll = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); web.setOptions(o); });
    l = lv_label_create(body); lv_label_set_text(l, "Uploads");
    snprintf(nb, sizeof nb, LV_SYMBOL_DIRECTORY "  Drop box folder: %s", o.uploadDir.c_str());
    button(body, nb, [](lv_event_t *) {
        Shell::closePopup();
        promptText(shell.content(), "Folder for drop box uploads", o.uploadDir.c_str(), false, [](const String &n) { String s = n; s.trim(); if (s.startsWith("/") && s.indexOf("..") < 0) { o.uploadDir = s; web.setOptions(o); shell.toast("Folder saved"); } rebuild(); });
    });
    snprintf(nb, sizeof nb, LV_SYMBOL_UPLOAD "  Size cap: %s", capName(o.uploadCapMB).c_str());
    button(body, nb, [](lv_event_t *e) { static const uint16_t v[] = { 0, 10, 50, 200, 1000 }; int i = 0; for (int k = 0; k < 5; k++) if (v[k] == o.uploadCapMB) i = k; o.uploadCapMB = v[(i + 1) % 5]; web.setOptions(o); char b[64]; snprintf(b, sizeof b, LV_SYMBOL_UPLOAD "  Size cap: %s", capName(o.uploadCapMB).c_str()); lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), b); });
    toggleRow(body, "Drop box (public upload page)", o.dropBox, [](lv_event_t *e) { o.dropBox = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); web.setOptions(o); });
    l = lv_label_create(body); lv_label_set_text(l, "Access");
    toggleRow(body, "Read-only (no upload/delete)", o.readOnly, [](lv_event_t *e) { o.readOnly = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); web.setOptions(o); });
    toggleRow(body, "Allow firmware update", o.allowOta, [](lv_event_t *e) { o.allowOta = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); web.setOptions(o); });
    toggleRow(body, "Start with Wi-Fi", o.autoStart, [](lv_event_t *e) { o.autoStart = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); web.setOptions(o); });
    button(body, LV_SYMBOL_EDIT "  Change web password", [](lv_event_t *) { Shell::closePopup(); webPassCb(nullptr); });
}
static void accessLogCb(lv_event_t *) {
    lv_obj_t *body = Shell::popup("Access log", 800);
    auto &log = web.accessLog();
    if (log.empty()) { text(body, "No requests yet."); return; }
    lv_obj_t *l = lv_label_create(body); lv_obj_set_width(l, lv_pct(100)); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);
    String s;
    for (int i = (int)log.size() - 1; i >= 0 && i > (int)log.size() - 40; i--) {
        auto &e = log[i]; time_t tt = e.t; struct tm tm; localtime_r(&tt, &tm); char ts[16];
        if (e.t > 1600000000) strftime(ts, sizeof ts, "%H:%M", &tm); else snprintf(ts, sizeof ts, "+%lus", (unsigned long)e.t);
        s += String(ts) + "  " + e.ip + "  " + String(e.code) + "  " + e.what + "\n";
    }
    lv_label_set_text(l, s.c_str());
}

static void buildWifiPage(lv_obj_t *parent) {
    Shell::makeHeader(parent, "Wi-Fi", menuBack);
    lv_obj_t *col = uiColumn(parent);
    char b[160];
    if (wifi.connected()) snprintf(b, sizeof b, LV_SYMBOL_WIFI "  Connected to %s\n%s   %d dBm%s", wifi.ssid().c_str(), wifi.ip().c_str(), wifi.rssi(), wifi.timeSynced() ? "   clock synced" : "");
    else if (!wifi.known().empty()) strcpy(b, "Not connected");
    else strcpy(b, "No Wi-Fi configured");
    lv_obj_t *statusLbl = text(col, b);
    if (wifi.connecting()) {
        lv_label_set_text_fmt(statusLbl, "Connecting to %s ...", wifi.ssid().c_str());
        lv_timer_create([](lv_timer_t *tm) {
            lv_obj_t *l = (lv_obj_t *)tm->user_data;
            if (!lv_obj_is_valid(l)) { lv_timer_del(tm); return; }
            if (wifi.connected()) { lv_timer_del(tm); shell.toast("Connected"); rebuild(); }
            else if (!wifi.connecting()) { lv_timer_del(tm); lv_label_set_text_fmt(l, "Could not connect to %s:\n%s", wifi.ssid().c_str(), wifi.lastError().c_str()); }
        }, 1000, statusLbl);
    } else if (wifi.lastError().length() && !wifi.connected()) {
        lv_label_set_text_fmt(statusLbl, "Could not connect to %s:\n%s", wifi.ssid().c_str(), wifi.lastError().c_str());
    }
    toggleRow(col, "Connect automatically", wifi.autoConnect(), autoCb);
    if (!wifi.known().empty()) {
        char kb[48]; snprintf(kb, sizeof kb, LV_SYMBOL_LIST "  Known networks (%d)", (int)wifi.known().size());
        button(col, kb, [](lv_event_t *) {
            lv_obj_t *body = Shell::popup("Known networks", 720);
            lv_obj_t *hint = lv_label_create(body); lv_label_set_text(hint, "Tap to connect, hold to forget"); lv_obj_set_style_text_font(hint, &lv_font_montserrat_16, 0);
            lv_obj_t *kl = lv_list_create(body); lv_obj_set_size(kl, lv_pct(100), lv_pct(90));
            for (auto &k : wifi.known()) {
                lv_obj_t *it = lv_list_add_btn(kl, k.ssid == wifi.ssid() && wifi.connected() ? LV_SYMBOL_OK : LV_SYMBOL_WIFI, k.ssid.c_str());
                lv_obj_add_event_cb(it, [](lv_event_t *e) { const char *s = lv_list_get_btn_text((lv_obj_t *)lv_obj_get_parent(lv_event_get_target(e)), lv_event_get_target(e)); const KnownNet *k = wifi.findKnown(s); Shell::closePopup(); if (k) { wifi.connect(k->ssid, k->pass, false); shell.toast("Connecting..."); rebuild(); } }, LV_EVENT_SHORT_CLICKED, nullptr);
                lv_obj_add_event_cb(it, [](lv_event_t *e) { const char *s = lv_list_get_btn_text((lv_obj_t *)lv_obj_get_parent(lv_event_get_target(e)), lv_event_get_target(e)); wifi.forget(s); Shell::closePopup(); shell.toast("Network forgotten"); rebuild(); }, LV_EVENT_LONG_PRESSED, nullptr);
            }
        });
    }
    netList = nullptr;
    button(col, LV_SYMBOL_REFRESH "  Scan for networks", scanCb);
    toggleRow(col, "Setup hotspot (for phone)", wifi.apActive(), apCb);
    if (wifi.apActive()) { snprintf(b, sizeof b, "Join hotspot %s\npassword %s\nthen open http://%s/", wifi.apSsid().c_str(), wifi.apPassword().c_str(), WiFi.softAPIP().toString().c_str()); text(col, b); }
}

static void buildBtPage(lv_obj_t *parent) {
    Shell::makeHeader(parent, "Bluetooth", menuBack);
    lv_obj_t *col = uiColumn(parent);
    text(col, bleKb.status().c_str());
    button(col, LV_SYMBOL_KEYBOARD "  Pair a Bluetooth keyboard", [](lv_event_t *) { showBleKeyboardPopup(); });
    if (!bleKb.savedAddr().isEmpty()) button(col, LV_SYMBOL_TRASH "  Forget keyboard", [](lv_event_t *) { bleKb.forget(); shell.toast("Keyboard forgotten"); rebuild(); });
    text(col, "Bluetooth is used for keyboards. Mesh messaging is built into this device, so no phone app is needed.");
}

static void buildLoraPage(lv_obj_t *parent) {
    Shell::makeHeader(parent, "LoRa", menuBack);
    lv_obj_t *col = uiColumn(parent);
    char b[160];
    const LoRaParams &p = radio.params();
    snprintf(b, sizeof b, LV_SYMBOL_SHUFFLE "  SX1262 %s\n%.3f MHz   SF%u   BW %.0f kHz   CR 4/%u\n%d dBm   received %u   sent %u", board.status().lora ? "ready" : board.loraOn() ? "not found" : "off", p.freqMHz, p.sf, p.bwKHz, p.cr, p.powerDbm, radio.rxCount(), radio.txCount());
    text(col, b);
    toggleRow(col, "LoRa radio (mesh)", board.loraOn(), [](lv_event_t *e) {
        McSettings s = meshcore.settings(); s.enabled = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); meshcore.saveSettings(s);
        board.setLoRa(s.enabled); rebuild();
    });
    lv_obj_t *l = lv_label_create(col); lv_label_set_text(l, "Region preset");
    lv_obj_t *dd = lv_dropdown_create(col); { String opts; for (uint8_t i = 0; i < LORA_PRESET_COUNT; i++) { if (i) opts += "\n"; opts += LORA_PRESETS[i].name; } lv_dropdown_set_options(dd, opts.c_str()); }
    lv_dropdown_set_selected(dd, loraPresetIndex());
    lv_obj_set_width(dd, lv_pct(100));
    lv_obj_add_event_cb(dd, [](lv_event_t *e) { applyLoraPreset(lv_dropdown_get_selected(lv_event_get_target(e))); rebuild(); }, LV_EVENT_VALUE_CHANGED, nullptr);
    text(col, "Pick the MeshCore preset used by your local mesh. The radio hears one preset at a time. Check local regulations before changing the band.");
}

static void buildWebPage(lv_obj_t *parent) {
    Shell::makeHeader(parent, "Web server", menuBack);
    lv_obj_t *col = uiColumn(parent);
    char b[200];
    toggleRow(col, "Web access", web.running(), webCb);
    if (web.running()) { snprintf(b, sizeof b, "Open %s  or  http://%s.local%s/\nuser adrn, password %s", web.url().c_str(), web.options().name.c_str(), web.options().port == 80 ? "" : (":" + String(web.options().port)).c_str(), web.password().c_str()); text(col, b); }
    else text(col, "Off. Turn it on to reach files, share links, the drop box, logs and settings from a browser.");
    snprintf(b, sizeof b, "Serving on %s, switches off %s", scopeName(web.options().scope), idleName(web.options().idleOffMin).c_str());
    text(col, b);
    button(col, LV_SYMBOL_SETTINGS "  Web server options", webOptionsCb);
    button(col, LV_SYMBOL_LIST "  Access log", accessLogCb);
    button(col, LV_SYMBOL_EDIT "  Change web password", webPassCb);
}

static lv_obj_t *buildNetwork(lv_obj_t *parent) {
    if (page == PAGE_WIFI) { buildWifiPage(parent); return nullptr; }
    if (page == PAGE_BT) { buildBtPage(parent); return nullptr; }
    if (page == PAGE_LORA) { buildLoraPage(parent); return nullptr; }
    if (page == PAGE_WEB) { buildWebPage(parent); return nullptr; }
    Shell::makeHeader(parent, "Network");
    lv_obj_t *col = uiColumn(parent);
    char b[120];
    snprintf(b, sizeof b, LV_SYMBOL_WIFI "  Wi-Fi:  %s", wifi.connected() ? wifi.ssid().c_str() : wifi.apActive() ? "hotspot on" : "off");
    button(col, b, [](lv_event_t *) { goPage(PAGE_WIFI); });
    snprintf(b, sizeof b, LV_SYMBOL_BLUETOOTH "  Bluetooth:  %s", bleKb.connected() ? "keyboard connected" : bleKb.savedAddr().isEmpty() ? "no keyboard" : "keyboard paired");
    button(col, b, [](lv_event_t *) { goPage(PAGE_BT); });
    if (board.loraOn()) snprintf(b, sizeof b, LV_SYMBOL_SHUFFLE "  LoRa:  %.3f MHz", radio.params().freqMHz); else snprintf(b, sizeof b, LV_SYMBOL_SHUFFLE "  LoRa:  off");
    button(col, b, [](lv_event_t *) { goPage(PAGE_LORA); });
    snprintf(b, sizeof b, LV_SYMBOL_UPLOAD "  Web server:  %s", web.running() ? "on" : "off");
    button(col, b, [](lv_event_t *) { goPage(PAGE_WEB); });
    toggleRow(col, gps.enabled() ? (board.status().gps ? LV_SYMBOL_GPS "  GPS (on)" : LV_SYMBOL_GPS "  GPS (not found)") : LV_SYMBOL_GPS "  GPS (off)", gps.enabled(), [](lv_event_t *e) {
        bool on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
        if (on) { shell.toast("Starting GPS...", 1500); lvport.flushNow(false); }
        board.setGps(on); rebuild();
    });
    return col;
}

void registerNetworkApp() { shell.registerApp({ "Network", LV_SYMBOL_WIFI, [](lv_obj_t *p) { page = PAGE_MENU; return buildNetwork(p); } }); }
}
