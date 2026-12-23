#define XPOWERS_CHIP_BQ25896
#include "Power.h"
#include <Wire.h>
#include <XPowersLib.h>
#include <bq27220.h>
#include "board_pins.h"
extern "C" {
#include "board/pca9555.h"
}

namespace adrn {
Power power;
static XPowersPPM ppm;
static BQ27220 gauge;

bool Power::beginGauge() {
    for (int i = 0; i < 3 && !gaugeOk_; i++) { gaugeOk_ = gauge.init(); if (!gaugeOk_) delay(50); }
    return gaugeOk_;
}

bool Power::beginCharger() {
    chargerOk_ = ppm.init(Wire, PIN_I2C_SDA, PIN_I2C_SCL, ADDR_BQ25896);
    if (!chargerOk_) return false;
    ppm.setSysPowerDownVoltage(3300);
    ppm.setInputCurrentLimit(3250);
    ppm.disableCurrentLimitPin();
    ppm.setChargeTargetVoltage(4208);
    ppm.setPrechargeCurr(64);
    ppm.setChargerConstantCurr(1024);
    ppm.enableMeasure();
    ppm.enableCharge();
    ppm.disableOTG();
    return true;
}

BatteryInfo Power::read() {
    if (gaugeOk_) {
        uint16_t v = gauge.getVoltage();
        if (v != 0xFFFF) {
            info_.mv = v;
            info_.ma = gauge.getCurrent();
            info_.soc = gauge.getStateOfCharge();
            info_.remainMah = gauge.getRemainingCapacity();
            info_.fullMah = gauge.getFullChargeCapacity();
            info_.tempC = gauge.getTemperature() / 10.0f - 273.15f;
        }
    }
    if (chargerOk_) {
        info_.vbusMv = ppm.getVbusVoltage();
        info_.usb = ppm.isPowerGood();
        info_.charging = ppm.isCharging();
        info_.chargeDone = ppm.isChargeDone();
        if (!gaugeOk_) info_.mv = ppm.getBattVoltage();
    }
    return info_;
}

void Power::setChargeCurrent(uint16_t ma) { if (chargerOk_) ppm.setChargerConstantCurr(ma); }
void Power::enableCharge(bool en) { if (!chargerOk_) return; if (en) ppm.enableCharge(); else ppm.disableCharge(); }

bool Power::powerOff() {
    if (!chargerOk_ || ppm.isVbusIn()) return false;
    ppm.shutdown();
    return true;
}
void Power::shutdownLoRaGpsRail(bool off) {
    uint8_t v = pca9555_read_write(ADRN_I2C_PORT, 0);
    v = off ? (v & ~PCA_P0_LORA_GPS_EN) : (v | PCA_P0_LORA_GPS_EN);
    pca9555_set_value(ADRN_I2C_PORT, v, 0);
}
}
