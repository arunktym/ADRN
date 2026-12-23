// Current weather from Open-Meteo (no API key) for the GPS position, cached.
#pragma once
#include <Arduino.h>
namespace adrn {
struct WeatherInfo { bool valid = false; float tempC = 0, maxC = 0, minC = 0, windKmh = 0; int code = 0; uint32_t fetched = 0; String place; };
class Weather {
public:
    bool fetch(double lat, double lng);            // blocking, ~2-4 s
    void invalidate() { info_.valid = false; }
    const WeatherInfo &info() const { return info_; }
    static const char *describe(int code);
private:
    WeatherInfo info_;
};
extern Weather weather;
}
