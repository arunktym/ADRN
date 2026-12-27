// E-paper display: epdiy v7 board (TPS65185 + PCA9535), ED047TC1 panel.
#pragma once
#include <Arduino.h>
#include "epdiy.h"
#include "epd_highlevel.h"

namespace adrn {

enum class Refresh { Fast, Normal, Clean };   // DU, GL16, GC16 with white flash

class Display {
public:
    bool begin();
    int width() const { return epd_rotated_display_width(); }
    int height() const { return epd_rotated_display_height(); }
    uint8_t *framebuffer() { return epd_hl_get_framebuffer(&hl_); }

    // Push the 4bpp rotated image (width x height, one nibble per pixel) and refresh the
    // bounding box that changed. mode defaults to the configured policy.
    // Copy a rectangle (rotated coordinates) of a 4bpp rotated image into the native framebuffer.
    void blit(const uint8_t *img4bpp, EpdRect rect);
    void update(EpdRect area, Refresh mode);
    void clear();                 // hardware white clear with flashing, removes ghosting
    void dumpFramebuffer();     // hex dump of the native 4bpp framebuffer over serial, for screenshots
    void fullClean();             // clear + redraw current framebuffer with GC16

    float temperature();          // real panel thermistor, read while powered
    void setPolicy(Refresh normal) { policy_ = normal; }
    Refresh policy() const { return policy_; }
    int partialCount() const { return partials_; }
    void setCleanEvery(int n) { cleanEvery_ = n; }
    void powerOff();              // panel power rails off now (before sleep)
    void tick();                  // call from the loop: switches the rails off a second after the last update
    // While held, the UI keeps drawing into its buffer but no panel refresh runs. Set during SD card
    // uploads: a refresh during a card write makes the card reject the block (token error 0x33).
    void hold(bool h) { held_ = h; }
    bool landscape() const { return landscape_; }
    static bool landscapeSetting();            // NVS adrn/landscape
    static void setLandscape(bool on);
    bool held() const { return held_; }

private:
    EpdiyHighlevelState hl_{};
    Refresh policy_ = Refresh::Normal;
    int partials_ = 0;
    int cleanEvery_ = 40;
    float lastTemp_ = 22.0f;
    int tempAge_ = 1000;
    bool held_ = false;
    bool powered_ = false;
    uint32_t lastUseMs_ = 0;
    void railsOn();
    void railsIdle();
    bool landscape_ = false;
    enum EpdDrawMode toMode(Refresh r);
};

extern Display display;
}
