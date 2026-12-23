// ADRN on-screen keyboard: number row, long-press alternates, word prediction with learning,
// auto-capitalisation, double-space period, caps lock, swipe-left word delete.
#pragma once
#include <lvgl.h>
#include <functional>

namespace adrn {
class AdrnKeyboard {
public:
    // Builds the keyboard (with suggestion bar) at the bottom of parent, bound to textarea.
    // done(true) on tick, done(false) on cancel. Returns the container.
    static lv_obj_t *create(lv_obj_t *parent, lv_obj_t *textarea, int frameWidth, int contentPad, std::function<void(bool)> done);
    static int height();                         // suggestion bar + keys, shorter in landscape
    static int keysHeight();
    static void destroy();
    // Insert text coming from a physical (Bluetooth) keyboard; applies the same smart rules.
    static void externalChar(uint32_t ch);
    static void externalKey(uint32_t lvKey);
    static void learnFromText(const char *text);
};
}
