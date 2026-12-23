// BQ25896 charger + BQ27220 fuel gauge
#pragma once
#include <Arduino.h>

namespace adrn {
struct BatteryInfo {
    uint16_t mv = 0;        // battery voltage
    int16_t  ma = 0;        // + charging, - discharging
    uint8_t  soc = 0;       // percent
    uint16_t remainMah = 0;
    uint16_t fullMah = 0;
    float    tempC = 0;
    bool     usb = false;   // VBUS present
    bool     charging = false;
    bool     chargeDone = false;
    uint16_t vbusMv = 0;
};

class Power {
public:
    bool beginGauge();      // call before Display::begin (vendor order)
    bool beginCharger();
    BatteryInfo read();
    const BatteryInfo &last() const { return info_; }
    void setChargeCurrent(uint16_t ma);
    void enableCharge(bool en);
    bool gaugeOk() const { return gaugeOk_; }
    bool chargerOk() const { return chargerOk_; }
    void shutdownLoRaGpsRail(bool off);
    bool powerOff();        // battery path off (charger ship mode); the PWR key or USB power turns the board on again. False on USB power.
private:
    BatteryInfo info_;
    bool gaugeOk_ = false, chargerOk_ = false;
};
extern Power power;
}
