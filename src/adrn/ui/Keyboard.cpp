#include "Keyboard.h"
LV_FONT_DECLARE(adrn_kb32);

namespace adrn {
#define K LV_BTNMATRIX_CTRL_NO_REPEAT
#define W(n) ((lv_btnmatrix_ctrl_t)(K | (n)))

static const char *lowerMap[] = {
    "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
    "a", "s", "d", "f", "g", "h", "j", "k", "l", LV_SYMBOL_OK, "\n",
    "ABC", "z", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, "\n",
    "1#", ",", "space", ".", LV_SYMBOL_NEW_LINE, ""
};
static const char *upperMap[] = {
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
    "A", "S", "D", "F", "G", "H", "J", "K", "L", LV_SYMBOL_OK, "\n",
    "abc", "Z", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n",
    "1#", ",", "space", ".", LV_SYMBOL_NEW_LINE, ""
};
// only ASCII symbols: the built-in font has no glyphs for currency or typographic marks
static const char *numMap[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "-", "/", ":", ";", "(", ")", "$", "&", "@", LV_SYMBOL_OK, "\n",
    "=/<", "\"", "'", "?", "!", "*", "+", "=", LV_SYMBOL_BACKSPACE, "\n",
    "abc", ",", "space", ".", LV_SYMBOL_NEW_LINE, ""
};
static const char *symMap[] = {
    "[", "]", "{", "}", "#", "%", "^", "_", "~", "`", "\n",
    "<", ">", "|", "\\", "$", "&", "@", "*", "+", LV_SYMBOL_OK, "\n",
    "more", "\"", "'", "?", "!", "=", "-", "/", LV_SYMBOL_BACKSPACE, "\n",
    "abc", ",", "space", ".", LV_SYMBOL_NEW_LINE, ""
};
// extra pages (custom font adrn_kb32 has these glyphs)
static const char *moreMap[] = {
    "°", "±", "×", "÷", "≠", "≈", "≤", "≥", "∞", "√", "\n",
    "€", "£", "¥", "¢", "©", "®", "™", "§", "¶", LV_SYMBOL_OK, "\n",
    "áé", "•", "…", "–", "—", "“", "”", "‘", LV_SYMBOL_BACKSPACE, "\n",
    "abc", "←", "space", "→", LV_SYMBOL_NEW_LINE, ""
};
static const char *accentMap[] = {
    "á", "é", "í", "ó", "ú", "à", "è", "ì", "ò", "ù", "\n",
    "â", "ê", "î", "ô", "û", "ä", "ë", "ï", "ö", LV_SYMBOL_OK, "\n",
    "more", "ü", "ñ", "ç", "ß", "ø", "å", "æ", LV_SYMBOL_BACKSPACE, "\n",
    "abc", "¿", "space", "¡", LV_SYMBOL_NEW_LINE, ""
};

// relative widths per row (LVGL allows 1..7); the bottom row is symmetric so the space bar is centred
static const lv_btnmatrix_ctrl_t rowsCtrl[] = {
    W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2),
    W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2),
    W(3), W(2), W(2), W(2), W(2), W(2), W(2), W(2), (lv_btnmatrix_ctrl_t)3,   // backspace may repeat
    W(3), W(2), W(7), W(2), W(3)
};

void applyAdrnKeyboardMaps(lv_obj_t *kb) {
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_LOWER, lowerMap, rowsCtrl);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_UPPER, upperMap, rowsCtrl);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_NUMBER, numMap, rowsCtrl);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_SPECIAL, symMap, rowsCtrl);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_USER_1, moreMap, rowsCtrl);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_USER_2, accentMap, rowsCtrl);
    lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER);
}
}

namespace adrn {
// Replaces LVGL's default keyboard handler so "space" and "=/<" keys work; everything else is passed on.
void adrnKeyboardEvent(lv_event_t *e) {
    if (lv_event_get_code(e) != LV_EVENT_VALUE_CHANGED) return;   // the default handler must only ever see key events
    lv_obj_t *kb = lv_event_get_target(e);
    uint16_t id = lv_btnmatrix_get_selected_btn(kb);
    const char *txt = id == LV_BTNMATRIX_BTN_NONE ? nullptr : lv_btnmatrix_get_btn_text(kb, id);
    if (txt && strcmp(txt, "space") == 0) { lv_obj_t *ta = lv_keyboard_get_textarea(kb); if (ta) lv_textarea_add_char(ta, ' '); return; }
    if (txt && strcmp(txt, "=/<") == 0) { lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_SPECIAL); return; }
    if (txt && strcmp(txt, "more") == 0) { lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_USER_1); return; }
    if (txt && strcmp(txt, "áé") == 0) { lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_USER_2); return; }
    lv_keyboard_def_event_cb(e);
}
void installAdrnKeyboard(lv_obj_t *kb) {
    lv_obj_remove_event_cb(kb, lv_keyboard_def_event_cb);
    lv_obj_add_event_cb(kb, adrnKeyboardEvent, LV_EVENT_VALUE_CHANGED, nullptr);
    applyAdrnKeyboardMaps(kb);
}
}

namespace adrn {
// Finger-friendly styling: full frame width, 3 px gaps, big glyphs, inverted pressed key.
// Keys end up ~48 px wide (the 10-column limit of QWERTY on this panel) and ~105 px tall.
void styleAdrnKeyboard(lv_obj_t *kb, int frameWidth, int contentPad) {
    lv_obj_set_size(kb, frameWidth, 430);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, contentPad);       // bleed over the content padding
    lv_obj_set_style_pad_all(kb, 2, 0);
    lv_obj_set_style_pad_gap(kb, 3, 0);
    lv_obj_set_style_radius(kb, 0, 0);
    lv_obj_set_style_border_width(kb, 0, 0);
    lv_obj_set_style_text_font(kb, &adrn_kb32, 0);
    lv_obj_set_style_bg_color(kb, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, lv_color_black(), LV_PART_ITEMS);
    lv_obj_set_style_border_width(kb, 2, LV_PART_ITEMS);
    lv_obj_set_style_border_color(kb, lv_color_black(), LV_PART_ITEMS);
    lv_obj_set_style_radius(kb, 6, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, lv_color_black(), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_text_color(kb, lv_color_white(), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(kb, lv_color_white(), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(kb, lv_color_black(), LV_PART_ITEMS | LV_STATE_CHECKED);
}
}
