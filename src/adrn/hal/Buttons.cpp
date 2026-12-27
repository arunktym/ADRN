#include "Buttons.h"
#include "board_pins.h"
#include "Log.h"
#include <atomic>
#include <driver/i2c.h>
extern "C" {
#include "board/pca9555.h"
}

namespace adrn {
Buttons buttons;

// ISR records exact press/release times; poll() turns them into events.
static volatile uint32_t bootPressAt = 0, bootReleaseAt = 0;
static volatile bool bootIsDown = false, bootEdge = false;
static volatile bool sideReady = false;
static void IRAM_ATTR bootIsr() {
    bool down = digitalRead(PIN_BOOT_BTN) == LOW;
    uint32_t now = millis();
    if (down && !bootIsDown) { if (bootReleaseAt && bootReleaseAt - bootPressAt > 30 && now - bootReleaseAt < 30) return; bootPressAt = now; bootIsDown = true; bootEdge = true; }   // contact bounce right after the release of a real press is not a new press (bounce on the way down must not count as that release)
    else if (!down && bootIsDown) { bootReleaseAt = now; bootIsDown = false; bootEdge = true; }
}

// Side key state, written by sample() (touch task) and read by poll() (main loop).
static volatile uint32_t sidePressAt = 0, sideSampledAt = 0;
static volatile bool sideIsDown = false;
static std::atomic<uint8_t> sideClicks{0};
static uint8_t sideLowReads = 0;
static std::atomic<bool> sideLongPending{false};
static volatile bool sampledByTask = false;
static bool readPort1(uint8_t &v);
// One reading of the side key. Only one task ever calls this: the touch task when there is one, else the main loop.
static void readSide() {
    if (!sideReady) return;                          // the expander pin is not confirmed as an input yet
    uint32_t now = millis(); sideSampledAt = now;
    uint8_t v; bool down = readPort1(v) ? !(v & PCA_P1_BUTTON) : (bool)sideIsDown;   // a failed read keeps the last state
    if (down) { if (sideLowReads < 255) sideLowReads++; if (!sideIsDown && sideLowReads >= 2) { sidePressAt = now; sideIsDown = true; } }   // two reads in a row: no glitches
    else {
        if (sideIsDown) { sideIsDown = false; uint32_t held = now - sidePressAt; if (held >= Buttons::LONG_MS) sideLongPending = true; else if (sideClicks.load() < 3) sideClicks++; }
        sideLowReads = 0;
    }
}
static std::atomic<uint8_t> homeClicks{0};
void Buttons::homeTouched() { if (homeClicks.load() < 2) homeClicks++; }
void Buttons::sample() { sampledByTask = true; readSide(); }

void Buttons::begin() {
    pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
    pinMode(PIN_PCA9535_INT, INPUT_PULLUP);
    attachInterrupt(PIN_BOOT_BTN, bootIsr, CHANGE);
}
// Input port 1 of the expander in one transaction. The library's read returns 0 when the transfer fails, which
// would look exactly like the key being held; here a failed read keeps the last known state.
static bool readPort1(uint8_t &v) {
    i2c_cmd_handle_t cmd = i2c_cmd_link_create(); if (!cmd) return false;
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (ADDR_PCA9535 << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, 1, true);
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (ADDR_PCA9535 << 1) | I2C_MASTER_READ, true);
    i2c_master_read_byte(cmd, &v, I2C_MASTER_NACK);
    i2c_master_stop(cmd);
    esp_err_t r = i2c_master_cmd_begin((i2c_port_t)ADRN_I2C_PORT, cmd, pdMS_TO_TICKS(50));
    i2c_cmd_link_delete(cmd);
    return r == ESP_OK;
}
bool Buttons::sideDown() { uint8_t v; if (!readPort1(v)) return sideIsDown; return !(v & PCA_P1_BUTTON); }

void Buttons::poll() {
    static bool checked = false;   // one-off, after the display driver has set up the expander: the side key (P1.2) must be an input
    if (!checked) { checked = true; uint8_t cfg = pca9555_read_config(ADRN_I2C_PORT, 1); if (!(cfg & PCA_P1_BUTTON)) { pca9555_set_config(ADRN_I2C_PORT, cfg | PCA_P1_BUTTON, 1); Log.println("[btn] side key pin set to input"); }  sideReady = true; }
    // The press times are written by the interrupt and by the touch task. Read the time stamp first and the clock
    // after it: the other way round, a press stamped a millisecond later reads as held for 49 days.
    static bool longFired = false;
    { uint32_t at = bootPressAt; if (bootIsDown && !longFired && (int32_t)(millis() - at) > (int32_t)LONG_MS) { longFired = true; if (cb_) cb_(Btn::Boot, BtnEvent::LongPress); } }
    if (bootEdge && !bootIsDown) {
        bootEdge = false;
        uint32_t held = bootReleaseAt - bootPressAt;
        if (!longFired && cb_) {
            if (held >= LONG_MS) cb_(Btn::Boot, BtnEvent::LongPress);        // held and released while the loop was busy
            else if (held > 30) { Log.println("[btn] BOOT click"); cb_(Btn::Boot, BtnEvent::Click); }
        }
        longFired = false;
    }
    if (bootEdge && bootIsDown) bootEdge = false;

    if (!sampledByTask) { uint32_t at = sideSampledAt; if ((int32_t)(millis() - at) > 60) readSide(); }   // no touch task (touch controller missing)
    { uint32_t at = sidePressAt; if (sideIsDown && !sideLongFired_ && (int32_t)(millis() - at) > (int32_t)LONG_MS) { sideLongFired_ = true; if (cb_) cb_(Btn::Side, BtnEvent::LongPress); } }
    if (sideLongPending.exchange(false) && !sideLongFired_ && cb_) cb_(Btn::Side, BtnEvent::LongPress);     // held and released while the loop was busy
    if (!sideIsDown) sideLongFired_ = false;
    while (homeClicks.load()) { homeClicks--; Log.println("[btn] home key"); if (cb_) cb_(Btn::Home, BtnEvent::Click); }
    while (sideClicks.load()) { sideClicks--; Log.println("[btn] side click"); if (cb_) cb_(Btn::Side, BtnEvent::Click); }
}
}
