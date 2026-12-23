#pragma once
#include <Arduino.h>
namespace adrn {
class Frontlight {
public:
    void begin();
    void set(uint8_t percent);          // 0..100, remembered
    void off();                         // light off now, the remembered level stays (sleep)
    void toggle();                      // off, or back to the last level used
    uint8_t level() const { return level_; }
    void setAutoOff(uint16_t seconds);  // 0 = never; light goes off after this much idle time and returns on touch
    uint16_t autoOff() const { return autoOffS_; }
    void tick(uint32_t idleMs);         // call from loop with the UI idle time
private:
    void apply(uint8_t p);
    uint8_t level_ = 0, saved_ = 0;
    uint16_t autoOffS_ = 0;
    bool dimmed_ = false;
};
extern Frontlight frontlight;
}
