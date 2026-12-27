#include "../hal/Log.h"
#include "LvglPort.h"
#include "../hal/Touch.h"

namespace adrn {
LvglPort lvport;

void LvglPort::begin() {
    lv_init();
    int W = display.width(), H = display.height();
    size_t px = (size_t)W * H;
    // partial rendering: LVGL hands us only invalidated areas, we convert just those
    lv_color_t *buf1 = (lv_color_t *)ps_malloc(px / 2 * sizeof(lv_color_t));
    img_ = (uint8_t *)ps_malloc(((W + 1) / 2) * H);
    memset(img_, 0xFF, ((W + 1) / 2) * H);
    lv_disp_draw_buf_init(&drawBuf_, buf1, nullptr, px / 2);
    lv_disp_drv_init(&dispDrv_);
    dispDrv_.hor_res = W; dispDrv_.ver_res = H;
    dispDrv_.flush_cb = flushCb;
    dispDrv_.draw_buf = &drawBuf_;
    dispDrv_.full_refresh = 0;
    dispDrv_.user_data = this;
    lv_disp_t *disp = lv_disp_drv_register(&dispDrv_);
    lv_theme_t *th = lv_theme_mono_init(disp, false, LV_FONT_DEFAULT);
    lv_disp_set_theme(disp, th);

    lv_indev_drv_init(&indevDrv_);
    indevDrv_.type = LV_INDEV_TYPE_POINTER;
    indevDrv_.read_cb = touchCb;
    indevDrv_.user_data = this;
    indevDrv_.long_press_time = 900;          // a refresh can delay the release; do not read that as a long press
    indevDrv_.long_press_repeat_time = 400;
    indevDrv_.gesture_min_velocity = 2;
    indevDrv_.gesture_limit = 40;
    lv_indev_drv_register(&indevDrv_);
    resetBox();
}

void LvglPort::resetBox() { minX_ = display.width(); minY_ = display.height(); maxX_ = -1; maxY_ = -1; }

static inline uint8_t grey4(lv_color_t c) {
    uint32_t r = (c.full >> 11) & 0x1F, g = (c.full >> 5) & 0x3F, b = c.full & 0x1F;
    uint32_t y = r * 2 * 77 + g * 151 + b * 2 * 28;
    uint8_t v = y >> 10;
    if (v > 15) v = 15;
    // contrast curve for UI text: dark greys become black, light greys stay white
    static const uint8_t curve[16] = { 0, 0, 0, 0, 0, 0, 1, 3, 6, 10, 13, 15, 15, 15, 15, 15 };
    return curve[v];
}

void LvglPort::flushCb(lv_disp_drv_t *drv, const lv_area_t *a, lv_color_t *px) { ((LvglPort *)drv->user_data)->flush(drv, a, px); }

void LvglPort::flush(lv_disp_drv_t *drv, const lv_area_t *a, lv_color_t *px) {
    if (paused_) { lv_disp_flush_ready(drv); return; }
    int W = display.width(), H = display.height();
    int pitch = (W + 1) / 2;
    int aw = lv_area_get_width(a);
    for (int y = a->y1; y <= a->y2 && y < H; y++) {
        uint8_t *row = img_ + y * pitch;
        const lv_color_t *src = px + (y - a->y1) * aw;
        for (int x = a->x1; x <= a->x2 && x < W; x++) {
            uint8_t g = grey4(src[x - a->x1]);
            uint8_t *d = row + (x >> 1);
            uint8_t old = (x & 1) ? (*d >> 4) : (*d & 0x0F);
            if (old != g) {
                *d = (x & 1) ? ((*d & 0x0F) | (g << 4)) : ((*d & 0xF0) | g);
                if (x < minX_) minX_ = x; if (x > maxX_) maxX_ = x;
                if (y < minY_) minY_ = y; if (y > maxY_) maxY_ = y;
            }
        }
    }
    if (lv_disp_flush_is_last(drv)) {
        if (display.held() && (maxX_ >= 0 || cleanPending_)) {   // card write in progress: keep the box, push it afterwards
            pending_ = true;
            lv_disp_flush_ready(drv);
            return;
        }
        // while a finger is down (key pressed look) refresh at once; after release merge quick successive changes
        if (maxX_ >= 0 && !cleanPending_ && coalesceMs_ && !touch.isDown() && millis() - lastUpdateAt_ < coalesceMs_) {
            pending_ = true;                 // keep the changed box, push it when typing pauses
            lv_disp_flush_ready(drv);
            return;
        }
        if (maxX_ >= 0 || cleanPending_) {
            uint32_t t0 = millis();
            Refresh mode = next_;
            if (cleanPending_) { EpdRect full = { .x = 0, .y = 0, .width = W, .height = H }; display.blit(img_, full); cleanPending_ = false; display.fullClean(); }
            else {
                int x0 = max(0, (minX_ & ~7) - 8), y0 = max(0, (minY_ & ~7) - 8);
                int x1 = min(W, ((maxX_ + 8) & ~7) + 8), y1 = min(H, ((maxY_ + 8) & ~7) + 8);
                EpdRect r = { .x = x0, .y = y0, .width = x1 - x0, .height = y1 - y0 };
                display.blit(img_, r);
                // a screen-sized change (new app, new page) gets the clean waveform so it is sharp;
                // small changes (buttons, status) use the quick one
                float frac = (float)r.width * r.height / ((float)W * H);
                // A list being dragged, or still gliding after the finger left, redraws most of the screen many times
                // a second: those frames use the quick waveform, and one clean refresh follows when it comes to rest.
                if (!explicit_ && mode == Refresh::Normal && frac > 0.60f) {
                    if (scrolling()) { mode = Refresh::Fast; settle_ = true; }
                    else mode = Refresh::Clean;
                }
                // A pressed button, a switch, the clock, a notice: the black-and-white waveform takes about 86 ms
                // where the grey one takes 300 ms, whatever the size. Edges are a little rougher until the next page.
                else if (!explicit_ && mode == Refresh::Normal && frac < 0.20f) mode = Refresh::Fast;
                display.update(r, mode);
                lastMs_ = millis() - t0;
                Log.printf("[ui] refresh %dx%d %s in %u ms\n", r.width, r.height, mode == Refresh::Clean ? "clean" : mode == Refresh::Fast ? "fast" : "normal", (unsigned)lastMs_);
            }
            flushes_++;
            lastUpdateAt_ = millis();
        }
        next_ = display.policy(); explicit_ = false;
        resetBox();
        pending_ = false;
    }
    lv_disp_flush_ready(drv);
}

// True while a list follows the finger, glides on after it, or springs back at its end.
bool LvglPort::scrolling() {
    static uint32_t lastAt = 0;
    for (lv_indev_t *in = lv_indev_get_next(nullptr); in; in = lv_indev_get_next(in)) if (lv_indev_get_scroll_obj(in)) { lastAt = millis(); return true; }
    // The spring-back at the end of a list is an animation that starts as the scroll ends. Other animations
    // (a notice waiting to disappear, a blinking cursor) must not count, so only the first 600 ms do.
    if (lastAt && millis() - lastAt < 600 && lv_anim_count_running() > 0) return true;
    return false;
}

void LvglPort::pushPending() {
    if (!pending_ || maxX_ < 0) { pending_ = false; return; }
    if (display.held()) return;
    int W = display.width(), H = display.height();
    int x0 = max(0, (minX_ & ~7) - 8), y0 = max(0, (minY_ & ~7) - 8);
    int x1 = min(W, ((maxX_ + 8) & ~7) + 8), y1 = min(H, ((maxY_ + 8) & ~7) + 8);
    EpdRect r = { .x = x0, .y = y0, .width = x1 - x0, .height = y1 - y0 };
    display.blit(img_, r);
    display.update(r, next_);
    flushes_++; lastUpdateAt_ = millis();
    next_ = display.policy(); resetBox(); pending_ = false;
}

void LvglPort::flushNow(bool clean) {
    if (clean) cleanPending_ = true;
    lv_refr_now(nullptr);
    if (pending_) pushPending();
}

void LvglPort::tick() {
    display.tick();
    if (pending_ && !display.held() && millis() - lastUpdateAt_ >= coalesceMs_ && !touch.isDown()) pushPending();
    if (settle_ && !touch.isDown() && !scrolling() && millis() - lastUpdateAt_ > 300) { settle_ = false; requestFullClean(); Log.println("[ui] scroll ended, clean refresh"); }   // the scroll has stopped: tidy the page once
}

void LvglPort::touchCb(lv_indev_drv_t *drv, lv_indev_data_t *data) {
    LvglPort *self = (LvglPort *)drv->user_data;
    static int16_t x = 0, y = 0; static bool down = false;
    TouchEvent ev;
    if (self->touchEnabled_ && touch.pop(ev)) {
        x = ev.x; y = ev.y; down = ev.pressed;
        data->continue_reading = true;      // drain the queue so every buffered tap is replayed
    } else if (!self->touchEnabled_) { down = false; }
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->point.x = x; data->point.y = y;
}
}
