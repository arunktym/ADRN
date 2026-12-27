// Display app: picture frame, ID card and sign. The panel keeps its image with the power off,
// so "Hang" renders once and deep-sleeps; the BOOT button wakes the device.
#include "Apps.h"
#include "../ui/Shell.h"
#include "../ui/LvglPort.h"
#include "../hal/Board.h"
#include "../hal/Log.h"
#include <JPEGDEC.h>
#include <SD.h>
#include <Preferences.h>

LV_FONT_DECLARE(adrn_kb32);

namespace adrn {
static lv_obj_t *buildDisplay(lv_obj_t *parent);
static void rebuild() { lv_obj_clean(shell.content()); buildDisplay(shell.content()); lvport.setRefresh(Refresh::Clean); }

// ---- JPEG -> 8-bit grey in PSRAM ----
struct Grey { uint8_t *px = nullptr; int w = 0, h = 0; };
static JPEGDEC jpg;
static Grey dec;
static int jpgDraw(JPEGDRAW *d) {
    const uint8_t *src = (const uint8_t *)d->pPixels;
    for (int y = 0; y < d->iHeight; y++) {
        int dy = d->y + y; if (dy >= dec.h) break;
        int n = d->iWidth; if (d->x + n > dec.w) n = dec.w - d->x; if (n <= 0) continue;
        memcpy(dec.px + (size_t)dy * dec.w + d->x, src + y * d->iWidth, n);
    }
    return 1;
}
static bool decodeJpeg(const String &path, int minW, int minH, Grey &out) {
    File f = SD.open(path); if (!f) return false;
    if (!jpg.open(f, jpgDraw)) { f.close(); Log.printf("[pic] not a jpeg: %s\n", path.c_str()); return false; }
    int w = jpg.getWidth(), h = jpg.getHeight(), scale = 1, opt = 0;
    if (w <= 0 || h <= 0) { jpg.close(); f.close(); Log.println("[pic] empty picture"); return false; }   // the scaling below divides by both
    if (w / 2 >= minW && h / 2 >= minH) { scale = 2; opt = JPEG_SCALE_HALF; }
    if (w / 4 >= minW && h / 4 >= minH) { scale = 4; opt = JPEG_SCALE_QUARTER; }
    if (w / 8 >= minW && h / 8 >= minH) { scale = 8; opt = JPEG_SCALE_EIGHTH; }
    if (jpg.getJPEGType() == JPEG_MODE_PROGRESSIVE) { scale = 8; opt = JPEG_SCALE_EIGHTH; }   // the decoder only produces the 1/8 image for progressive files
    if ((size_t)(w / scale) * (h / scale) > 6000000UL) { jpg.close(); f.close(); Log.println("[pic] too large"); return false; }
    dec.w = (w + scale - 1) / scale; dec.h = (h + scale - 1) / scale;
    dec.px = (uint8_t *)ps_malloc((size_t)dec.w * dec.h);
    if (!dec.px) { jpg.close(); f.close(); return false; }
    memset(dec.px, 255, (size_t)dec.w * dec.h);
    jpg.setPixelType(EIGHT_BIT_GRAYSCALE);
    uint32_t t0 = millis(); bool ok = jpg.decode(0, 0, opt); jpg.close(); f.close();
    Log.printf("[pic] %s %dx%d scale %d -> %dx%d in %lu ms ok=%d err=%d\n", path.c_str(), w, h, scale, dec.w, dec.h, millis() - t0, ok, jpg.getLastError());
    if (!ok) { free(dec.px); dec.px = nullptr; return false; }
    out = dec; dec.px = nullptr; return true;
}
// box-filter resample of src into a dw x dh buffer
static uint8_t *resample(const Grey &s, int dw, int dh) {
    if (dw <= 0 || dh <= 0 || (uint64_t)dw * dh > 6000000ULL) return nullptr;   // an extreme aspect ratio made the product wrap around
    uint8_t *d = (uint8_t *)ps_malloc((size_t)dw * dh); if (!d) return nullptr;
    for (int y = 0; y < dh; y++) {
        int sy0 = (int)((int64_t)y * s.h / dh), sy1 = (int)((int64_t)(y + 1) * s.h / dh); if (sy1 <= sy0) sy1 = sy0 + 1; if (sy1 > s.h) sy1 = s.h;
        for (int x = 0; x < dw; x++) {
            int sx0 = (int)((int64_t)x * s.w / dw), sx1 = (int)((int64_t)(x + 1) * s.w / dw); if (sx1 <= sx0) sx1 = sx0 + 1; if (sx1 > s.w) sx1 = s.w;
            uint32_t sum = 0, n = 0;
            for (int yy = sy0; yy < sy1; yy++) for (int xx = sx0; xx < sx1; xx++) { sum += s.px[(size_t)yy * s.w + xx]; n++; }
            d[(size_t)y * dw + x] = n ? sum / n : 255;
        }
        if ((y & 63) == 0) yield();
    }
    return d;
}
// Floyd-Steinberg to 16 levels, in place (values become 0..15)
static void dither(uint8_t *p, int w, int h) {
    int16_t *err = (int16_t *)ps_calloc((size_t)(w + 2) * 2, sizeof(int16_t)); if (!err) { for (size_t i = 0; i < (size_t)w * h; i++) p[i] >>= 4; return; }
    int16_t *cur = err + 1, *nxt = err + w + 3;
    for (int y = 0; y < h; y++) {
        memset(nxt - 1, 0, (w + 2) * sizeof(int16_t));
        for (int x = 0; x < w; x++) {
            int v = p[(size_t)y * w + x] + cur[x]; if (v < 0) v = 0; if (v > 255) v = 255;
            int q = (v * 15 + 127) / 255; int e = v - q * 17;
            p[(size_t)y * w + x] = q;
            cur[x + 1] += e * 7 / 16; nxt[x - 1] += e * 3 / 16; nxt[x] += e * 5 / 16; nxt[x + 1] += e / 16;
        }
        int16_t *t = cur; cur = nxt; nxt = t;
    }
    free(err);
}

// ---- picture frame ----
static bool rotateLandscape = true;
static uint8_t *pictureImg = nullptr;          // 4bpp rotated (portrait) image, W x H
static lv_timer_t *pictureTimer = nullptr;
static void leavePicture() {
    if (pictureTimer) { lv_timer_del(pictureTimer); pictureTimer = nullptr; }
    if (pictureImg) { free(pictureImg); pictureImg = nullptr; }
    lvport.setPaused(false); lvport.setTouchEnabled(true);
    lv_obj_invalidate(lv_scr_act()); lvport.requestFullClean();
}
static bool renderPicture(const String &path) {
    Grey g; const int W = display.width(), H = display.height();
    if (!decodeJpeg(path, W, H, g)) return false;
    bool rot = rotateLandscape && g.w > g.h;
    int boxW = rot ? H : W, boxH = rot ? W : H;          // fit box in the picture's own orientation
    int dw, dh;
    if ((int64_t)g.w * boxH > (int64_t)g.h * boxW) { dw = boxW; dh = (int)((int64_t)g.h * boxW / g.w); } else { dh = boxH; dw = (int)((int64_t)g.w * boxH / g.h); }
    uint8_t *s = resample(g, dw, dh); free(g.px); if (!s) return false;
    dither(s, dw, dh);
    size_t pitch = (W + 1) / 2;
    if (!pictureImg) pictureImg = (uint8_t *)ps_malloc(pitch * H);
    if (!pictureImg) { free(s); return false; }
    memset(pictureImg, 0xFF, pitch * H);
    int ox = (boxW - dw) / 2, oy = (boxH - dh) / 2;
    for (int y = 0; y < dh; y++) for (int x = 0; x < dw; x++) {
        uint8_t v = s[(size_t)y * dw + x];
        int px, py;
        if (rot) { px = W - 1 - (oy + y); py = ox + x; } else { px = ox + x; py = oy + y; }   // rotate 90 degrees clockwise
        uint8_t *b = pictureImg + (size_t)py * pitch + px / 2;
        if (px & 1) *b = (*b & 0x0F) | (v << 4); else *b = (*b & 0xF0) | v;
    }
    free(s);
    lvport.setPaused(true); lvport.setTouchEnabled(false);
    display.blit(pictureImg, EpdRect{ 0, 0, W, H });
    display.fullClean();
    return true;
}
// A picture stored as /pictures/sleep.jpg is shown while the device sleeps, in place of the sleep page.
bool displaySleepPicture() {
    static const char *PATH = "/pictures/sleep.jpg";
    return storage.mounted() && SD.exists(PATH) && renderPicture(PATH);
}
static void showPicture(const String &path, bool hang) {
    shell.toast("Rendering...", 1500); lvport.flushNow(false);
    if (!renderPicture(path)) { shell.toast("Could not open that picture (JPEG only)"); return; }
    if (hang) { delay(300); sleeper.deep(0); }
    pictureTimer = lv_timer_create([](lv_timer_t *) { TouchEvent ev; bool any = false; while (touch.pop(ev)) any = true; if (any) { leavePicture(); shell.toast("Picture closed"); } }, 150, nullptr);
}
static String pickedPath; static bool pickHang = false;
static void pickPicture(bool hang) {
    pickHang = hang;
    lv_obj_t *body = Shell::popup("Pictures on the SD card", 800);
    File d = SD.open("/pictures"); if (!d) { uiText(body, "No /pictures folder on the SD card."); return; }
    lv_obj_t *list = lv_list_create(body); lv_obj_set_size(list, lv_pct(100), lv_pct(100));
    int n = 0;
    for (File f = d.openNextFile(); f && n < 80; f = d.openNextFile()) {
        String name = f.name(); int s = name.lastIndexOf('/'); if (s >= 0) name = name.substring(s + 1);
        String l = name; l.toLowerCase();
        if (f.isDirectory() || name.startsWith(".") || !(l.endsWith(".jpg") || l.endsWith(".jpeg"))) { f.close(); continue; }
        lv_obj_t *b = lv_list_add_btn(list, LV_SYMBOL_IMAGE, name.c_str());
        lv_obj_set_user_data(b, strdup(("/pictures/" + name).c_str()));
        lv_obj_add_event_cb(b, [](lv_event_t *e) { free(lv_obj_get_user_data(lv_event_get_target(e))); }, LV_EVENT_DELETE, nullptr);
        lv_obj_add_event_cb(b, [](lv_event_t *e) { pickedPath = (const char *)lv_obj_get_user_data(lv_event_get_target(e)); Shell::closePopup(); showPicture(pickedPath, pickHang); }, LV_EVENT_CLICKED, nullptr);
        f.close(); n++;
    }
    d.close();
    if (!n) uiText(body, "No JPEG files found. Copy photos to /pictures on the SD card (or upload them in the browser), JPEG format.");
}

// ---- ID card ----
struct IdCard { String name, title, org, phone, email, note, photo = "/pictures/me.jpg"; };
static IdCard card;
static void loadCard() { Preferences p; if (!p.begin("adrn", true)) return; card.name = p.getString("id_name", ""); card.title = p.getString("id_title", ""); card.org = p.getString("id_org", ""); card.phone = p.getString("id_phone", ""); card.email = p.getString("id_email", ""); card.note = p.getString("id_note", ""); card.photo = p.getString("id_photo", "/pictures/me.jpg"); p.end(); }
static void saveCard() { Preferences p; if (!p.begin("adrn", false)) return; p.putString("id_name", card.name); p.putString("id_title", card.title); p.putString("id_org", card.org); p.putString("id_phone", card.phone); p.putString("id_email", card.email); p.putString("id_note", card.note); p.putString("id_photo", card.photo); p.end(); }
static lv_img_dsc_t photoDsc; static uint8_t *photoBuf = nullptr;
// pre-compensate the UI contrast curve so photo tones survive the flush conversion
static uint8_t compensate(uint8_t g) {
    static const uint8_t curve[16] = { 0, 0, 0, 0, 0, 0, 1, 3, 6, 10, 13, 15, 15, 15, 15, 15 };
    int want = g >> 4; for (int l = 0; l < 16; l++) if (curve[l] >= want) return l * 17; return 255;
}
static bool makePhoto(int pw, int ph) {
    Grey g; if (!decodeJpeg(card.photo, pw, ph, g)) return false;
    int dw, dh; if ((int64_t)g.w * ph > (int64_t)g.h * pw) { dh = ph; dw = (int)((int64_t)g.w * ph / g.h); } else { dw = pw; dh = (int)((int64_t)g.h * pw / g.w); }   // cover, then crop centre
    uint8_t *s = resample(g, dw, dh); free(g.px); if (!s) return false;
    if (photoBuf) free(photoBuf);
    photoBuf = (uint8_t *)ps_malloc((size_t)pw * ph * 2); if (!photoBuf) { free(s); return false; }
    int ox = (dw - pw) / 2, oy = (dh - ph) / 2;
    uint16_t *o = (uint16_t *)photoBuf;
    for (int y = 0; y < ph; y++) for (int x = 0; x < pw; x++) { uint8_t v = compensate(s[(size_t)(y + oy) * dw + x + ox]); o[y * pw + x] = lv_color_to16(lv_color_make(v, v, v)); }
    free(s);
    photoDsc.header.cf = LV_IMG_CF_TRUE_COLOR; photoDsc.header.w = pw; photoDsc.header.h = ph; photoDsc.header.always_zero = 0; photoDsc.data_size = pw * ph * 2; photoDsc.data = photoBuf;
    return true;
}
static lv_obj_t *fullScreen = nullptr;
static void closeFull(lv_event_t *) { if (fullScreen) { lv_obj_del(fullScreen); fullScreen = nullptr; } lvport.requestFullClean(); }
static lv_obj_t *fullCanvas() {
    fullScreen = lv_obj_create(shell.frame()); lv_obj_remove_style_all(fullScreen);
    lv_obj_set_size(fullScreen, shell.frameWidth(), shell.frameHeight()); lv_obj_set_pos(fullScreen, 0, 0);
    lv_obj_set_style_bg_color(fullScreen, lv_color_white(), 0); lv_obj_set_style_bg_opa(fullScreen, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(fullScreen, 18, 0);
    lv_obj_add_flag(fullScreen, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(fullScreen, LV_OBJ_FLAG_SCROLLABLE);
    return fullScreen;
}
static void showCard(bool hang) {
    lv_obj_t *c = fullCanvas();
    lv_obj_set_style_border_width(c, 4, 0); lv_obj_set_style_border_color(c, lv_color_black(), 0); lv_obj_set_style_radius(c, 24, 0);
    int W = shell.frameWidth() - 36, y = 10;
    lv_obj_t *l;
    if (!card.org.isEmpty()) { l = lv_label_create(c); lv_label_set_text(l, card.org.c_str()); lv_obj_set_style_text_font(l, &lv_font_montserrat_28, 0); lv_obj_set_width(l, W); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0); lv_obj_set_pos(l, 0, y); y += 44; }
    if (!card.org.isEmpty()) { lv_obj_t *ln = lv_obj_create(c); lv_obj_remove_style_all(ln); lv_obj_set_size(ln, W, 3); lv_obj_set_style_bg_color(ln, lv_color_black(), 0); lv_obj_set_style_bg_opa(ln, LV_OPA_COVER, 0); lv_obj_set_pos(ln, 0, y); y += 20; }
    if (makePhoto(300, 360)) { lv_obj_t *im = lv_img_create(c); lv_img_set_src(im, &photoDsc); lv_obj_set_pos(im, (W - 300) / 2, y); lv_obj_set_style_radius(im, 16, 0); lv_obj_set_style_clip_corner(im, true, 0); y += 376; }
    l = lv_label_create(c); lv_label_set_text(l, card.name.isEmpty() ? "Your name" : card.name.c_str()); lv_obj_set_style_text_font(l, &lv_font_montserrat_48, 0); lv_obj_set_width(l, W); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0); lv_obj_set_pos(l, 0, y); lv_obj_update_layout(l); y += lv_obj_get_height(l) + 10;
    if (!card.title.isEmpty()) { l = lv_label_create(c); lv_label_set_text(l, card.title.c_str()); lv_obj_set_style_text_font(l, &lv_font_montserrat_28, 0); lv_obj_set_width(l, W); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0); lv_obj_set_pos(l, 0, y); lv_obj_update_layout(l); y += lv_obj_get_height(l) + 14; }
    String contact; if (!card.phone.isEmpty()) contact += card.phone; if (!card.email.isEmpty()) contact += (contact.isEmpty() ? "" : "\n") + card.email; if (!card.note.isEmpty()) contact += (contact.isEmpty() ? "" : "\n") + card.note;
    String vc = "BEGIN:VCARD\nVERSION:3.0\nN:" + card.name + "\nFN:" + card.name + (card.org.isEmpty() ? "" : "\nORG:" + card.org) + (card.title.isEmpty() ? "" : "\nTITLE:" + card.title) + (card.phone.isEmpty() ? "" : "\nTEL:" + card.phone) + (card.email.isEmpty() ? "" : "\nEMAIL:" + card.email) + (card.note.isEmpty() ? "" : "\nNOTE:" + card.note) + "\nEND:VCARD";
    int qrSize = 200; int bottomY = shell.frameHeight() - 36 - qrSize - 10;
    if (bottomY < y) bottomY = y;
    lv_obj_t *qr = lv_qrcode_create(c, qrSize, lv_color_black(), lv_color_white()); lv_qrcode_update(qr, vc.c_str(), vc.length()); lv_obj_set_pos(qr, W - qrSize, bottomY);
    if (!contact.isEmpty()) { l = lv_label_create(c); lv_label_set_text(l, contact.c_str()); lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0); lv_obj_set_width(l, W - qrSize - 12); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_pos(l, 0, bottomY + 20); }
    lv_obj_add_event_cb(c, closeFull, LV_EVENT_CLICKED, nullptr);
    lvport.setRefresh(Refresh::Clean);
    if (hang) { lvport.flushNow(false); delay(1500); sleeper.deep(0); }
}
static void editCard() {
    lv_obj_t *body = Shell::popup("ID card details", 820);
    struct Field { const char *label; String *val; };
    static Field fields[] = { { "Name", &card.name }, { "Title / role", &card.title }, { "Organisation", &card.org }, { "Phone", &card.phone }, { "Email", &card.email }, { "Note (blood group, emergency contact...)", &card.note }, { "Photo file (JPEG on SD)", &card.photo } };
    for (auto &f : fields) {
        char b[160]; snprintf(b, sizeof b, "%s: %s", f.label, f.val->isEmpty() ? "-" : f.val->c_str());
        lv_obj_t *bt = uiButton(body, b, [](lv_event_t *e) {
            Field *fl = (Field *)lv_event_get_user_data(e); Shell::closePopup();
            static Field *cur; cur = fl;
            promptText(shell.content(), fl->label, fl->val->c_str(), false, [](const String &v) { if (!promptCancelled()) { *cur->val = v; saveCard(); } rebuild(); editCard(); });
        }, &f);
        lv_obj_set_style_text_align(lv_obj_get_child(bt, 0), LV_TEXT_ALIGN_LEFT, 0); lv_obj_align(lv_obj_get_child(bt, 0), LV_ALIGN_LEFT_MID, 0, 0);
    }
    uiText(body, "Tap a field to change it. The QR code on the card holds these details as a contact (vCard).");
}

// ---- sign ----
static String signText;
static void showSign(bool hang) {
    lv_obj_t *c = fullCanvas();
    lv_obj_set_style_border_width(c, 6, 0); lv_obj_set_style_border_color(c, lv_color_black(), 0);
    String t = signText; t.replace("|", "\n");
    lv_obj_t *l = lv_label_create(c); lv_label_set_text(l, t.c_str()); lv_obj_set_style_text_font(l, &lv_font_montserrat_48, 0);
    lv_obj_set_width(l, shell.frameWidth() - 60); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0); lv_obj_center(l);
    lv_obj_add_event_cb(c, closeFull, LV_EVENT_CLICKED, nullptr);
    lvport.setRefresh(Refresh::Clean);
    if (hang) { lvport.flushNow(false); delay(1500); sleeper.deep(0); }
}

static lv_obj_t *buildDisplay(lv_obj_t *parent) {
    loadCard();
    { Preferences p; if (p.begin("adrn", true)) { signText = p.getString("sign", "Back in 10 minutes"); rotateLandscape = p.getBool("pic_rot", true); p.end(); } }
    Shell::makeHeader(parent, "Display");
    lv_obj_t *col = uiColumn(parent);
    lv_obj_t *l = lv_label_create(col); lv_label_set_text(l, "Picture frame"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    uiButton(col, LV_SYMBOL_IMAGE "  Show a picture", [](lv_event_t *) { pickPicture(false); });
    uiButton(col, LV_SYMBOL_POWER "  Hang a picture (sleep)", [](lv_event_t *) { pickPicture(true); });
    uiToggle(col, "Rotate landscape photos", rotateLandscape, [](lv_event_t *e) { rotateLandscape = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); Preferences p; if (p.begin("adrn", false)) { p.putBool("pic_rot", rotateLandscape); p.end(); } });
    l = lv_label_create(col); lv_label_set_text(l, "ID card"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    uiButton(col, LV_SYMBOL_EDIT "  Edit card details", [](lv_event_t *) { editCard(); });
    uiButton(col, LV_SYMBOL_EYE_OPEN "  Show card", [](lv_event_t *) { showCard(false); });
    uiButton(col, LV_SYMBOL_POWER "  Hang card (sleep)", [](lv_event_t *) { showCard(true); });
    l = lv_label_create(col); lv_label_set_text(l, "Sign"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    char b[120]; snprintf(b, sizeof b, LV_SYMBOL_EDIT "  Text: %s", signText.c_str());
    uiButton(col, b, [](lv_event_t *) { promptText(shell.content(), "Sign text (use | for a new line)", signText.c_str(), false, [](const String &v) { if (v.length()) { signText = v; Preferences p; if (p.begin("adrn", false)) { p.putString("sign", v); p.end(); } } rebuild(); }); });
    uiButton(col, LV_SYMBOL_EYE_OPEN "  Show sign", [](lv_event_t *) { showSign(false); });
    uiButton(col, LV_SYMBOL_POWER "  Hang sign (sleep)", [](lv_event_t *) { showSign(true); });
    uiText(col, "Hang = draw it and switch off. The e-paper keeps the image without power. Press BOOT to wake up.");
    return col;
}
void displayShowPicture(const String &path) { shell.open(shell.appIndex("Display")); showPicture(path, false); }
void registerDisplayApp() { shell.registerApp({ "Display", LV_SYMBOL_IMAGE, buildDisplay }); }
// BOOT or the side key while a full-screen card, sign or picture is up: close that first.
bool displayHandleButton() {
    if (lvport.paused()) { leavePicture(); return true; }
    if (fullScreen) { closeFull(nullptr); return true; }
    return false;
}
}
