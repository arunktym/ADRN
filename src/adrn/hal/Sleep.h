#pragma once
#include <Arduino.h>
namespace adrn {
enum class WakeSource { PowerOn, Button, Timer, Touch, Other };
class Sleep {
public:
    // Deep sleep. wakeAfterS = 0 means wake only on button/touch.
    [[noreturn]] void deep(uint32_t wakeAfterS, bool wakeOnTouch = true);
    WakeSource lastWake();
    void flush();                      // runs beforeSleep once; also for power off, which never reaches deep()
    void (*beforeSleep)() = nullptr;   // called first by deep(): the application saves what is only in memory
};
extern Sleep sleeper;
}
