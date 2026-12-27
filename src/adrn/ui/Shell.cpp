#include <vector>
#include "Shell.h"
#include "../brand.h"
#include "AdrnKeyboard.h"
#include "QuickPanel.h"
#include "LvglPort.h"
#include "../hal/Board.h"
#include <WiFi.h>

namespace adrn {
Shell shell;

static void appBtnCb(lv_event_t *e) { shell.open((int)(intptr_t)lv_event_get_user_data(e)); }
static void backCb(lv_event_t *) { shell.back(); }

void Shell::begin(int top, int bottom, int left, int right) {
    root_ = lv_scr_act();
    lv_obj_clean(root_);                                   // drop the boot splash
    lv_obj_set_style_bg_color(root_, lv_color_white(), 0);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    int W = lv_disp_get_hor_res(NULL), H = lv_disp_get_ver_res(NULL);
    frameW_ = W - left - right; frameH_ = H - top - bottom; frameX_ = left; frameY_ = top;
    frame_ = lv_obj_create(root_);
    lv_obj_remove_style_all(frame_);
    lv_obj_set_pos(frame_, left, top);
    lv_obj_set_size(frame_, frameW_, frameH_);
    lv_obj_clear_flag(frame_, LV_OBJ_FLAG_SCROLLABLE);

    bar_ = lv_obj_create(frame_);
    lv_obj_set_size(bar_, lv_pct(100), 44);
    lv_obj_set_style_radius(bar_, 0, 0);
    lv_obj_set_style_border_side(bar_, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(bar_, 2, 0);
    lv_obj_set_style_pad_all(bar_, 6, 0);
    lv_obj_clear_flag(bar_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *mk = makeMark(bar_, 26); lv_obj_align(mk, LV_ALIGN_LEFT_MID, 0, 0);
    lblTitle_ = lv_label_create(bar_); lv_label_set_text(lblTitle_, "ADRN"); lv_obj_align(lblTitle_, LV_ALIGN_LEFT_MID, 36, 0);
    lv_obj_set_style_text_font(lblTitle_, &lv_font_montserrat_20, 0); lv_obj_set_style_text_letter_space(lblTitle_, 2, 0);
    lblClock_ = lv_label_create(bar_); lv_label_set_text(lblClock_, "--:--"); lv_obj_align(lblClock_, LV_ALIGN_CENTER, 0, 0);
    lv_obj_t *rightBox = lv_obj_create(bar_);
    lv_obj_remove_style_all(rightBox);
    lv_obj_set_size(rightBox, LV_SIZE_CONTENT, 32);
    lv_obj_set_flex_flow(rightBox, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(rightBox, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(rightBox, 16, 0);
    lv_obj_align(rightBox, LV_ALIGN_RIGHT_MID, 0, 0);
    lblLink_ = lv_label_create(rightBox); lv_label_set_text(lblLink_, "");
    lblBatt_ = lv_label_create(rightBox); lv_label_set_text(lblBatt_, LV_SYMBOL_BATTERY_FULL " --%");

    content_ = lv_obj_create(frame_);
    lv_obj_set_pos(content_, 0, 44);
    lv_obj_set_size(content_, lv_pct(100), frameH_ - 44);
    lv_obj_set_style_radius(content_, 0, 0);
    lv_obj_set_style_border_width(content_, 0, 0);
    lv_obj_set_style_pad_all(content_, 12, 0);
    lv_obj_add_flag(content_, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_clear_flag(content_, LV_OBJ_FLAG_SCROLLABLE);
}


// The ADRN mark: a black rounded square carrying a white chevron "A" with a short bar.
// Drawn from primitives so it scales to any size without a bitmap.
lv_obj_t *Shell::makeMark(lv_obj_t *parent, int size) {
    lv_obj_t *m = lv_obj_create(parent);
    lv_obj_remove_style_all(m);
    lv_obj_set_size(m, size, size);
    lv_obj_set_style_radius(m, size * 11 / 50, 0);
    lv_obj_set_style_bg_color(m, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(m, LV_OPA_COVER, 0);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    static lv_point_t pts[4][3];          // up to 4 marks on screen at once; points must outlive the line objects
    static int slot = 0;
    lv_point_t *a = pts[slot % 4]; slot++;
    const int w = size * 11 / 100 + 1;    // stroke
    const int l = size * 27 / 100, r = size - l, top = size * 28 / 100, bot = size * 73 / 100, mid = size / 2;
    a[0] = { (lv_coord_t)l, (lv_coord_t)bot }; a[1] = { (lv_coord_t)mid, (lv_coord_t)top }; a[2] = { (lv_coord_t)r, (lv_coord_t)bot };
    lv_obj_t *chev = lv_line_create(m);
    lv_line_set_points(chev, a, 3);
    lv_obj_set_style_line_width(chev, w, 0); lv_obj_set_style_line_color(chev, lv_color_white(), 0); lv_obj_set_style_line_rounded(chev, true, 0);
    lv_obj_t *bar = lv_obj_create(m);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, size * 24 / 100, w); lv_obj_set_pos(bar, size * 38 / 100, size * 60 / 100);
    lv_obj_set_style_radius(bar, w / 2, 0); lv_obj_set_style_bg_color(bar, lv_color_white(), 0); lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    return m;
}

void Shell::showSplash(const char *version) {
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_white(), 0);
    lv_obj_t *box = lv_obj_create(scr);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(box, 26, 0);
    makeMark(box, 150);
    lv_obj_t *t = lv_label_create(box); lv_label_set_text(t, "ADRN");
    lv_obj_set_style_text_font(t, &lv_font_montserrat_32, 0); lv_obj_set_style_text_letter_space(t, 8, 0);
    lv_obj_t *v = lv_label_create(box); lv_label_set_text(v, version);
    lv_obj_set_style_text_font(v, &lv_font_montserrat_16, 0); lv_obj_set_style_text_letter_space(v, 2, 0); lv_obj_set_style_text_color(v, lv_color_make(90, 90, 90), 0);
    lv_obj_t *by = lv_label_create(box); lv_label_set_text(by, "by " ADRN_BRAND_COMPANY "\n" ADRN_BRAND_SITE);
    lv_obj_set_style_text_font(by, &lv_font_montserrat_16, 0); lv_obj_set_style_text_align(by, LV_TEXT_ALIGN_CENTER, 0); lv_obj_set_style_text_color(by, lv_color_make(90, 90, 90), 0);
    lv_obj_center(box);
}

void Shell::registerApp(const AppDef &a) { apps_.push_back(a); }

void Shell::showLauncher() {
    closePopup(); AdrnKeyboard::destroy(); quickPanel.close();   // a button press must land on the launcher, whatever was open
    lv_obj_clean(content_);
    current_ = -1;
    lv_label_set_text(lblTitle_, "ADRN"); lv_obj_set_style_text_letter_space(lblTitle_, 2, 0);
    lv_obj_t *grid = lv_obj_create(content_);
    lv_obj_remove_style_all(grid);
    lv_obj_set_size(grid, lv_pct(100), lv_pct(100));
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(grid, 18, 0);
    lv_obj_set_style_pad_column(grid, 18, 0);
    const int cols = frameW_ > frameH_ ? 5 : 2;                    // landscape: 5 x 2 tiles
    const int tileW = (frameW_ - 24 - 18 * (cols - 1)) / cols, tileH = frameW_ > frameH_ ? 140 : 150;
    for (size_t i = 0; i < apps_.size(); i++) {
        lv_obj_t *b = lv_btn_create(grid);
        lv_obj_set_size(b, tileW, tileH);
        lv_obj_set_style_radius(b, 18, 0);
        lv_obj_set_style_border_width(b, 2, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_set_style_bg_color(b, lv_color_white(), 0);
        lv_obj_set_style_text_color(b, lv_color_black(), 0);
        // no pressed-state look: on e-paper it would cost an extra refresh per tap
        lv_obj_set_style_bg_color(b, lv_color_white(), LV_STATE_PRESSED);
        lv_obj_set_style_text_color(b, lv_color_black(), LV_STATE_PRESSED);
        lv_obj_add_event_cb(b, appBtnCb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *ic = lv_label_create(b); lv_label_set_text(ic, apps_[i].symbol);
        lv_obj_set_style_text_font(ic, &lv_font_montserrat_48, 0); lv_obj_align(ic, LV_ALIGN_TOP_MID, 0, 14);
        lv_obj_t *n = lv_label_create(b); lv_label_set_text(n, apps_[i].name);
        lv_obj_set_style_text_font(n, &lv_font_montserrat_20, 0); lv_obj_set_style_text_letter_space(n, 1, 0); lv_obj_align(n, LV_ALIGN_BOTTOM_MID, 0, -12);
    }
    lvport.setRefresh(Refresh::Clean);
}

void Shell::open(int i) {
    if (i < 0 || i >= (int)apps_.size()) return;
    closePopup(); AdrnKeyboard::destroy(); quickPanel.close();   // a key press can open an app from anywhere
    lvport.setRefresh(Refresh::Clean);
    lv_obj_clean(content_);
    current_ = i;
    lv_label_set_text(lblTitle_, apps_[i].name); lv_obj_set_style_text_letter_space(lblTitle_, 0, 0);
    apps_[i].build(content_);
}

void Shell::back() { if (current_ >= 0) showLauncher(); }

lv_obj_t *Shell::makeHeader(lv_obj_t *parent, const char *title) { return makeHeader(parent, title, backCb); }
lv_obj_t *Shell::makeHeader(lv_obj_t *parent, const char *title, lv_event_cb_t back) {
    lv_obj_t *h = lv_obj_create(parent);
    lv_obj_remove_style_all(h);
    lv_obj_set_size(h, lv_pct(100), 56);
    lv_obj_t *b = lv_btn_create(h);
    lv_obj_set_size(b, 110, 48);
    lv_obj_add_event_cb(b, back, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *l = lv_label_create(b); lv_label_set_text(l, LV_SYMBOL_LEFT " Back"); lv_obj_center(l);
    lv_obj_t *t = lv_label_create(h); lv_label_set_text(t, title);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_24, 0); lv_obj_align(t, LV_ALIGN_RIGHT_MID, 0, 0);
    return h;
}

void Shell::refreshStatus() {
    if (!lblClock_) return;                          // first start: the calibration page runs before the status bar exists
    time_t now = time(nullptr); struct tm t; localtime_r(&now, &t);
    char buf[32];
    if (t.tm_year + 1900 >= 2025) snprintf(buf, sizeof buf, "%02d:%02d", t.tm_hour, t.tm_min); else strcpy(buf, "--:--");
    if (strcmp(lv_label_get_text(lblClock_), buf)) lv_label_set_text(lblClock_, buf);

    const BatteryInfo &b = power.last();
    const char *sym = b.soc > 85 ? LV_SYMBOL_BATTERY_FULL : b.soc > 60 ? LV_SYMBOL_BATTERY_3 : b.soc > 35 ? LV_SYMBOL_BATTERY_2 : b.soc > 10 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY;
    snprintf(buf, sizeof buf, "%s%s %u%%", b.usb ? LV_SYMBOL_CHARGE " " : "", sym, b.soc);
    if (strcmp(lv_label_get_text(lblBatt_), buf)) lv_label_set_text(lblBatt_, buf);

    snprintf(buf, sizeof buf, "%s%s%s", WiFi.status() == WL_CONNECTED ? LV_SYMBOL_WIFI " " : "", radio.ok() ? LV_SYMBOL_BLUETOOTH " " : "", gps.fix().valid ? LV_SYMBOL_GPS : "");
    if (strcmp(lv_label_get_text(lblLink_), buf)) lv_label_set_text(lblLink_, buf);
}

void Shell::showOffScreen(const char *title, const char *hint) {
    if (lvport.paused()) return;                    // a picture is on the panel: it stays
    lv_obj_t *s = lv_obj_create(lv_layer_sys());    // above popups, toasts and the quick panel
    lv_obj_remove_style_all(s);
    lv_obj_set_size(s, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s, lv_color_white(), 0); lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(s, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(s, 22, 0); lv_obj_set_style_pad_hor(s, 40, 0);
    makeMark(s, 96);
    lv_obj_t *t = lv_label_create(s); lv_label_set_text(t, title);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_28, 0); lv_obj_set_style_text_color(t, lv_color_black(), 0);
    lv_obj_t *h = lv_label_create(s); lv_label_set_text(h, hint);
    lv_obj_set_width(h, lv_pct(100)); lv_label_set_long_mode(h, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(h, &lv_font_montserrat_18, 0); lv_obj_set_style_text_color(h, lv_color_make(60, 60, 60), 0);
    lv_obj_t *by = lv_label_create(s); lv_label_set_text(by, ADRN_BRAND_LINE "   " ADRN_BRAND_SITE);
    lv_obj_set_style_text_font(by, &lv_font_montserrat_14, 0); lv_obj_set_style_text_color(by, lv_color_make(90, 90, 90), 0);
    lvport.flushNow(true);
}

void Shell::toast(const char *msg, uint32_t ms) {
    lv_obj_t *t = lv_label_create(lv_layer_top());
    lv_label_set_text(t, msg);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(t, lv_color_black(), 0);
    lv_obj_set_style_text_color(t, lv_color_white(), 0);
    lv_obj_set_style_pad_all(t, 14, 0);
    lv_obj_set_style_radius(t, 10, 0);
    lv_obj_align(t, LV_ALIGN_BOTTOM_MID, 0, -40);
    lv_obj_del_delayed(t, ms);
}
}

namespace adrn {
static lv_obj_t *popupWin = nullptr, *popupBack = nullptr;
bool Shell::popupOpen() { return popupWin != nullptr; }
lv_obj_t *Shell::popup(const char *title, int height) {
    closePopup();
    int W = shell.frameWidth();
    if (height > shell.frameHeight() - 12) height = shell.frameHeight() - 12;   // landscape: never taller than the frame
    // transparent backdrop: a tap outside the popup closes it
    popupBack = lv_obj_create(lv_layer_top()); lv_obj_remove_style_all(popupBack);
    lv_obj_set_size(popupBack, lv_pct(100), lv_pct(100)); lv_obj_add_flag(popupBack, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(popupBack, [](lv_event_t *) { Shell::closePopup(); }, LV_EVENT_CLICKED, nullptr);
    popupWin = lv_obj_create(lv_layer_top());
    lv_obj_set_size(popupWin, W - 20, height);
    lv_obj_center(popupWin);
    lv_obj_set_style_radius(popupWin, 14, 0);
    lv_obj_set_style_border_width(popupWin, 4, 0);
    lv_obj_set_style_pad_all(popupWin, 12, 0);
    lv_obj_clear_flag(popupWin, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *t = lv_label_create(popupWin); lv_label_set_text(t, title);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_24, 0); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 8);
    lv_obj_t *c = lv_btn_create(popupWin); lv_obj_set_size(c, 120, 48); lv_obj_align(c, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_add_event_cb(c, [](lv_event_t *) { Shell::closePopup(); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *cl = lv_label_create(c); lv_label_set_text(cl, LV_SYMBOL_CLOSE " Close"); lv_obj_center(cl);
    lv_obj_t *body = lv_obj_create(popupWin);
    lv_obj_remove_style_all(body);
    lv_obj_set_size(body, lv_pct(100), height - 90);
    lv_obj_set_pos(body, 0, 62);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(body, 8, 0);
    lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_AUTO);
    lvport.setRefresh(Refresh::Normal);
    return body;
}
void Shell::closePopup() { if (popupWin) { lv_obj_del(popupWin); popupWin = nullptr; lvport.setRefresh(Refresh::Normal); } if (popupBack) { lv_obj_del(popupBack); popupBack = nullptr; } }
}
