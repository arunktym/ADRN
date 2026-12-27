#include "Rtc.h"
#include <Preferences.h>
#include "Log.h"
#include <Wire.h>
#include <SensorPCF8563.hpp>
#include <sys/time.h>
#include "board_pins.h"

namespace adrn {
Rtc rtc;
static SensorPCF8563 chip;

bool Rtc::begin() {
    ok_ = chip.begin(Wire, ADDR_PCF8563, PIN_I2C_SDA, PIN_I2C_SCL);
    if (ok_) { struct tm t; get(&t); valid_ = (t.tm_year + 1900) >= 2025; }
    return ok_;
}
bool Rtc::get(struct tm *out) {
    if (!ok_) return false;
    RTC_DateTime d = chip.getDateTime();
    memset(out, 0, sizeof *out);
    out->tm_year = d.year - 1900; out->tm_mon = d.month - 1; out->tm_mday = d.day;
    out->tm_hour = d.hour; out->tm_min = d.minute; out->tm_sec = d.second;
    return true;
}
void Rtc::set(const struct tm &t) {
    if (!ok_) return;
    chip.setDateTime(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
    valid_ = (t.tm_year + 1900) >= 2025;
}
// days-from-civil epoch conversion, independent of the TZ setting
time_t utcToEpoch(const struct tm &t) {
    int y = t.tm_year + 1900, m = t.tm_mon + 1, d = t.tm_mday;
    y -= m <= 2; const int era = (y >= 0 ? y : y - 399) / 400; const unsigned yoe = y - era * 400;
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long days = era * 146097L + (long)doe - 719468L;
    return (time_t)days * 86400 + t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec;
}
void Rtc::syncSystemFromRtc() {
    struct tm t; if (!get(&t)) return;
    time_t epoch = utcToEpoch(t);            // RTC holds UTC; mktime would apply the local zone
    struct timeval tv = { .tv_sec = epoch, .tv_usec = 0 };
    settimeofday(&tv, nullptr);
}
void Rtc::syncRtcFromSystem() {
    time_t now = time(nullptr); struct tm t; gmtime_r(&now, &t); set(t);
}
static const char *TZ_DEFAULT = "AEST-10AEDT,M10.1.0,M4.1.0/3";
String Rtc::timeZone() { Preferences p; String tz = TZ_DEFAULT; if (p.begin("adrn", true)) { if (p.isKey("tz")) tz = p.getString("tz", TZ_DEFAULT); p.end(); } return tz; }
void Rtc::setTimeZone(const String &tz) { Preferences p; if (p.begin("adrn", false)) { p.putString("tz", tz); p.end(); } applyTimeZone(); }
void Rtc::applyTimeZone() {
    String tz = timeZone(); setenv("TZ", tz.c_str(), 1); tzset();
    time_t now = time(nullptr); struct tm t; localtime_r(&now, &t); char b[40]; strftime(b, sizeof b, "%Y-%m-%d %H:%M %Z", &t);
    Log.printf("[rtc] time zone %s, local %s\n", tz.c_str(), b);
}
}
