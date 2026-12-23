#pragma once
#include <Arduino.h>
#include <TinyGPSPlus.h>

namespace adrn {
struct GpsFix { bool valid = false; double lat = 0, lng = 0; float altM = 0; float speedKmh = 0; uint8_t sats = 0; float hdop = 0; time_t utc = 0; };

class Gps {
public:
    bool begin();                 // probes 9600 (L76K) then 38400 (M10Q)
    void poll();                  // feed parser, call often from the main loop
    GpsFix fix() const { return fix_; }
    bool ok() const { return ok_; }
    uint32_t baud() const { return baud_; }
    uint32_t sentences() const { return gps_.passedChecksum(); }
    const char *module() const { return baud_ == 38400 ? "u-blox M10Q" : "L76K"; }
    void powerOff();              // cut shared LoRa/GPS rail (use only before deep sleep)
private:
    TinyGPSPlus gps_;
    GpsFix fix_;
    bool ok_ = false;
    uint32_t baud_ = 0;
};
extern Gps gps;
}
