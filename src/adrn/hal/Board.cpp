#include "Log.h"
#include "Board.h"
#include <Wire.h>
#include <SPI.h>
#include <driver/gpio.h>
#include "board_pins.h"

namespace adrn {
Board board;

BoardStatus Board::init(const LoRaParams &lora, bool loraOn) {
    loraOn_ = loraOn; gps.loadEnabled();
    gpio_hold_dis((gpio_num_t)PIN_TOUCH_RST);
    gpio_hold_dis((gpio_num_t)PIN_LORA_RST);
    gpio_hold_dis((gpio_num_t)PIN_FRONTLIGHT);
    gpio_deep_sleep_hold_dis();
    pinMode(PIN_LORA_CS, OUTPUT); digitalWrite(PIN_LORA_CS, HIGH);
    pinMode(PIN_SD_CS, OUTPUT);   digitalWrite(PIN_SD_CS, HIGH);
    buttons.begin();
    frontlight.begin();
    SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI);
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);

    st_.gauge   = power.beginGauge();      // must precede the display driver
    st_.display = display.begin();         // re-inits Wire internally; also raises every pin of expander port 0, the radio rail among them
    st_.charger = power.beginCharger();
    st_.rtc     = rtc.begin();
    if (rtc.valid()) rtc.syncSystemFromRtc();
    st_.touch   = touch.begin();
    st_.sd      = storage.begin();
    applyRadios();
    power.read();
    Log.printf("[board] gauge %d display %d charger %d rtc %d(valid %d) touch %d sd %d lora %d gps %d\n",
        st_.gauge, st_.display, st_.charger, st_.rtc, rtc.valid(), st_.touch, st_.sd, st_.lora, st_.gps);
    return st_;
}

void Board::setLoRa(bool on) { loraOn_ = on; applyRadios(); }
void Board::setGps(bool on) { gps.setEnabled(on); applyRadios(); }

// Bring the radio and the GPS in line with the two switches.
// The shared 3.3 V rail stays up while the board is awake: an unpowered radio chip loads the SPI lines it shares
// with the memory card, and the first card command after every pause then fails. So "off" means the radio chip in
// its sleep mode and the GPS port closed (the L76K ignores $PCAS12 and has no other sleep command, so the module
// itself keeps drawing power); the rail is cut only for deep sleep and power off.
void Board::applyRadios() {
    const LoRaParams &lp = LORA_PRESETS[loraPresetIndex()].p;
    if (loraOn_) { if (!radio.ok()) { if (radio.begin(lp)) radio.startReceive(); } }
    else { if (!radio.ok()) radio.begin(lp); radio.end(); }
    if (gps.enabled()) { if (!gps.ok()) gps.start(); }
    else gps.stop(true);
    st_.lora = radio.ok(); st_.gps = gps.ok();
    Log.printf("[board] lora %s, gps %s\n", loraOn_ ? (st_.lora ? "on" : "not found") : "off", gps.enabled() ? (st_.gps ? "on" : "not found") : "off");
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
