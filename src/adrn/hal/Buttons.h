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
    void onEvent(std::function<void(Btn, BtnEvent)> cb) { cb_ = cb; }
    bool sideDown();
    bool bootDown();
private:
    struct State { bool down = false; uint32_t since = 0; bool longFired = false; } side_;
    uint32_t lastPcaPoll_ = 0;
    std::function<void(Btn, BtnEvent)> cb_;
};
extern Buttons buttons;
}
