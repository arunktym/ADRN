// Android-style quick panel: swipe down from the status bar.
#pragma once
#include <lvgl.h>
namespace adrn {
class QuickPanel {
public:
    void attach(lv_obj_t *screen);   // installs the gesture handler
    void open();
    void close();
    bool isOpen() const { return panel_ != nullptr; }
private:
    lv_obj_t *panel_ = nullptr;
    static void gestureCb(lv_event_t *e);
};
extern QuickPanel quickPanel;
}
