#include "QuickPanel.h"
#include "../hal/Log.h"
#include "Shell.h"
#include "LvglPort.h"
#include "../hal/Board.h"
#include "../net/WifiManager.h"
#include "../net/WebService.h"

namespace adrn {
QuickPanel quickPanel;

void QuickPanel::attach(lv_obj_t *screen) { lv_obj_add_event_cb(screen, gestureCb, LV_EVENT_GESTURE, this); }

void QuickPanel::gestureCb(lv_event_t *e) {
    QuickPanel *self = (QuickPanel *)lv_event_get_user_data(e);
    lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_get_act());
    lv_point_t p; lv_indev_get_point(lv_indev_get_act(), &p);
    Log.printf("[qp] gesture dir %d at %d,%d\n", (int)dir, p.x, p.y);
    if (dir == LV_DIR_BOTTOM && !self->isOpen() && p.y < 260) self->open();   // started near the top
    else if (dir == LV_DIR_TOP && self->isOpen()) self->close();
}

static lv_obj_t *tile(lv_obj_t *parent, const char *sym, const char *name, bool on, lv_event_cb_t cb) {
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_size(b, (shell.frameWidth() - 28 - 3 * 10) / 4 - 2, 72);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_bg_color(b, on ? lv_color_black() : lv_color_white(), 0);
    lv_obj_set_style_text_color(b, on ? lv_color_white() : lv_color_black(), 0);
    lv_obj_set_style_bg_color(b, on ? lv_color_black() : lv_color_white(), LV_STATE_PRESSED);
    lv_obj_set_style_text_color(b, on ? lv_color_white() : lv_color_black(), LV_STATE_PRESSED);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *i = lv_label_create(b); lv_label_set_text(i, sym); lv_obj_set_style_text_font(i, &lv_font_montserrat_20, 0); lv_obj_align(i, LV_ALIGN_TOP_MID, 0, 10);
    lv_obj_t *n = lv_label_create(b); lv_label_set_text(n, name); lv_obj_set_style_text_font(n, &lv_font_montserrat_16, 0); lv_obj_align(n, LV_ALIGN_BOTTOM_MID, 0, -8);
    return b;
}

static void reopen() { quickPanel.close(); quickPanel.open(); }

void QuickPanel::open() {
    if (panel_) return;
    int W = shell.frameWidth();
    const int rows = 2, tileH = 72, gap = 10;
    const int H = 14 + 36 + rows * tileH + (rows - 1) * gap + 14 + 46 + 30 + 14;   // header, tiles, slider, footer
    panel_ = lv_obj_create(lv_layer_top());
    lv_obj_set_size(panel_, W, H);
    lv_obj_align(panel_, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_radius(panel_, 0, 0);
    lv_obj_set_style_border_side(panel_, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(panel_, 3, 0);
    lv_obj_set_style_pad_all(panel_, 14, 0);
    lv_obj_clear_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);

    BatteryInfo b = power.last();
    char s[96];
    time_t now = time(nullptr); struct tm t; localtime_r(&now, &t);
    snprintf(s, sizeof s, "%02d:%02d    %s %u%%  %u mV%s", t.tm_hour, t.tm_min, LV_SYMBOL_BATTERY_FULL, b.soc, b.mv, b.usb ? "  USB" : "");
    lv_obj_t *hdr = lv_label_create(panel_); lv_label_set_text(hdr, s); lv_obj_set_style_text_font(hdr, &lv_font_montserrat_18, 0); lv_obj_align(hdr, LV_ALIGN_TOP_LEFT, 0, 4);
    lv_obj_t *x = lv_btn_create(panel_); lv_obj_set_size(x, 44, 32); lv_obj_align(x, LV_ALIGN_TOP_RIGHT, 0, -4);
    lv_obj_set_style_border_width(x, 0, 0); lv_obj_set_style_pad_all(x, 0, 0); lv_obj_set_style_bg_color(x, lv_color_white(), 0); lv_obj_set_style_text_color(x, lv_color_black(), 0);
    lv_obj_set_style_bg_color(x, lv_color_white(), LV_STATE_PRESSED); lv_obj_set_style_text_color(x, lv_color_black(), LV_STATE_PRESSED);
    lv_obj_add_event_cb(x, [](lv_event_t *) { quickPanel.close(); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *xl = lv_label_create(x); lv_label_set_text(xl, LV_SYMBOL_CLOSE); lv_obj_set_style_text_font(xl, &lv_font_montserrat_20, 0); lv_obj_center(xl);

    lv_obj_t *grid = lv_obj_create(panel_); lv_obj_remove_style_all(grid);
    lv_obj_set_size(grid, lv_pct(100), rows * tileH + (rows - 1) * gap); lv_obj_set_pos(grid, 0, 36);
    lv_obj_clear_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP); lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(grid, gap, 0);
    tile(grid, LV_SYMBOL_WIFI, wifi.connected() ? "Wi-Fi on" : "Wi-Fi off", wifi.connected(),
         [](lv_event_t *) { if (wifi.connected()) wifi.setAutoConnect(false); else wifi.setAutoConnect(true); reopen(); });
    tile(grid, LV_SYMBOL_UPLOAD, "Web", web.running(), [](lv_event_t *) { if (web.running()) web.stop(); else web.start(); reopen(); });
    tile(grid, LV_SYMBOL_CALL, "Hotspot", wifi.apActive(), [](lv_event_t *) { if (wifi.apActive()) wifi.stopSetupAp(); else wifi.startSetupAp(); reopen(); });
    tile(grid, LV_SYMBOL_REFRESH, "Clean", false, [](lv_event_t *) { quickPanel.close(); lvport.requestFullClean(); });
    tile(grid, LV_SYMBOL_EYE_OPEN, display.policy() == Refresh::Fast ? "Fast mode" : "Quality", display.policy() == Refresh::Fast,
         [](lv_event_t *) { display.setPolicy(display.policy() == Refresh::Fast ? Refresh::Normal : Refresh::Fast); reopen(); });
    tile(grid, LV_SYMBOL_IMAGE, frontlight.level() ? "Light on" : "Light off", frontlight.level() > 0,
         [](lv_event_t *) { frontlight.toggle(); reopen(); });
    tile(grid, LV_SYMBOL_LOOP, display.landscape() ? "Portrait" : "Landscape", false,
         [](lv_event_t *) { Display::setLandscape(!display.landscape()); shell.toast(display.landscape() ? "Switching to portrait" : "Switching to landscape"); lv_timer_handler(); delay(800); ESP.restart(); });
    tile(grid, LV_SYMBOL_POWER, "Sleep", false, [](lv_event_t *) { shell.toast("Sleeping. BOOT or touch wakes."); lv_timer_handler(); delay(1200); sleeper.deep(0, true); });

    const int sy = 36 + rows * tileH + (rows - 1) * gap + 14;
    snprintf(s, sizeof s, LV_SYMBOL_IMAGE "  Frontlight %u%%", frontlight.level());
    lv_obj_t *ll = lv_label_create(panel_); lv_label_set_text(ll, s); lv_obj_set_style_text_font(ll, &lv_font_montserrat_16, 0); lv_obj_set_pos(ll, 0, sy);
    lv_obj_t *sl = lv_slider_create(panel_); lv_obj_set_width(sl, W - 60); lv_obj_set_pos(sl, 12, sy + 28);
    lv_slider_set_range(sl, 0, 100); lv_slider_set_value(sl, frontlight.level(), LV_ANIM_OFF);
    lv_obj_add_event_cb(sl, [](lv_event_t *e) { frontlight.set(lv_slider_get_value(lv_event_get_target(e))); }, LV_EVENT_VALUE_CHANGED, nullptr);

    if (web.running() || wifi.apActive()) {
        char u[120];
        snprintf(u, sizeof u, "%s%s%s", web.running() ? (web.url() + "  pw " + web.password()).c_str() : "", (web.running() && wifi.apActive()) ? "   " : "", wifi.apActive() ? (wifi.apSsid() + " / " + wifi.apPassword()).c_str() : "");
        lv_obj_t *info = lv_label_create(panel_); lv_label_set_text(info, u); lv_obj_set_style_text_font(info, &lv_font_montserrat_16, 0); lv_obj_align(info, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    } else {
        lv_obj_t *hint = lv_label_create(panel_); lv_label_set_text(hint, "Swipe up or tap outside to close"); lv_obj_set_style_text_font(hint, &lv_font_montserrat_16, 0); lv_obj_set_style_text_color(hint, lv_color_make(90, 90, 90), 0); lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
    // tapping the dimmed area below the panel closes it
    lv_obj_add_flag(lv_layer_top(), LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(lv_layer_top(), [](lv_event_t *e) { if (lv_event_get_target(e) == lv_layer_top()) quickPanel.close(); }, LV_EVENT_CLICKED, nullptr);
    lvport.setRefresh(Refresh::Normal);
}

void QuickPanel::close() {
    if (!panel_) return;
    lv_obj_del(panel_); panel_ = nullptr;
    lv_obj_clear_flag(lv_layer_top(), LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_event_cb(lv_layer_top(), nullptr);
    lvport.setRefresh(Refresh::Normal);
}
}
