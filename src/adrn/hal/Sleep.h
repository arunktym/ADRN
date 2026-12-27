#pragma once
#include <Arduino.h>
namespace adrn {
enum class WakeSource { PowerOn, Button, Timer, Other };
class Sleep {
public:
    // Deep sleep. Only the BOOT key wakes the board (and the timer, when wakeAfterS is not 0). A touch never does.
    [[noreturn]] void deep(uint32_t wakeAfterS);
    WakeSource lastWake();
    void flush();                      // runs beforeSleep once; also for power off, which never reaches deep()
    void (*beforeSleep)() = nullptr;   // called first by deep(): the application saves what is only in memory
};
extern Sleep sleeper;
}
