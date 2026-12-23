#include "Gps.h"
#include "board_pins.h"
#define SerialGPS Serial2

namespace adrn {
Gps gps;

static int listen(uint32_t baud, uint32_t ms) {
    SerialGPS.updateBaudRate(baud);
    SerialGPS.print("\r\n\r\n"); SerialGPS.flush(); delay(150);   // any byte wakes an L76K that another firmware left in standby
    while (SerialGPS.available()) SerialGPS.read();
    uint32_t t0 = millis(); int dollars = 0;
    while (millis() - t0 < ms) { while (SerialGPS.available()) if (SerialGPS.read() == '$') dollars++; delay(2); }
    return dollars;
}

bool Gps::begin() {
    SerialGPS.begin(9600, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
    SerialGPS.setRxBufferSize(1024);
    static const uint32_t bauds[] = { 9600, 38400, 115200, 57600 };
    for (uint32_t b : bauds) { if (listen(b, 1500) > 2) { baud_ = b; break; } }
    if (!baud_) { SerialGPS.updateBaudRate(9600); SerialGPS.print("$PCAS00*01\r\n"); delay(600); if (listen(9600, 2500) > 2) baud_ = 9600; }   // CASIC: save/restart
    ok_ = baud_ != 0;
    if (!ok_) SerialGPS.end();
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
            fix_.utc = mktime(&t);
        }
    }
}
void Gps::powerOff() { SerialGPS.end(); }
}
