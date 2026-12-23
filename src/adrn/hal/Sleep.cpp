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

namespace adrn {
Sleep sleeper;
void Sleep::deep(uint32_t wakeAfterS, bool wakeOnTouch) {
    frontlight.off();
    radio.sleep();
    gps.powerOff();
    power.shutdownLoRaGpsRail(true);
    display.powerOff();
    if (!wakeOnTouch) touch.sleep();
    gpio_hold_en((gpio_num_t)PIN_TOUCH_RST);
    gpio_hold_en((gpio_num_t)PIN_LORA_RST);
    gpio_deep_sleep_hold_en();
    esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_BOOT_BTN, 0);
    if (wakeOnTouch) esp_sleep_enable_ext1_wakeup(1ULL << PIN_TOUCH_INT, ESP_EXT1_WAKEUP_ANY_LOW);
    if (wakeAfterS) esp_sleep_enable_timer_wakeup((uint64_t)wakeAfterS * 1000000ULL);
    Serial.flush();
    esp_deep_sleep_start();
    for (;;) {}
}
WakeSource Sleep::lastWake() {
    switch (esp_sleep_get_wakeup_cause()) {
        case ESP_SLEEP_WAKEUP_EXT0: return WakeSource::Button;
        case ESP_SLEEP_WAKEUP_EXT1: return WakeSource::Touch;
        case ESP_SLEEP_WAKEUP_TIMER: return WakeSource::Timer;
        case ESP_SLEEP_WAKEUP_UNDEFINED: return WakeSource::PowerOn;
        default: return WakeSource::Other;
    }
}
void Sleep::shutdown() { deep(0, false); }
}
