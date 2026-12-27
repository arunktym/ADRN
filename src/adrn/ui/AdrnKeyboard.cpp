#include "AdrnKeyboard.h"
#include "Shell.h"
#include "LvglPort.h"
#include "../hal/Display.h"
#include "dict_en.h"
#include <SD.h>
#include <vector>
#include <algorithm>

LV_FONT_DECLARE(adrn_kb32);

namespace adrn {
#define K LV_BTNMATRIX_CTRL_NO_REPEAT
#define W(n) ((lv_btnmatrix_ctrl_t)(K | (n)))

// five rows: digits, then qwerty
static const char *lowerMap[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
    "a", "s", "d", "f", "g", "h", "j", "k", "l", LV_SYMBOL_OK, "\n",
    "ABC", "z", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, "\n",
    "1#", ",", "space", ".", LV_SYMBOL_NEW_LINE, ""
};
static const char *upperMap[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
    "A", "S", "D", "F", "G", "H", "J", "K", "L", LV_SYMBOL_OK, "\n",
    "abc", "Z", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n",
    "1#", ",", "space", ".", LV_SYMBOL_NEW_LINE, ""
};
static const char *numMap[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "-", "/", ":", ";", "(", ")", "$", "&", "@", "\"", "\n",
    "%", "^", "*", "+", "=", "_", "#", "'", "!", LV_SYMBOL_OK, "\n",
    "=/<", "[", "]", "{", "}", "<", ">", "?", LV_SYMBOL_BACKSPACE, "\n",
    "abc", ",", "space", ".", LV_SYMBOL_NEW_LINE, ""
};
static const char *symMap[] = {
    "°", "±", "×", "÷", "≠", "≈", "≤", "≥", "∞", "√", "\n",
    "€", "£", "¥", "¢", "©", "®", "™", "§", "¶", "~", "\n",
    "•", "…", "–", "—", "“", "”", "‘", "’", "`", LV_SYMBOL_OK, "\n",
    "áé", "←", "→", "↑", "↓", "|", "\\", "¿", LV_SYMBOL_BACKSPACE, "\n",
    "abc", "1#", "space", "¡", LV_SYMBOL_NEW_LINE, ""
};
static const char *accentMap[] = {
    "á", "é", "í", "ó", "ú", "à", "è", "ì", "ò", "ù", "\n",
    "â", "ê", "î", "ô", "û", "ä", "ë", "ï", "ö", "ü", "\n",
    "ñ", "ç", "ß", "ø", "å", "æ", "œ", "ÿ", "ã", LV_SYMBOL_OK, "\n",
    "=/<", "Á", "É", "Í", "Ó", "Ú", "Ñ", "Ç", LV_SYMBOL_BACKSPACE, "\n",
    "abc", "1#", "space", ".", LV_SYMBOL_NEW_LINE, ""
};
static const lv_btnmatrix_ctrl_t ctrl[] = {
    W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2),
    W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2),
    W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2), W(2),
    W(3), W(2), W(2), W(2), W(2), W(2), W(2), W(2), (lv_btnmatrix_ctrl_t)3,
    W(3), W(2), W(7), W(2), W(3)
};

// long-press alternates
struct Alt { const char *key; const char *alts; };
static const Alt ALTS[] = {
    { "a", "à á â ä ã å æ" }, { "e", "è é ê ë €" }, { "i", "ì í î ï" }, { "o", "ò ó ô ö õ ø œ" }, { "u", "ù ú û ü" },
    { "c", "ç ©" }, { "n", "ñ" }, { "s", "ß §" }, { "y", "ÿ ¥" },
    { "A", "À Á Â Ä Ã Å Æ" }, { "E", "È É Ê Ë" }, { "I", "Ì Í Î Ï" }, { "O", "Ò Ó Ô Ö Õ Ø" }, { "U", "Ù Ú Û Ü" }, { "C", "Ç" }, { "N", "Ñ" },
    { ".", ", ? ! : ; …" }, { ",", "; : ' \"" }, { "-", "– — _" }, { "$", "€ £ ¥ ¢" }, { "'", "‘ ’ \"" }, { "\"", "“ ” «" },
    { "1", "¹ ½" }, { "2", "² ¼" }, { "3", "³ ¾" }, { "0", "° ∞" },
};

// ---- state ----
static lv_obj_t *box = nullptr, *kb = nullptr, *bar = nullptr, *altPop = nullptr, *ta = nullptr;
static lv_obj_t *sugBtn[3] = { nullptr, nullptr, nullptr };
static std::function<void(bool)> doneCb;
static bool capsLock = false, autoShifted = false, suppressNext = false;
static uint32_t lastShiftTap = 0, lastSpace = 0;
static std::vector<String> userWords;
static bool userLoaded = false;

static void loadUserWords() {
    if (userLoaded) return; userLoaded = true;
    File f = SD.open("/adrn/dict/user.txt");
    if (!f) return;
    while (f.available() && userWords.size() < 3000) { String w = f.readStringUntil('\n'); w.trim(); if (w.length()) userWords.push_back(w); }
    f.close();
}
static bool inDict(const String &w) {
    for (int i = 0; i < DICT_EN_COUNT; i++) if (w == DICT_EN[i]) return true;
    for (auto &u : userWords) if (u == w) return true;
    return false;
}
static void learnWord(const String &w) {
    if (w.length() < 3 || w.length() > 24) return;
    for (size_t i = 0; i < w.length(); i++) if (!isalpha((unsigned char)w[i])) return;
    String lw = w; lw.toLowerCase();
    if (inDict(lw)) return;
    userWords.push_back(lw);
    if (!SD.exists("/adrn/dict")) SD.mkdir("/adrn/dict");
    File f = SD.open("/adrn/dict/user.txt", FILE_APPEND); if (f) { f.println(lw); f.close(); }
}

// current word before the cursor
static String currentWord(uint32_t *startByte = nullptr) {
    if (!ta) return "";
    const char *txt = lv_textarea_get_text(ta);
    uint32_t cur = lv_textarea_get_cursor_pos(ta);          // in characters
    uint32_t byte = _lv_txt_encoded_get_byte_id(txt, cur);
    uint32_t s = byte;
    while (s > 0) { char c = txt[s - 1]; if (c == ' ' || c == '\n' || c == '\t') break; s--; }
    if (startByte) *startByte = s;
    return String(txt + s).substring(0, byte - s);
}
static void setSuggestions(const char *a, const char *b, const char *c) {
    const char *v[3] = { a, b, c };
    for (int i = 0; i < 3; i++) {
        if (!sugBtn[i]) continue;
        lv_obj_t *l = lv_obj_get_child(sugBtn[i], 0);
        const char *cur = lv_label_get_text(l);
        if (strcmp(cur, v[i] ? v[i] : "")) lv_label_set_text(l, v[i] ? v[i] : "");
        lv_obj_set_style_border_width(sugBtn[i], (v[i] && v[i][0]) ? 2 : 0, 0);
    }
}
static String sugText[3];
static void updateSuggestions() {
    String w = currentWord(); 
    if (w.length() < 1) { setSuggestions("", "", ""); return; }
    String lw = w; lw.toLowerCase();
    int n = 0; sugText[0] = sugText[1] = sugText[2] = "";
    bool upperFirst = isupper((unsigned char)w[0]);
    for (auto &u : userWords) { if (n < 3 && u.startsWith(lw) && u != lw) sugText[n++] = u; }
    for (int i = 0; i < DICT_EN_COUNT && n < 3; i++) {
        if (strncmp(DICT_EN[i], lw.c_str(), lw.length()) == 0 && lw != DICT_EN[i]) {
            bool dup = false; for (int j = 0; j < n; j++) if (sugText[j] == DICT_EN[i]) dup = true;
            if (!dup) sugText[n++] = DICT_EN[i];
        }
    }
    for (int i = 0; i < n; i++) if (upperFirst && sugText[i].length()) sugText[i][0] = toupper(sugText[i][0]);
    setSuggestions(sugText[0].c_str(), sugText[1].c_str(), sugText[2].c_str());
}
static void applyAutoShift() {
    if (!kb || !ta || capsLock) return;
    lv_keyboard_mode_t m = lv_keyboard_get_mode(kb);
    if (m != LV_KEYBOARD_MODE_TEXT_LOWER && m != LV_KEYBOARD_MODE_TEXT_UPPER) return;
    const char *txt = lv_textarea_get_text(ta);
    uint32_t byte = _lv_txt_encoded_get_byte_id(txt, lv_textarea_get_cursor_pos(ta));
    bool start = (byte == 0);
    if (!start) {
        int i = byte - 1; while (i >= 0 && txt[i] == ' ') i--;
        start = (i < 0) || txt[i] == '\n' || txt[i] == '.' || txt[i] == '?' || txt[i] == '!';
        if (i >= 0 && txt[i] != '\n' && byte - 1 == (uint32_t)i) start = false;   // need a space after the period
    }
    if (start && m == LV_KEYBOARD_MODE_TEXT_LOWER) { lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_UPPER); autoShifted = true; }
    else if (!start && m == LV_KEYBOARD_MODE_TEXT_UPPER && autoShifted) { lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER); autoShifted = false; }
}
static void afterInsert() { updateSuggestions(); applyAutoShift(); }

static void deleteWord() {
    if (!ta) return;
    const char *txt = lv_textarea_get_text(ta);
    uint32_t cur = lv_textarea_get_cursor_pos(ta);
    uint32_t byte = _lv_txt_encoded_get_byte_id(txt, cur);
    uint32_t s = byte;
    while (s > 0 && txt[s - 1] == ' ') s--;
    while (s > 0 && txt[s - 1] != ' ' && txt[s - 1] != '\n') s--;
    uint32_t chars = _lv_txt_get_encoded_length(String(txt + s).substring(0, byte - s).c_str());
    for (uint32_t i = 0; i < chars; i++) lv_textarea_del_char(ta);
    afterInsert();
}

static void closeAlt() { if (altPop) { lv_obj_del(altPop); altPop = nullptr; } }
static void altPick(lv_event_t *e) {
    const char *t = lv_label_get_text(lv_obj_get_child(lv_event_get_target(e), 0));
    if (ta) lv_textarea_add_text(ta, t);
    closeAlt(); suppressNext = true; afterInsert();
}
static void showAlternates(const char *alts) {
    closeAlt();
    altPop = lv_obj_create(lv_layer_top());
    lv_obj_set_style_pad_all(altPop, 6, 0); lv_obj_set_style_pad_gap(altPop, 6, 0);
    lv_obj_set_style_border_width(altPop, 3, 0); lv_obj_set_style_radius(altPop, 10, 0);
    lv_obj_set_flex_flow(altPop, LV_FLEX_FLOW_ROW);
    lv_obj_set_size(altPop, LV_SIZE_CONTENT, 100);
    String s = alts; int start = 0;
    while (start < (int)s.length()) {
        int sp = s.indexOf(' ', start); if (sp < 0) sp = s.length();
        String one = s.substring(start, sp); start = sp + 1;
        lv_obj_t *b = lv_btn_create(altPop); lv_obj_set_size(b, 70, 84);
        lv_obj_set_style_text_font(b, &adrn_kb32, 0);
        lv_obj_add_event_cb(b, altPick, LV_EVENT_CLICKED, nullptr);
        lv_obj_t *l = lv_label_create(b); lv_label_set_text(l, one.c_str()); lv_obj_center(l);
    }
    lv_obj_update_layout(altPop);
    lv_obj_align_to(altPop, kb, LV_ALIGN_OUT_TOP_MID, 0, -8);
}

static void sugClick(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!ta || sugText[i].isEmpty()) return;
    uint32_t s; String w = currentWord(&s);
    uint32_t chars = _lv_txt_get_encoded_length(w.c_str());
    for (uint32_t k = 0; k < chars; k++) lv_textarea_del_char(ta);
    lv_textarea_add_text(ta, sugText[i].c_str());
    lv_textarea_add_char(ta, ' ');
    afterInsert();
}

static void kbEvent(lv_event_t *e) {
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_LONG_PRESSED) {
        uint16_t id = lv_btnmatrix_get_selected_btn(kb);
        const char *txt = id == LV_BTNMATRIX_BTN_NONE ? nullptr : lv_btnmatrix_get_btn_text(kb, id);
        if (!txt) return;
        if (strcmp(txt, LV_SYMBOL_BACKSPACE) == 0) { deleteWord(); suppressNext = true; return; }
        for (auto &a : ALTS) if (strcmp(a.key, txt) == 0) { showAlternates(a.alts); return; }
        return;
    }
    if (code == LV_EVENT_GESTURE) {
        if (lv_indev_get_gesture_dir(lv_indev_get_act()) == LV_DIR_LEFT) { deleteWord(); suppressNext = true; }
        return;
    }
    if (code != LV_EVENT_VALUE_CHANGED) return;
    if (suppressNext) { suppressNext = false; return; }
    uint16_t id = lv_btnmatrix_get_selected_btn(kb);
    const char *txt = id == LV_BTNMATRIX_BTN_NONE ? nullptr : lv_btnmatrix_get_btn_text(kb, id);
    if (!txt) return;
    uint32_t now = millis();
    if (strcmp(txt, "space") == 0) {
        // double space -> period
        const char *t = lv_textarea_get_text(ta); uint32_t byte = _lv_txt_encoded_get_byte_id(t, lv_textarea_get_cursor_pos(ta));
        if (now - lastSpace < 500 && byte >= 2 && t[byte - 1] == ' ' && isalnum((unsigned char)t[byte - 2])) { lv_textarea_del_char(ta); lv_textarea_add_text(ta, ". "); }
        else {
            uint32_t s; String w = currentWord(&s); learnWord(w);
            lv_textarea_add_char(ta, ' ');
        }
        lastSpace = now; afterInsert(); return;
    }
    if (strcmp(txt, "=/<") == 0) { lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_SPECIAL); return; }
    if (strcmp(txt, "áé") == 0) { lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_USER_1); return; }
    if (strcmp(txt, "ABC") == 0) {
        if (now - lastShiftTap < 600) { capsLock = true; lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_UPPER); lv_btnmatrix_set_btn_ctrl(kb, id, LV_BTNMATRIX_CTRL_CHECKED); }
        else { lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_UPPER); autoShifted = false; }
        lastShiftTap = now; return;
    }
    if (strcmp(txt, "abc") == 0) { capsLock = false; autoShifted = false; lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER); return; }
    if (strcmp(txt, "1#") == 0) { lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_NUMBER); return; }
    if (strcmp(txt, LV_SYMBOL_OK) == 0) { uint32_t s; learnWord(currentWord(&s)); auto cb = doneCb; AdrnKeyboard::destroy(); if (cb) cb(true); return; }
    if (strcmp(txt, LV_SYMBOL_CLOSE) == 0) { auto cb = doneCb; AdrnKeyboard::destroy(); if (cb) cb(false); return; }
    if (strcmp(txt, LV_SYMBOL_BACKSPACE) == 0) { lv_textarea_del_char(ta); afterInsert(); return; }
    if (strcmp(txt, LV_SYMBOL_NEW_LINE) == 0) { uint32_t s; learnWord(currentWord(&s)); lv_textarea_add_char(ta, '\n'); afterInsert(); return; }
    // ordinary character
    lv_textarea_add_text(ta, txt);
    if (lv_keyboard_get_mode(kb) == LV_KEYBOARD_MODE_TEXT_UPPER && !capsLock) { lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER); autoShifted = false; }
    afterInsert();
}

// landscape (frame under 700 px tall): no suggestion bar and shorter keys, so the text being typed stays visible
static bool compactKb() { return shell.frameHeight() < 700; }
int AdrnKeyboard::keysHeight() { return compactKb() ? 250 : 440; }
int AdrnKeyboard::height() { return compactKb() ? keysHeight() : 60 + keysHeight(); }
// The keyboard box is a child of the page: when the page is cleaned first, the box is already gone.
static void forgetKeyboard(lv_event_t *e) {
    if (lv_event_get_target(e) != box) return;
    box = kb = bar = nullptr; ta = nullptr; doneCb = nullptr;
    for (auto &b : sugBtn) b = nullptr;
}
lv_obj_t *AdrnKeyboard::create(lv_obj_t *parent, lv_obj_t *textarea, int frameWidth, int contentPad, std::function<void(bool)> done) {
    destroy();
    loadUserWords();
    ta = textarea; doneCb = done; capsLock = false; autoShifted = false; suppressNext = false;
    box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, frameWidth, height());
    lv_obj_align(box, LV_ALIGN_BOTTOM_MID, 0, contentPad);
    // suggestion bar (portrait only)
    if (!compactKb()) {
    bar = lv_obj_create(box); lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, lv_pct(100), 56); lv_obj_set_pos(bar, 0, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW); lv_obj_set_style_pad_gap(bar, 4, 0);
    // hide-keyboard button at the left of the suggestion bar
    lv_obj_t *hide = lv_btn_create(bar); lv_obj_set_size(hide, 64, 52);
    lv_obj_set_style_radius(hide, 6, 0); lv_obj_set_style_border_width(hide, 2, 0); lv_obj_set_style_border_color(hide, lv_color_black(), 0);
    lv_obj_set_style_bg_color(hide, lv_color_white(), 0); lv_obj_set_style_text_color(hide, lv_color_black(), 0);
    lv_obj_add_event_cb(hide, [](lv_event_t *) { auto cb = doneCb; AdrnKeyboard::destroy(); if (cb) cb(false); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *hl = lv_label_create(hide); lv_label_set_text(hl, LV_SYMBOL_KEYBOARD LV_SYMBOL_DOWN); lv_obj_center(hl);
    for (int i = 0; i < 3; i++) {
        sugBtn[i] = lv_btn_create(bar); lv_obj_set_size(sugBtn[i], (frameWidth - 64 - 16) / 3, 52);
        lv_obj_set_style_radius(sugBtn[i], 6, 0); lv_obj_set_style_bg_color(sugBtn[i], lv_color_white(), 0);
        lv_obj_set_style_bg_color(sugBtn[i], lv_color_white(), LV_STATE_PRESSED);
        lv_obj_set_style_text_color(sugBtn[i], lv_color_black(), 0); lv_obj_set_style_text_color(sugBtn[i], lv_color_black(), LV_STATE_PRESSED);
        lv_obj_set_style_border_width(sugBtn[i], 2, 0); lv_obj_set_style_border_color(sugBtn[i], lv_color_black(), 0);
        lv_obj_add_event_cb(sugBtn[i], sugClick, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *l = lv_label_create(sugBtn[i]); lv_label_set_text(l, ""); lv_obj_set_style_text_font(l, &lv_font_montserrat_24, 0); lv_obj_center(l);
    }
    }
    // keys
    kb = lv_keyboard_create(box);
    lv_obj_remove_event_cb(kb, lv_keyboard_def_event_cb);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_LOWER, lowerMap, ctrl);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_UPPER, upperMap, ctrl);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_NUMBER, numMap, ctrl);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_SPECIAL, symMap, ctrl);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_USER_1, accentMap, ctrl);
    lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_keyboard_set_textarea(kb, nullptr);              // we insert ourselves
    lv_obj_set_size(kb, frameWidth, keysHeight()); lv_obj_align(kb, LV_ALIGN_TOP_LEFT, 0, compactKb() ? 0 : 60);
    lv_obj_set_style_pad_all(kb, 2, 0); lv_obj_set_style_pad_gap(kb, 3, 0);
    lv_obj_set_style_radius(kb, 0, 0); lv_obj_set_style_border_width(kb, 0, 0);
    lv_obj_set_style_text_font(kb, &adrn_kb32, 0);
    lv_obj_set_style_bg_color(kb, lv_color_white(), LV_PART_ITEMS); lv_obj_set_style_text_color(kb, lv_color_black(), LV_PART_ITEMS);
    lv_obj_set_style_border_width(kb, 2, LV_PART_ITEMS); lv_obj_set_style_border_color(kb, lv_color_black(), LV_PART_ITEMS);
    lv_obj_set_style_radius(kb, 6, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, lv_color_black(), LV_PART_ITEMS | LV_STATE_PRESSED); lv_obj_set_style_text_color(kb, lv_color_white(), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(kb, lv_color_black(), LV_PART_ITEMS | LV_STATE_CHECKED); lv_obj_set_style_text_color(kb, lv_color_white(), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_add_event_cb(kb, kbEvent, LV_EVENT_ALL, nullptr);
    lv_obj_set_style_anim_time(ta, 0, LV_PART_CURSOR);
    lv_textarea_set_password_show_time(ta, 0);
    lv_obj_add_event_cb(box, forgetKeyboard, LV_EVENT_DELETE, nullptr);
    applyAutoShift();
    updateSuggestions();
    return box;
}

void AdrnKeyboard::destroy() {
    closeAlt();
    if (box) { lv_obj_t *b = box; box = nullptr; lv_obj_del(b); }
    box = kb = bar = nullptr; ta = nullptr; doneCb = nullptr;
    for (auto &b : sugBtn) b = nullptr;
}

static lv_obj_t *targetTa() {
    if (ta) return ta;
    lv_obj_t *f = lv_group_get_focused(lv_group_get_default());
    return (f && lv_obj_check_type(f, &lv_textarea_class)) ? f : nullptr;
}
void AdrnKeyboard::externalChar(uint32_t ch) {
    if (!targetTa()) { return; }
    if (!ta) { lv_textarea_add_char(targetTa(), ch); return; }
    if (ch == ' ') { uint32_t s; learnWord(currentWord(&s)); }
    lv_textarea_add_char(ta, ch); afterInsert();
}
void AdrnKeyboard::externalKey(uint32_t key) {
    if (!ta) return;
    switch (key) {
        case LV_KEY_BACKSPACE: lv_textarea_del_char(ta); break;
        case LV_KEY_DEL: lv_textarea_del_char_forward(ta); break;
        case LV_KEY_LEFT: lv_textarea_cursor_left(ta); break;
        case LV_KEY_RIGHT: lv_textarea_cursor_right(ta); break;
        case LV_KEY_UP: lv_textarea_cursor_up(ta); break;
        case LV_KEY_DOWN: lv_textarea_cursor_down(ta); break;
        case LV_KEY_ENTER: { uint32_t s; learnWord(currentWord(&s)); if (lv_textarea_get_one_line(ta)) { auto cb = doneCb; destroy(); if (cb) cb(true); return; } lv_textarea_add_char(ta, '\n'); break; }
        case LV_KEY_ESC: { auto cb = doneCb; destroy(); if (cb) cb(false); return; }
        default: return;
    }
    afterInsert();
}
}
