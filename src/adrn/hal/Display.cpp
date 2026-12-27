#include "Log.h"
#include "Display.h"
#include <Preferences.h>
#include <Wire.h>
#include "board_pins.h"
extern "C" {
#include "board/tps65185.h"
}

namespace adrn {
Display display;

bool Display::begin() {
    epd_init(&epd_board_v7, &ED047TC1, EPD_LUT_64K);
    epd_set_vcom(EPD_VCOM_MV);
    hl_ = epd_hl_init(EPD_BUILTIN_WAVEFORM);
    landscape_ = landscapeSetting();
    epd_set_rotation(landscape_ ? EPD_ROT_LANDSCAPE : EPD_ROT_INVERTED_PORTRAIT);
    epd_set_lcd_pixel_clock_MHz(17);
    // epdiy re-ran i2c_param_config on the shared port; re-init Wire so every I2C device answers.
    Wire.end();
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 100000);
    railsOn();
    lastTemp_ = tps_read_thermistor(ADRN_I2C_PORT);
    tempAge_ = 0;
    railsIdle();
    clear();   // multi-cycle clear erases whatever the previous firmware left on the panel
    return true;
}

enum EpdDrawMode Display::toMode(Refresh r) {
    switch (r) {
        case Refresh::Fast:  return MODE_DU;
        case Refresh::Clean: return MODE_GC16;
        default:             return MODE_GL16;
    }
}

float Display::temperature() { return lastTemp_; }

// EPD_ROT_INVERTED_PORTRAIT: native x = ry, native y = nativeH - 1 - rx
void Display::blit(const uint8_t *img, EpdRect r) {
    uint8_t *fb = framebuffer();
    const int W = width(), H = height();            // rotated 540 x 960 (portrait) or 960 x 540 (landscape)
    const int nW = epd_width(), nH = epd_height();  // native 960 x 540
    const int ipitch = (W + 1) / 2, fpitch = nW / 2;
    int x0 = max(0, r.x), y0 = max(0, r.y), x1 = min(W, r.x + r.width), y1 = min(H, r.y + r.height);
    if (landscape_) {                                // EPD_ROT_LANDSCAPE: rotated == native, straight copy
        for (int y = y0; y < y1; y++) {
            const uint8_t *src = img + y * ipitch; uint8_t *dst = fb + y * fpitch;
            int xs = x0, xe = x1;
            if (xs & 1) { dst[xs >> 1] = (dst[xs >> 1] & 0x0F) | (src[xs >> 1] & 0xF0); xs++; }
            if (xe & 1) { xe--; dst[xe >> 1] = (dst[xe >> 1] & 0xF0) | (src[xe >> 1] & 0x0F); }
            if (xe > xs) memcpy(dst + (xs >> 1), src + (xs >> 1), (xe - xs) / 2);
        }
        return;
    }
    for (int ry = y0; ry < y1; ry++) {
        const uint8_t *src = img + ry * ipitch;
        const int nx = ry;                          // constant for this source row
        const bool hi = nx & 1;
        for (int rx = x0; rx < x1; rx++) {
            uint8_t g = (rx & 1) ? (src[rx >> 1] >> 4) : (src[rx >> 1] & 0x0F);
            uint8_t *d = fb + (nH - 1 - rx) * fpitch + (nx >> 1);
            *d = hi ? ((*d & 0x0F) | (g << 4)) : ((*d & 0xF0) | g);
        }
    }
}

void Display::update(EpdRect area, Refresh mode) {
    if (area.width <= 0 || area.height <= 0) return;
    uint32_t t0 = millis();
    railsOn();
    uint32_t t1 = millis();
    if (++tempAge_ > 20) { lastTemp_ = tps_read_thermistor(ADRN_I2C_PORT); tempAge_ = 0; }
    enum EpdDrawMode m = toMode(mode);
    if (mode != Refresh::Clean && cleanEvery_ > 0 && partials_ >= cleanEvery_) {
        m = MODE_GC16; partials_ = 0;
        epd_hl_update_screen(&hl_, m, (int)lastTemp_);
    } else {
        if (mode != Refresh::Clean) partials_++; else partials_ = 0;
        epd_hl_update_area(&hl_, m, (int)lastTemp_, area);
    }
    uint32_t t2 = millis();
    railsIdle();
    Log.printf("[epd] on %u ms, draw %u ms, off %u ms\n", (unsigned)(t1 - t0), (unsigned)(t2 - t1), (unsigned)(millis() - t2));
}


void Display::clear() {
    railsOn();
    for (int i = 0; i < 6; i++) epd_push_pixels(epd_full_screen(), 12, 0);
    for (int i = 0; i < 6; i++) epd_push_pixels(epd_full_screen(), 12, 1);
    epd_push_pixels(epd_full_screen(), 12, 2);
    railsIdle();
    partials_ = 0;
}

void Display::fullClean() {
    // keep the current image, wipe the panel, redraw it with the clean waveform
    size_t n = (size_t)epd_width() / 2 * epd_height();
    uint8_t *keep = (uint8_t *)ps_malloc(n);
    if (keep) memcpy(keep, framebuffer(), n);
    clear();
    epd_hl_set_all_white(&hl_);
    railsOn();
    epd_hl_update_screen(&hl_, MODE_GC16, (int)lastTemp_);
    railsIdle();
    if (keep) { memcpy(framebuffer(), keep, n); free(keep); }
    railsOn();
    epd_hl_update_screen(&hl_, MODE_GC16, (int)lastTemp_);
    railsIdle();
    partials_ = 0;
}

// Panel supply. Bringing the rails up costs about 36 ms, which every update used to pay. They now stay up for a
// second after an update, so updates that follow each other (typing, paging, a press and the page it opens) skip it.
void Display::railsOn() { if (!powered_) { epd_poweron(); powered_ = true; } }
void Display::railsIdle() { lastUseMs_ = millis(); }
void Display::tick() { if (powered_ && millis() - lastUseMs_ > 1000) powerOff(); }
void Display::powerOff() { if (powered_) { epd_poweroff(); powered_ = false; } }
}

namespace adrn {
void Display::dumpFramebuffer() {
    const uint8_t *fb = framebuffer();
    int w = epd_width(), h = epd_height();
    Serial.setTxTimeoutMs(250);                      // half a megabyte of text: wait for the reader, do not drop
    Log.printf("\nFBDUMP %d %d %d\n", w, h, landscape_ ? 1 : 0);
    static const char HEXD[] = "0123456789abcdef";
    char line[w + 2];
    for (int y = 0; y < h; y++) {
        const uint8_t *row = fb + (size_t)y * (w / 2);
        for (int x = 0; x < w / 2; x++) { line[2 * x] = HEXD[row[x] & 0xF]; line[2 * x + 1] = HEXD[row[x] >> 4]; }
        line[w] = '\n'; line[w + 1] = 0; Serial.write((const uint8_t *)line, w + 1);   // row and newline in one write, and not into the log buffer: another task's log line cannot split it
        if ((y & 31) == 31) delay(1);
    }
    Log.println("FBEND");
    Serial.setTxTimeoutMs(5);
}
bool Display::landscapeSetting() { Preferences p; bool v = false; if (p.begin("adrn", true)) { v = p.getBool("landscape", false); p.end(); } return v; }
void Display::setLandscape(bool on) { Preferences p; if (p.begin("adrn", false)) { p.putBool("landscape", on); p.end(); } }
}
