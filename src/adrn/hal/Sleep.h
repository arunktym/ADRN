#pragma once
#include <Arduino.h>
namespace adrn {
enum class WakeSource { PowerOn, Button, Timer, Touch, Rtc, Other };
class Sleep {
public:
    // Deep sleep. wakeAfterS = 0 means wake only on button/touch.
    [[noreturn]] void deep(uint32_t wakeAfterS, bool wakeOnTouch = true);
    WakeSource lastWake();
    void shutdown();   // charger-level power off when on battery
};
extern Sleep sleeper;
}
