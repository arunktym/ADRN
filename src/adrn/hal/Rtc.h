#pragma once
#include <Arduino.h>
#include <time.h>

namespace adrn {
class Rtc {
public:
    bool begin();
    bool get(struct tm *out);
    void set(const struct tm &t);
    void syncSystemFromRtc();   // settimeofday from the RTC chip
    void syncRtcFromSystem();
    static void applyTimeZone();        // TZ from NVS (adrn/tz), default Sydney
    static String timeZone();
    static void setTimeZone(const String &posixTz);   // write system time into the RTC chip
    bool valid() const { return valid_; }
    bool ok() const { return ok_; }
private:
    bool ok_ = false, valid_ = false;
};
extern Rtc rtc;
time_t utcToEpoch(const struct tm &t);   // calendar fields in UTC to seconds since 1970, whatever the time zone setting
}
