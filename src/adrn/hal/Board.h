// Board bring-up in the order the hardware needs.
#pragma once
#include <Arduino.h>
#include "Display.h"
#include "Touch.h"
#include "Power.h"
#include "Rtc.h"
#include "Storage.h"
#include "Frontlight.h"
#include "Radio.h"
#include "Gps.h"
#include "Buttons.h"
#include "Sleep.h"

namespace adrn {
struct BoardStatus { bool gauge, charger, display, touch, rtc, sd, lora, gps; };
class Board {
public:
    // LoRa and GPS are used only while switched on; switched off, the radio chip sleeps and the GPS is in standby.
    BoardStatus init(const LoRaParams &lora, bool loraOn);
    void setLoRa(bool on);       // radio listening on the saved preset, or off
    void setGps(bool on);        // saves the GPS switch and applies it
    bool loraOn() const { return loraOn_; }
    void radioChanged() { st_.lora = radio.ok(); }   // after the radio was restarted directly (preset change)
    void tick();                 // call from loop: buttons, gps, power sampling
    const BoardStatus &status() const { return st_; }
private:
    BoardStatus st_{};
    uint32_t lastPower_ = 0;
    bool loraOn_ = false;
    void applyRadios();
};
extern Board board;
}
