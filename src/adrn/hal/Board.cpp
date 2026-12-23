#include "Log.h"
#include "Board.h"
#include <Wire.h>
#include <SPI.h>
#include <driver/gpio.h>
#include "board_pins.h"

namespace adrn {
Board board;

BoardStatus Board::init(const LoRaParams &lora) {
    gpio_hold_dis((gpio_num_t)PIN_TOUCH_RST);
    gpio_hold_dis((gpio_num_t)PIN_LORA_RST);
    gpio_deep_sleep_hold_dis();
    pinMode(PIN_LORA_CS, OUTPUT); digitalWrite(PIN_LORA_CS, HIGH);
    pinMode(PIN_SD_CS, OUTPUT);   digitalWrite(PIN_SD_CS, HIGH);
    buttons.begin();
    frontlight.begin();
    SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI);
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);

    st_.gauge   = power.beginGauge();      // must precede the display driver
    st_.display = display.begin();         // re-inits Wire internally
    st_.charger = power.beginCharger();
    st_.rtc     = rtc.begin();
    if (rtc.valid()) rtc.syncSystemFromRtc();
    st_.touch   = touch.begin();
    st_.sd      = storage.begin();
    st_.lora    = radio.begin(lora);
    if (st_.lora) radio.startReceive();
    st_.gps     = gps.begin();
    power.read();
    Log.printf("[board] gauge %d display %d charger %d rtc %d(valid %d) touch %d sd %d lora %d gps %d\n",
        st_.gauge, st_.display, st_.charger, st_.rtc, rtc.valid(), st_.touch, st_.sd, st_.lora, st_.gps);
    return st_;
}

void Board::tick() {
    buttons.poll();
    gps.poll();
    uint32_t now = millis();
    if (now - lastPower_ > 5000) {
        lastPower_ = now;
        power.read();
        // first good GPS time sets the clock chips
        GpsFix f = gps.fix();
        if (f.utc && !rtc.valid()) { struct tm t; gmtime_r(&f.utc, &t); rtc.set(t); rtc.syncSystemFromRtc(); Log.println("[board] RTC set from GPS"); }
    }
}
}
