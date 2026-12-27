// BOOT button (GPIO0, interrupt driven), the side button behind the PCA9535 expander, and the touch home key under the screen.
#pragma once
#include <Arduino.h>
#include <functional>

namespace adrn {
enum class Btn { Boot, Side, Home };
enum class BtnEvent { Click, LongPress };
class Buttons {
public:
    static const uint32_t LONG_MS = 2500;
    void begin();
    void poll();
    void sample();               // reads the side key; called every 12-20 ms from the touch task, so a press during a screen refresh is not lost
    void onEvent(std::function<void(Btn, BtnEvent)> cb) { cb_ = cb; }
    bool sideDown();
    void homeTouched();          // the touch task saw the home key go down
private:
    bool sideLongFired_ = false;
    std::function<void(Btn, BtnEvent)> cb_;
};
extern Buttons buttons;
}
