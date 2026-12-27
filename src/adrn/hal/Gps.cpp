#include "Gps.h"
#include "board_pins.h"
#include <Preferences.h>
#include "Rtc.h"
#define SerialGPS Serial2

namespace adrn {
Gps gps;

static int listen(uint32_t baud, uint32_t ms) {
    SerialGPS.updateBaudRate(baud);
    SerialGPS.print("\r\n\r\n"); SerialGPS.flush(); delay(150);   // any byte wakes an L76K that another firmware left in standby
    while (SerialGPS.available()) SerialGPS.read();
    uint32_t t0 = millis(); int dollars = 0;
    while (millis() - t0 < ms && dollars <= 2) { while (SerialGPS.available()) if (SerialGPS.read() == '$') dollars++; delay(2); }
    return dollars;
}

void Gps::loadEnabled() { Preferences p; if (p.begin("adrn", true)) { enabled_ = p.isKey("gps_on") ? p.getBool("gps_on", false) : false; p.end(); } }
void Gps::setEnabled(bool on) { enabled_ = on; Preferences p; if (p.begin("adrn", false)) { p.putBool("gps_on", on); p.end(); } }

bool Gps::start() {
    baud_ = 0;
    SerialGPS.end();
    SerialGPS.setRxBufferSize(1024);                 // only takes effect before begin(); a screen refresh blocks the loop for long enough to overflow the default 256 bytes
    SerialGPS.begin(9600, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
    // the rate that worked last time first, with a longer window: the module needs a moment after the rail comes up
    uint32_t saved = 0; { Preferences p; if (p.begin("adrn", true)) { if (p.isKey("gps_baud")) saved = p.getUInt("gps_baud", 0); p.end(); } }
    if (saved && listen(saved, 3000) > 2) baud_ = saved;
    static const uint32_t bauds[] = { 9600, 38400, 115200, 57600 };
    if (!baud_) for (uint32_t b : bauds) { if (listen(b, 1500) > 2) { baud_ = b; break; } }
    if (!baud_) { SerialGPS.updateBaudRate(9600); SerialGPS.print("$PCAS00*01\r\n"); delay(600); if (listen(9600, 2500) > 2) baud_ = 9600; }   // CASIC: save/restart
    ok_ = baud_ != 0;
    if (ok_ && baud_ != saved) { Preferences p; if (p.begin("adrn", false)) { p.putUInt("gps_baud", baud_); p.end(); } }
    if (!ok_) stop(true);
    return ok_;
}

void Gps::poll() {
    if (!ok_) return;
    while (SerialGPS.available()) gps_.encode(SerialGPS.read());
    if (gps_.location.isUpdated() || gps_.time.isUpdated()) {
        fix_.valid = gps_.location.isValid() && gps_.location.age() < 5000;
        fix_.lat = gps_.location.lat(); fix_.lng = gps_.location.lng();
        fix_.altM = gps_.altitude.meters(); fix_.speedKmh = gps_.speed.kmph();
        fix_.sats = gps_.satellites.value(); fix_.hdop = gps_.hdop.hdop();
        if (gps_.date.isValid() && gps_.time.isValid() && gps_.date.year() >= 2025) {
            struct tm t = {}; t.tm_year = gps_.date.year() - 1900; t.tm_mon = gps_.date.month() - 1; t.tm_mday = gps_.date.day();
            t.tm_hour = gps_.time.hour(); t.tm_min = gps_.time.minute(); t.tm_sec = gps_.time.second();
            fix_.utc = utcToEpoch(t);            // GPS time is UTC; mktime would read it as local time and set the clock hours off
        }
    }
}
// railStaysUp: the module keeps its supply (GPS switched off while awake), so its receive line is held at the
// idle level. Otherwise the rail is about to be cut and no pin may feed the unpowered module.
void Gps::stop(bool railStaysUp) {
    SerialGPS.end();
    if (railStaysUp) { pinMode(PIN_GPS_TX, OUTPUT); digitalWrite(PIN_GPS_TX, HIGH); } else pinMode(PIN_GPS_TX, INPUT);
    pinMode(PIN_GPS_RX, INPUT);
    ok_ = false; baud_ = 0; fix_ = GpsFix();
}
}
