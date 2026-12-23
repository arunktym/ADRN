#include "Log.h"
#include "Frontlight.h"
#include "board_pins.h"
#include <Preferences.h>
namespace adrn {
Frontlight frontlight;
static const int CH = 7;
void Frontlight::begin() {
    ledcSetup(CH, 1000, 10);                       // PT4103 EN pin: PWM at or below 1 kHz
    ledcAttachPin(PIN_FRONTLIGHT, CH);
    Preferences p; p.begin("adrn", true); uint8_t l = p.isKey("light") ? p.getUChar("light", 0) : 0; saved_ = p.isKey("light_last") ? p.getUChar("light_last", 60) : 60; autoOffS_ = p.isKey("light_off") ? p.getUShort("light_off", 0) : 0; p.end();
    set(l);
}
void Frontlight::apply(uint8_t p) {
    uint32_t duty = p == 0 ? 0 : 40 + (uint32_t)p * p * (1023 - 40) / 10000 + (uint32_t)p * 3;
    if (duty > 1023) duty = 1023;
    ledcWrite(CH, duty);
}
void Frontlight::set(uint8_t p) {
    if (p > 100) p = 100;
    level_ = p; dimmed_ = false; apply(p);
    Preferences pr; pr.begin("adrn", false); pr.putUChar("light", p); if (p) { saved_ = p; pr.putUChar("light_last", p); } pr.end();
    Log.printf("[light] %u%%\n", p);
}
void Frontlight::off() { level_ = 0; dimmed_ = false; apply(0); }
void Frontlight::toggle() { set(level_ ? 0 : (saved_ ? saved_ : 60)); }
void Frontlight::setAutoOff(uint16_t s) { autoOffS_ = s; Preferences pr; pr.begin("adrn", false); pr.putUShort("light_off", s); pr.end(); }
void Frontlight::tick(uint32_t idleMs) {
    if (!autoOffS_ || !level_) return;
    if (!dimmed_ && idleMs > (uint32_t)autoOffS_ * 1000UL) { dimmed_ = true; apply(0); Log.println("[light] auto off"); }
    else if (dimmed_ && idleMs < 500) { dimmed_ = false; apply(level_); }
}
}
