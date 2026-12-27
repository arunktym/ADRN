// BOOT button (GPIO0, interrupt driven) and the side button behind the PCA9535 expander.
#pragma once
#include <Arduino.h>
#include <functional>

namespace adrn {
enum class Btn { Boot, Side };
enum class BtnEvent { Click, LongPress };
class Buttons {
public:
    static const uint32_t LONG_MS = 2500;
    void begin();
    void poll();
    void sample();               // reads the side key; called every 12-20 ms from the touch task, so a press during a screen refresh is not lost
    void onEvent(std::function<void(Btn, BtnEvent)> cb) { cb_ = cb; }
    bool sideDown();
private:
    bool sideLongFired_ = false;
    std::function<void(Btn, BtnEvent)> cb_;
};
extern Buttons buttons;
}
