#include "Sleep.h"
#include <esp_sleep.h>
#include <driver/gpio.h>
#include "board_pins.h"
#include "Display.h"
#include "Radio.h"
#include "Gps.h"
#include "Touch.h"
#include "Frontlight.h"
#include "Power.h"
#include "Storage.h"

namespace adrn {
Sleep sleeper;
// The wake source is level triggered: a line that is still low when the chip goes to sleep wakes it
// again at once. Wait for the BOOT key to be let go.
static void waitBootReleased() {
    uint32_t t0 = millis(), highSince = 0;
    while (millis() - t0 < 15000) {
        if (digitalRead(PIN_BOOT_BTN) == LOW) highSince = 0;
        else if (!highSince) highSince = millis();
        else if (millis() - highSince > 150) return;
        delay(10);
    }
    Serial.println("[power] BOOT still held, sleeping anyway");
}
void Sleep::deep(uint32_t wakeAfterS) {
    flush();
    frontlight.off();
    ledcDetachPin(PIN_FRONTLIGHT);                   // PWM stops in deep sleep: hold the driver enable low
    pinMode(PIN_FRONTLIGHT, OUTPUT); digitalWrite(PIN_FRONTLIGHT, LOW);
    gpio_hold_en((gpio_num_t)PIN_FRONTLIGHT);
    waitBootReleased();
    radio.sleep();
    gps.stop(false);
    power.shutdownLoRaGpsRail(true);
    storage.end();                                   // flush and unmount the card
    display.powerOff();
    touch.sleep();
    gpio_hold_en((gpio_num_t)PIN_TOUCH_RST);
    pinMode(PIN_LORA_RST, OUTPUT); digitalWrite(PIN_LORA_RST, LOW);   // the radio's supply is off: a high level here would feed the chip through its pin
    pinMode(PIN_LORA_CS, INPUT);
    gpio_hold_en((gpio_num_t)PIN_LORA_RST);
    gpio_deep_sleep_hold_en();
    esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_BOOT_BTN, 0);
    if (wakeAfterS) esp_sleep_enable_timer_wakeup((uint64_t)wakeAfterS * 1000000ULL);
    Serial.flush();
    esp_deep_sleep_start();
    for (;;) {}
}
void Sleep::flush() { if (beforeSleep) { auto f = beforeSleep; beforeSleep = nullptr; f(); } }
WakeSource Sleep::lastWake() {
    switch (esp_sleep_get_wakeup_cause()) {
        case ESP_SLEEP_WAKEUP_EXT0: return WakeSource::Button;
        case ESP_SLEEP_WAKEUP_TIMER: return WakeSource::Timer;
        case ESP_SLEEP_WAKEUP_UNDEFINED: return WakeSource::PowerOn;
        default: return WakeSource::Other;
    }
}
}
