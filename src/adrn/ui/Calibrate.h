// Visible-area calibration: the user touches the four corners of the glass they can see.
#pragma once
#include <lvgl.h>
#include <functional>

namespace adrn {
struct Insets { int top = 0, bottom = 0, left = 0, right = 0; bool valid = false; };

class Calibrate {
public:
    static Insets load();                       // from NVS, or zero insets
    static void save(const Insets &i);
    static void clear();
    // Shows the calibration screen; calls done(insets) when all four corners were touched.
    void start(std::function<void(const Insets &)> done);
private:
    lv_obj_t *scr_ = nullptr, *hint_ = nullptr;
    int step_ = 0;
    int16_t px_[4], py_[4];
    std::function<void(const Insets &)> done_;
    static void pressCb(lv_event_t *e);
    void onPress(int16_t x, int16_t y);
    void drawCross(int x, int y, int size, bool filled);
};
extern Calibrate calibrate;
}
