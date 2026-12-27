// Share app: share links with QR codes, quick text share, drop box status.
#include "Apps.h"
#include "../ui/Shell.h"
#include "../ui/LvglPort.h"
#include "../net/WifiManager.h"
#include "../net/WebService.h"
#include <SD.h>

namespace adrn {
static lv_obj_t *buildShare(lv_obj_t *parent);
static void rebuild() { lv_obj_clean(shell.content()); buildShare(shell.content()); lvport.setRefresh(Refresh::Clean); }
static String shortPath(const String &p) { return p.length() > 34 ? "..." + p.substring(p.length() - 31) : p; }

static void showQr(const String &token) {
    const ShareLink *l = nullptr; for (auto &s : web.shares()) if (s.token == token) l = &s;
    if (!l) return;
    String url = web.shareUrl(token);
    lv_obj_t *body = Shell::popup("Share link", 760);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN); lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER); lv_obj_set_style_pad_row(body, 12, 0);
    if (url.isEmpty()) { uiText(body, "The web server is not reachable: turn on Wi-Fi or the hotspot and the web server first."); return; }
    lv_obj_t *qr = lv_qrcode_create(body, 360, lv_color_black(), lv_color_white());
    lv_qrcode_update(qr, url.c_str(), url.length());
    lv_obj_t *t = lv_label_create(body); lv_label_set_text(t, url.c_str()); lv_obj_set_width(t, lv_pct(100)); lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    char b[120]; time_t tt = l->expires; struct tm tm; localtime_r(&tt, &tm); char ts[24]; strftime(ts, sizeof ts, "%Y-%m-%d %H:%M", &tm);
    snprintf(b, sizeof b, "%s\nexpires %s", shortPath(l->path).c_str(), l->expires ? ts : "never (until revoked)");
    lv_obj_t *i = uiText(body, b); lv_obj_set_style_text_font(i, &lv_font_montserrat_18, 0); lv_obj_set_style_text_align(i, LV_TEXT_ALIGN_CENTER, 0);
    uiText(body, web.running() ? "Scan with a phone on the same network." : "Web server is off: turn it on in Network > Web server before sharing.");
}

static String pickPath; 
static void chooseExpiry() {
    lv_obj_t *body = Shell::popup("Link valid for", 520);
    uiText(body, shortPath(pickPath).c_str());
    static const struct { const char *name; uint32_t h; } opts[] = { { "1 hour", 1 }, { "1 day", 24 }, { "1 week", 168 }, { "Until revoked", 0 } };
    for (auto &o : opts) uiButton(body, o.name, [](lv_event_t *e) { uint32_t h = (uint32_t)(intptr_t)lv_event_get_user_data(e); Shell::closePopup(); String tok = web.addShare(pickPath, h); rebuild(); showQr(tok); }, (void *)(intptr_t)o.h);
}
static void browse(const String &dir) {
    lv_obj_t *body = Shell::popup(dir == "/" ? "Pick a file or folder" : dir.c_str(), 800);
    File d = SD.open(dir); if (!d) { uiText(body, "SD card not available"); return; }
    if (dir != "/") { String up = dir.substring(0, dir.lastIndexOf('/')); if (up.isEmpty()) up = "/"; pickPath = dir;
        uiButton(body, LV_SYMBOL_OK "  Share this folder", [](lv_event_t *) { Shell::closePopup(); chooseExpiry(); });
    }
    lv_obj_t *list = lv_list_create(body); lv_obj_set_size(list, lv_pct(100), dir == "/" ? lv_pct(100) : lv_pct(88));
    int n = 0;
    for (File f = d.openNextFile(); f && n < 60; f = d.openNextFile()) {
        String name = f.name(); int s = name.lastIndexOf('/'); if (s >= 0) name = name.substring(s + 1);
        if (name == "System Volume Information" || name.startsWith(".")) { f.close(); continue; }
        String full = (dir == "/" ? "" : dir) + "/" + name;
        if (dir == "/" && !web.pathAllowed(full)) { f.close(); continue; }
        lv_obj_t *b = lv_list_add_btn(list, f.isDirectory() ? LV_SYMBOL_DIRECTORY : LV_SYMBOL_FILE, name.c_str());
        lv_obj_set_user_data(b, strdup(full.c_str()));
        lv_obj_add_event_cb(b, [](lv_event_t *e) { free(lv_obj_get_user_data(lv_event_get_target(e))); }, LV_EVENT_DELETE, nullptr);
        lv_obj_add_event_cb(b, [](lv_event_t *e) {
            String p = (const char *)lv_obj_get_user_data(lv_event_get_target(e)); bool dirp = (bool)lv_event_get_user_data(e);
            Shell::closePopup();
            if (dirp) browse(p); else { pickPath = p; chooseExpiry(); }
        }, LV_EVENT_CLICKED, (void *)(intptr_t)f.isDirectory());
        f.close(); n++;
    }
    d.close();
    if (!n) lv_list_add_text(list, "Empty");
}

static void sendTextCb(lv_event_t *) {
    promptText(shell.content(), "Text to show in the browser", web.sharedText().c_str(), false, [](const String &t) { if (t.length()) { web.setSharedText(t); shell.toast("Saved. Open the Text section in the browser."); } rebuild(); });
}

static lv_obj_t *buildShare(lv_obj_t *parent) {
    Shell::makeHeader(parent, "Share");
    lv_obj_t *col = uiColumn(parent);
    char b[160];
    if (!web.running()) {
        uiText(col, LV_SYMBOL_WARNING "  Web server is off. Links and the drop box only work while it runs.");
        uiButton(col, LV_SYMBOL_POWER "  Turn web server on", [](lv_event_t *) { web.start(); rebuild(); });
    } else {
        snprintf(b, sizeof b, LV_SYMBOL_OK "  Web server on at %s", web.url().c_str()); uiText(col, b);
    }
    uiButton(col, LV_SYMBOL_PLUS "  Share a file or folder", [](lv_event_t *) { browse("/"); });
    lv_obj_t *l = lv_label_create(col); lv_label_set_text_fmt(l, "Share links (%d)   tap for QR, hold to revoke", (int)web.shares().size());
    lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    for (auto &s : web.shares()) {
        time_t tt = s.expires; struct tm tm; localtime_r(&tt, &tm); char ts[24]; strftime(ts, sizeof ts, "%d %b %H:%M", &tm);
        snprintf(b, sizeof b, LV_SYMBOL_IMAGE "  %s\n      %s", shortPath(s.path).c_str(), s.expires ? (String("until ") + ts).c_str() : "until revoked");
        lv_obj_t *bt = uiButton(col, b, [](lv_event_t *e) { showQr((const char *)lv_obj_get_user_data(lv_event_get_target(e))); });
        lv_obj_set_height(bt, 80); lv_obj_set_style_text_align(lv_obj_get_child(bt, 0), LV_TEXT_ALIGN_LEFT, 0); lv_obj_align(lv_obj_get_child(bt, 0), LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_set_user_data(bt, strdup(s.token.c_str()));
        lv_obj_add_event_cb(bt, [](lv_event_t *e) { free(lv_obj_get_user_data(lv_event_get_target(e))); }, LV_EVENT_DELETE, nullptr);
        lv_obj_add_event_cb(bt, [](lv_event_t *e) { lv_indev_wait_release(lv_indev_get_act()); web.removeShare((const char *)lv_obj_get_user_data(lv_event_get_target(e))); shell.toast("Link revoked"); rebuild(); }, LV_EVENT_LONG_PRESSED, nullptr);
    }
    l = lv_label_create(col); lv_label_set_text(l, "Text share"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    String t = web.sharedText();
    if (t.length()) { if (t.length() > 300) t = t.substring(0, 300) + "..."; lv_obj_t *tb = uiText(col, t.c_str()); lv_obj_set_style_text_font(tb, &lv_font_montserrat_18, 0); }
    else uiText(col, "Nothing shared yet. Text saved in the browser shows up here.");
    uiButton(col, LV_SYMBOL_EDIT "  Write text for the browser", sendTextCb);
    if (t.length()) uiButton(col, LV_SYMBOL_TRASH "  Clear text", [](lv_event_t *) { web.setSharedText(""); rebuild(); });
    l = lv_label_create(col); lv_label_set_text(l, "Drop box"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    if (web.options().dropBox) snprintf(b, sizeof b, "On: anyone on the network can send files to %s/drop via %sdrop", web.options().uploadDir.c_str(), web.url().c_str());
    else strcpy(b, "Off. Enable it in Network > Web server > options.");
    uiText(col, b);
    return col;
}
void registerShareApp() { shell.registerApp({ "Share", LV_SYMBOL_UPLOAD, buildShare }); }
}
