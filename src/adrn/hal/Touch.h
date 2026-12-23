// GT911 touch, polled by its own task so taps during a slow e-paper refresh are not lost.
#pragma once
#include <Arduino.h>
#include <TouchDrvGT911.hpp>

namespace adrn {
struct TouchEvent { int16_t x, y; bool pressed; uint32_t t; };

class Touch {
public:
    bool begin();
    bool ok() const { return ok_; }
    // Pops the next buffered event. Returns false when none is queued.
    bool pop(TouchEvent &ev);
    bool isDown() const { return down_; }
    // Debug: inject a touch event (screen coordinates) as if the panel reported it.
    void inject(int16_t x, int16_t y, bool pressed) { TouchEvent ev{ x, y, pressed, millis() }; if (q_) xQueueSend(q_, &ev, 0); lastX_ = x; lastY_ = y; down_ = pressed; }
    void lastPoint(int16_t &x, int16_t &y) const { x = lastX_; y = lastY_; }
    void sleep() { if (ok_) drv_.sleep(); }
    void wakeup() { if (ok_) drv_.wakeup(); }
    void onHomeButton(void (*cb)(void *), void *user) { if (ok_) drv_.setHomeButtonCallback(cb, user); }
private:
    TouchDrvGT911 drv_;
    bool ok_ = false;
    volatile bool down_ = false;
    volatile int16_t lastX_ = 0, lastY_ = 0;
    QueueHandle_t q_ = nullptr;
    static void taskEntry(void *self);
    void task();
};
extern Touch touch;
}
