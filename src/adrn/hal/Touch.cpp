#include "Log.h"
#include "Touch.h"
#include <Wire.h>
#include "board_pins.h"
#include "Display.h"
#include "Buttons.h"

namespace adrn {
Touch touch;
// The home key under the screen is reported by the touch chip with every read while a finger is on it.
static volatile bool homeSeen = false;
static void homeKeyCb(void *) { homeSeen = true; }

bool Touch::begin() {
    drv_.setPins(PIN_TOUCH_RST, PIN_TOUCH_INT);
    // the driver reads the chip ID 38 ms after its reset pulse, and the GT911 is not always ready by then
    for (int i = 0; i < 5 && !ok_; i++) {
        ok_ = drv_.begin(Wire, GT911_SLAVE_ADDRESS_L, PIN_I2C_SDA, PIN_I2C_SCL);
        if (!ok_) { Log.printf("[touch] no answer, attempt %d\n", i + 1); delay(100); }
    }
    if (!ok_) return false;
    drv_.setInterruptMode(LOW_LEVEL_QUERY);
    drv_.setHomeButtonCallback(homeKeyCb, nullptr);
    q_ = xQueueCreate(32, sizeof(TouchEvent));
    // core 1: the Arduino loop (and the display refresh) run on core 0 on this board
    xTaskCreatePinnedToCore(taskEntry, "touch", 4096, this, 3, nullptr, 1);
    return true;
}

void Touch::taskEntry(void *self) { ((Touch *)self)->task(); }

void Touch::task() {
    int16_t x[2], y[2];
    bool wasDown = false;
    uint32_t lastMove = 0;
    int emptyReads = 0;
    bool homeDown = false; int homeMiss = 0;
    for (;;) {
        // read the point registers directly: the INT line pulses on every report cycle and
        // would look like a finger lifting and landing again
        uint8_t n = drv_.getPoint(x, y, 1);
        if (homeSeen) { homeSeen = false; homeMiss = 0; if (!homeDown) { homeDown = true; buttons.homeTouched(); } }   // one event per touch of the key
        else if (homeDown && ++homeMiss >= 4) homeDown = false;
        if (n > 0 && display.landscape()) { int16_t px = x[0], py = y[0]; x[0] = py; y[0] = display.height() - 1 - px; }   // panel reports portrait coordinates
        bool nowDown;
        if (n > 0) { emptyReads = 0; nowDown = true; }
        else { emptyReads++; nowDown = wasDown && emptyReads < 4; }   // release only after ~50 ms without a point
        uint32_t t = millis();
        if (nowDown) {
            bool moved = (abs(x[0] - lastX_) > 3 || abs(y[0] - lastY_) > 3);
            lastX_ = x[0]; lastY_ = y[0];
            if (!wasDown || (moved && t - lastMove > 40)) {
                TouchEvent ev = { x[0], y[0], true, t };
                xQueueSend(q_, &ev, 0);
                lastMove = t;
                if (!wasDown) Log.printf("[touch] down %d,%d\n", x[0], y[0]);
            }
        } else if (wasDown) {
            TouchEvent ev = { lastX_, lastY_, false, t };
            xQueueSend(q_, &ev, 0);
            Log.printf("[touch] up %d,%d\n", (int)lastX_, (int)lastY_);
        }
        down_ = nowDown; wasDown = nowDown;
        buttons.sample();
        vTaskDelay(pdMS_TO_TICKS(nowDown ? 12 : 20));
    }
}

bool Touch::pop(TouchEvent &ev) { return q_ && xQueueReceive(q_, &ev, 0) == pdTRUE; }
}
