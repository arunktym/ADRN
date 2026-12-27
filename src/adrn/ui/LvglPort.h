// LVGL 8.4 on the e-paper: renders to a 16-bit buffer in PSRAM, converts to 4bpp grey,
// tracks the changed rectangle and refreshes only that.
#pragma once
#include <Arduino.h>
#include <lvgl.h>
#include "../hal/Display.h"

namespace adrn {
class LvglPort {
public:
    void begin();
    void setRefresh(Refresh r) { next_ = r; explicit_ = true; }     // mode for the next flush only, overrides the size rule
    void requestFullClean() { cleanPending_ = true; lv_obj_invalidate(lv_scr_act()); }   // invalidate: the flag is only looked at when something is drawn
    void setTouchEnabled(bool en) { touchEnabled_ = en; }
    void setPaused(bool p) { paused_ = p; }      // picture mode: LVGL flushes are dropped until resumed
    bool paused() const { return paused_; }
    uint32_t flushes() const { return flushes_; }
    uint32_t lastRefreshMs() const { return lastMs_; }
private:
    static void flushCb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *px);
    static void touchCb(lv_indev_drv_t *drv, lv_indev_data_t *data);
    void flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *px);
    lv_disp_draw_buf_t drawBuf_{};
    lv_disp_drv_t dispDrv_{};
    lv_indev_drv_t indevDrv_{};
    uint8_t *img_ = nullptr;          // 4bpp current image, rotated coordinates
    Refresh next_ = Refresh::Normal;
    bool cleanPending_ = false;
    bool explicit_ = false;
    bool touchEnabled_ = true;
    bool paused_ = false;
    uint32_t flushes_ = 0;
    uint32_t lastMs_ = 0;
    uint32_t coalesceMs_ = 0, lastUpdateAt_ = 0;
    bool pending_ = false;
    bool settle_ = false;             // quick-waveform scroll frames were drawn; a clean refresh is owed
    void pushPending();
    static bool scrolling();
public:
    void setCoalesce(uint32_t ms) { coalesceMs_ = ms; }   // merge rapid small updates (typing) into one refresh
    void tick();                                           // call from loop
    void flushNow(bool clean);                             // render and refresh the panel before returning; clean wipes ghosts first
private:
    int minX_, minY_, maxX_, maxY_;
    void resetBox();
};
extern LvglPort lvport;
}
