#include "Buttons.h"
#include "board_pins.h"
#include "Log.h"
extern "C" {
#include "board/pca9555.h"
}

namespace adrn {
Buttons buttons;

// ISR records exact press/release times; poll() turns them into events.
static volatile uint32_t bootPressAt = 0, bootReleaseAt = 0;
static volatile bool bootIsDown = false, bootEdge = false;
static void IRAM_ATTR bootIsr() {
    bool down = digitalRead(PIN_BOOT_BTN) == LOW;
    uint32_t now = millis();
    if (down && !bootIsDown) { bootPressAt = now; bootIsDown = true; bootEdge = true; }
    else if (!down && bootIsDown) { bootReleaseAt = now; bootIsDown = false; bootEdge = true; }
}

void Buttons::begin() {
    pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
    pinMode(PIN_PCA9535_INT, INPUT_PULLUP);
    attachInterrupt(PIN_BOOT_BTN, bootIsr, CHANGE);
}
bool Buttons::bootDown() { return bootIsDown; }
bool Buttons::sideDown() { return !(pca9555_read_input(ADRN_I2C_PORT, 1) & PCA_P1_BUTTON); }

void Buttons::poll() {
    uint32_t now = millis();
    static bool checked = false;   // one-off, after the display driver has set up the expander: the side key (P1.2) must be an input
    if (!checked) { checked = true; uint8_t cfg = pca9555_read_config(ADRN_I2C_PORT, 1); if (!(cfg & PCA_P1_BUTTON)) { pca9555_set_config(ADRN_I2C_PORT, cfg | PCA_P1_BUTTON, 1); Log.println("[btn] side key pin set to input"); } }
    static bool longFired = false;
    if (bootIsDown && !longFired && now - bootPressAt > LONG_MS) { longFired = true; if (cb_) cb_(Btn::Boot, BtnEvent::LongPress); }
    if (bootEdge && !bootIsDown) {
        bootEdge = false;
        uint32_t held = bootReleaseAt - bootPressAt;
        if (!longFired && held > 30 && held < LONG_MS && cb_) { Log.println("[btn] BOOT click"); cb_(Btn::Boot, BtnEvent::Click); }
        longFired = false;
    }
    if (bootEdge && bootIsDown) bootEdge = false;

    if (digitalRead(PIN_PCA9535_INT) == LOW || now - lastPcaPoll_ > 50 || side_.down) {
        lastPcaPoll_ = now;
        bool down = sideDown();
        if (down && !side_.down) { side_.down = true; side_.since = now; side_.longFired = false; }
        else if (down && side_.down && !side_.longFired && now - side_.since > LONG_MS) { side_.longFired = true; if (cb_) cb_(Btn::Side, BtnEvent::LongPress); }
        else if (!down && side_.down) { side_.down = false; if (!side_.longFired && now - side_.since > 30 && cb_) { Log.println("[btn] side click"); cb_(Btn::Side, BtnEvent::Click); } }
    }
}
}
