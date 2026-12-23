#include "Calibrate.h"
#include "../hal/Display.h"
#include "LvglPort.h"
#include <Preferences.h>

namespace adrn {
Calibrate calibrate;
static const char *NS = "adrn";

Insets Calibrate::load() {
    Preferences p; Insets i;
    if (p.begin(NS, true)) {
        i.valid = p.getBool("cal_ok", false);
        i.top = p.getInt("cal_t", 0); i.bottom = p.getInt("cal_b", 0); i.left = p.getInt("cal_l", 0); i.right = p.getInt("cal_r", 0);
        p.end();
    }
    return i;
}
void Calibrate::save(const Insets &i) {
    Preferences p; if (!p.begin(NS, false)) return;
    p.putBool("cal_ok", true); p.putInt("cal_t", i.top); p.putInt("cal_b", i.bottom); p.putInt("cal_l", i.left); p.putInt("cal_r", i.right);
    p.end();
}
void Calibrate::clear() { Preferences p; if (p.begin(NS, false)) { p.putBool("cal_ok", false); p.end(); } }

void Calibrate::drawCross(int x, int y, int size, bool filled) {
    lv_obj_t *h = lv_obj_create(scr_); lv_obj_remove_style_all(h);
    lv_obj_set_style_bg_color(h, lv_color_black(), 0); lv_obj_set_style_bg_opa(h, LV_OPA_COVER, 0);
    lv_obj_set_size(h, size, filled ? 6 : 3); lv_obj_set_pos(h, x - size / 2, y - (filled ? 3 : 1));
    lv_obj_t *v = lv_obj_create(scr_); lv_obj_remove_style_all(v);
    lv_obj_set_style_bg_color(v, lv_color_black(), 0); lv_obj_set_style_bg_opa(v, LV_OPA_COVER, 0);
    lv_obj_set_size(v, filled ? 6 : 3, size); lv_obj_set_pos(v, x - (filled ? 3 : 1), y - size / 2);
}

void Calibrate::start(std::function<void(const Insets &)> done) {
    done_ = done; step_ = 0;
    int W = lv_disp_get_hor_res(NULL), H = lv_disp_get_ver_res(NULL);
    scr_ = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr_, lv_color_white(), 0);
    lv_obj_clear_flag(scr_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(scr_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(scr_, pressCb, LV_EVENT_PRESSED, this);
    // reference crosses at the panel's electrical corners
    drawCross(40, 40, 60, false); drawCross(W - 40, 40, 60, false); drawCross(40, H - 40, 60, false); drawCross(W - 40, H - 40, 60, false);
    hint_ = lv_label_create(scr_);
    lv_obj_set_style_text_font(hint_, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_align(hint_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(hint_, "Screen calibration\n\nTouch the TOP LEFT corner\nof the glass you can see.\n\n(1 of 4)");
    lv_obj_align(hint_, LV_ALIGN_CENTER, 0, 0);
    lvport.setRefresh(Refresh::Clean);
    lv_scr_load(scr_);
}

void Calibrate::pressCb(lv_event_t *e) {
    lv_point_t p; lv_indev_get_point(lv_indev_get_act(), &p);
    ((Calibrate *)lv_event_get_user_data(e))->onPress(p.x, p.y);
}

void Calibrate::onPress(int16_t x, int16_t y) {
    static uint32_t lastT = 0;
    if (millis() - lastT < 700) return;   // one corner per touch
    lastT = millis();
    px_[step_] = x; py_[step_] = y;
    drawCross(x, y, 40, true);
    step_++;
    static const char *names[] = { "TOP LEFT", "TOP RIGHT", "BOTTOM LEFT", "BOTTOM RIGHT" };
    if (step_ < 4) {
        lv_label_set_text_fmt(hint_, "Screen calibration\n\nTouch the %s corner\nof the glass you can see.\n\n(%d of 4)", names[step_], step_ + 1);
        lvport.setRefresh(Refresh::Normal);
        return;
    }
    int W = lv_disp_get_hor_res(NULL), H = lv_disp_get_ver_res(NULL);
    Insets i;
    i.top    = max(0, (py_[0] + py_[1]) / 2);
    i.bottom = max(0, H - 1 - (py_[2] + py_[3]) / 2);
    i.left   = max(0, (px_[0] + px_[2]) / 2);
    i.right  = max(0, W - 1 - (px_[1] + px_[3]) / 2);
    // a finger cannot reach the exact edge; pull in by 4 px, and ignore absurd values
    auto fix = [](int v) { return v > 120 ? 0 : max(0, v - 4); };
    i.top = fix(i.top); i.bottom = fix(i.bottom); i.left = fix(i.left); i.right = fix(i.right);
    i.valid = true;
    if (display.landscape()) { Insets p; p.top = i.left; p.bottom = i.right; p.left = i.bottom; p.right = i.top; p.valid = true; save(p); }   // stored as the portrait glass edges
    else save(i);
    lv_label_set_text_fmt(hint_, "Saved.\n\ntop %d  bottom %d\nleft %d  right %d\n\nRestarting...", i.top, i.bottom, i.left, i.right);
    lvport.setRefresh(Refresh::Clean);
    lv_timer_handler();
    if (done_) done_(i);
}
}
