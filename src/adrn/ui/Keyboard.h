// Phone-style keyboard maps for lv_keyboard: four rows, large keys, no key repeat.
#pragma once
#include <lvgl.h>
namespace adrn {
void applyAdrnKeyboardMaps(lv_obj_t *kb);
void installAdrnKeyboard(lv_obj_t *kb);   // maps + event handler (space, symbol page)
void styleAdrnKeyboard(lv_obj_t *kb, int frameWidth, int contentPad);
}
