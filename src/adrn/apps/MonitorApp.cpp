// Monitor app: list of service checks with state, latency and history; add/run/delete on the device.
#include "Apps.h"
#include "../ui/Shell.h"
#include "../ui/LvglPort.h"
#include "../net/Monitor.h"

namespace adrn {
static lv_obj_t *buildMonitor(lv_obj_t *parent);
static void rebuild() { lv_obj_clean(shell.content()); buildMonitor(shell.content()); lvport.setRefresh(Refresh::Clean); }
static const char *typeName(char t) { return t == 'p' ? "ping" : t == 't' ? "TCP" : "HTTP"; }
static String since(uint32_t t) { if (!t) return "-"; uint32_t s = (millis() - t) / 1000; if (s < 60) return String(s) + " s"; if (s < 3600) return String(s / 60) + " min"; return String(s / 3600) + " h " + String((s / 60) % 60) + " min"; }

static void detail(size_t i) {
    auto cs = monitor.checks(); if (i >= cs.size()) return; Check c = cs[i];
    lv_obj_t *body = Shell::popup(c.name.c_str(), 760);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(body, 10, 0);
    char b[260];
    snprintf(b, sizeof b, "%s  %s\nevery %u min%s", typeName(c.type), c.target.c_str(), c.intervalMin, c.insecure ? "   (TLS not verified)" : ""); lv_obj_t *t = uiText(body, b); lv_obj_set_style_text_font(t, &lv_font_montserrat_18, 0);
    if (!c.known) strcpy(b, "Not checked yet");
    else if (c.up) snprintf(b, sizeof b, LV_SYMBOL_OK "  UP   %d ms\nup for %s, checked %s ago", c.latencyMs, since(c.lastChange).c_str(), since(c.lastRun).c_str());
    else snprintf(b, sizeof b, LV_SYMBOL_WARNING "  DOWN  %s\ndown for %s, checked %s ago", c.error.c_str(), since(c.lastChange).c_str(), since(c.lastRun).c_str());
    uiText(body, b);
    uint32_t total = c.okCount + c.failCount;
    snprintf(b, sizeof b, "Uptime %.1f%% over %lu check(s)", total ? c.okCount * 100.0 / total : 0.0, (unsigned long)total); uiText(body, b);
    lv_obj_t *row = lv_obj_create(body); lv_obj_remove_style_all(row); lv_obj_set_size(row, lv_pct(100), 28); lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW); lv_obj_set_style_pad_gap(row, 3, 0);
    int n = total < 24 ? total : 24;
    for (int k = n - 1; k >= 0; k--) { lv_obj_t *sq = lv_obj_create(row); lv_obj_remove_style_all(sq); lv_obj_set_size(sq, 16, 24); lv_obj_set_style_bg_opa(sq, LV_OPA_COVER, 0); lv_obj_set_style_border_width(sq, 1, 0); lv_obj_set_style_border_color(sq, lv_color_black(), 0); lv_obj_set_style_bg_color(sq, (c.history >> k) & 1 ? lv_color_white() : lv_color_black(), 0); }
    if (n) uiText(body, "Recent results, newest on the right (black = down)");
    uiButton(body, LV_SYMBOL_REFRESH "  Check now", [](lv_event_t *e) { monitor.runNow((size_t)(intptr_t)lv_event_get_user_data(e)); Shell::closePopup(); shell.toast("Checking..."); }, (void *)(intptr_t)i);
    uiButton(body, LV_SYMBOL_TRASH "  Delete this check", [](lv_event_t *e) { monitor.remove((size_t)(intptr_t)lv_event_get_user_data(e)); Shell::closePopup(); rebuild(); }, (void *)(intptr_t)i);
}
static Check newCheck;
static void addStep(int step) {
    if (step == 0) { newCheck = Check(); lv_obj_t *body = Shell::popup("What to check", 560);
        uiButton(body, LV_SYMBOL_UPLOAD "  Web page (HTTP/HTTPS)", [](lv_event_t *) { newCheck.type = 'h'; Shell::closePopup(); addStep(1); });
        uiButton(body, LV_SYMBOL_USB "  TCP port (host:port)", [](lv_event_t *) { newCheck.type = 't'; Shell::closePopup(); addStep(1); });
        uiButton(body, LV_SYMBOL_WIFI "  Ping (host)", [](lv_event_t *) { newCheck.type = 'p'; Shell::closePopup(); addStep(1); });
        uiText(body, "Tip: adding checks is easier in the browser, Network > Web server, section Monitor."); return; }
    if (step == 1) { promptText(shell.content(), newCheck.type == 'h' ? "URL (https://...)" : newCheck.type == 't' ? "Host and port (e.g. 10.1.1.5:22)" : "Host name or IP", newCheck.type == 'h' ? "https://" : "", false, [](const String &v) { String s = v; s.trim(); if (s.isEmpty() || s == "https://") { rebuild(); return; } newCheck.target = s; addStep(2); }); return; }
    if (step == 2) { String def = newCheck.target; def.replace("https://", ""); def.replace("http://", ""); int sl = def.indexOf('/'); if (sl > 0) def = def.substring(0, sl); promptText(shell.content(), "Name", def.c_str(), false, [](const String &v) { newCheck.name = v.length() ? v : newCheck.target; newCheck.intervalMin = 5; monitor.add(newCheck); shell.toast("Check added, running it now"); rebuild(); }); return; }
}

static lv_obj_t *buildMonitor(lv_obj_t *parent) {
    Shell::makeHeader(parent, "Monitor");
    lv_obj_t *col = uiColumn(parent); lv_obj_set_style_pad_row(col, 8, 0);
    auto cs = monitor.checks();
    char b[200];
    int up = 0, down = 0, unknown = 0; for (auto &c : cs) { if (!c.known) unknown++; else if (c.up) up++; else down++; }
    if (cs.empty()) uiText(col, "No checks yet. Add web pages, TCP ports or hosts to watch; ADRN checks them on a schedule and warns you when one goes down.");
    else { snprintf(b, sizeof b, "%d up, %d down%s", up, down, unknown ? (", " + String(unknown) + " pending").c_str() : ""); lv_obj_t *t = uiText(col, b); lv_obj_set_style_text_font(t, &lv_font_montserrat_28, 0); }
    for (size_t i = 0; i < cs.size(); i++) {
        auto &c = cs[i];
        const char *icon = !c.known ? LV_SYMBOL_REFRESH : c.up ? LV_SYMBOL_OK : LV_SYMBOL_WARNING;
        if (!c.known) snprintf(b, sizeof b, "%s  %s\n      %s, waiting for first check", icon, c.name.c_str(), typeName(c.type));
        else if (c.up) snprintf(b, sizeof b, "%s  %s\n      up, %d ms, for %s", icon, c.name.c_str(), c.latencyMs, since(c.lastChange).c_str());
        else snprintf(b, sizeof b, "%s  %s\n      DOWN for %s: %s", icon, c.name.c_str(), since(c.lastChange).c_str(), c.error.c_str());
        lv_obj_t *bt = uiButton(col, b, [](lv_event_t *e) { detail((size_t)(intptr_t)lv_event_get_user_data(e)); }, (void *)(intptr_t)i);
        lv_obj_set_height(bt, 84); lv_obj_t *l = lv_obj_get_child(bt, 0); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_LEFT, 0); lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0); lv_obj_set_width(l, lv_pct(100)); lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        if (c.known && !c.up) { lv_obj_set_style_bg_color(bt, lv_color_black(), 0); lv_obj_set_style_text_color(bt, lv_color_white(), 0); }
    }
    uiButton(col, LV_SYMBOL_PLUS "  Add a check", [](lv_event_t *) { addStep(0); });
    if (!cs.empty()) uiButton(col, LV_SYMBOL_REFRESH "  Check everything now", [](lv_event_t *) { monitor.runNow(SIZE_MAX); shell.toast("Running all checks..."); });
    return col;
}
void registerMonitorApp() { shell.registerApp({ "Monitor", LV_SYMBOL_EYE_OPEN, buildMonitor }); }
}
