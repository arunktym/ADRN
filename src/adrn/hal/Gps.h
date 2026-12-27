#pragma once
#include <Arduino.h>
#include <TinyGPSPlus.h>

namespace adrn {
struct GpsFix { bool valid = false; double lat = 0, lng = 0; float altM = 0; float speedKmh = 0; uint8_t sats = 0; float hdop = 0; time_t utc = 0; };

class Gps {
public:
    bool enabled() const { return enabled_; }   // the saved on/off switch (NVS adrn/gps_on, off by default)
    void setEnabled(bool on);     // saves the switch; Board::setGps applies it
    void loadEnabled();
    bool start();                 // opens the port and finds the module's rate; the rail must be on
    void stop(bool railStaysUp);  // closes the port; the L76K has no sleep command, so it draws power until the rail is cut for deep sleep
    void poll();                  // feed parser, call often from the main loop
    GpsFix fix() const { return fix_; }
    bool ok() const { return ok_; }
    uint32_t baud() const { return baud_; }
    uint32_t sentences() const { return gps_.passedChecksum(); }
    const char *module() const { return baud_ == 38400 ? "u-blox M10Q" : "L76K"; }
private:
    TinyGPSPlus gps_;
    GpsFix fix_;
    bool ok_ = false, enabled_ = false;
    uint32_t baud_ = 0;
};
extern Gps gps;
}
