// Reader: library of /books; paginated reading with top bar, progress, chapters, bookmarks, search,
// typography options, position memory and sleep that resumes in the book.
#include "Apps.h"
#include "../ui/Shell.h"
#include "../ui/LvglPort.h"
#include "../ui/QuickPanel.h"
#include "../hal/Board.h"
#include "../hal/Log.h"
#include "../reader/Book.h"
#include "../reader/Paginator.h"
#include <SD.h>
#include <Preferences.h>
#include <algorithm>
#include <vector>

LV_FONT_DECLARE(serif_20); LV_FONT_DECLARE(serif_24); LV_FONT_DECLARE(serif_28); LV_FONT_DECLARE(serif_32);
LV_FONT_DECLARE(serifb_24); LV_FONT_DECLARE(serifb_28);

namespace adrn {
static const lv_font_t *SERIF[] = { &serif_20, &serif_24, &serif_28, &serif_32 };
static const lv_font_t *SERIFB[] = { &serif_20, &serifb_24, &serifb_28, &serif_32 };
static const lv_font_t *SANS[] = { &lv_font_montserrat_20, &lv_font_montserrat_24, &lv_font_montserrat_28, &lv_font_montserrat_32 };
struct Prefs { uint8_t font = 1, family = 0, spacing = 1, cleanEvery = 8, idleSleepMin = 0; bool bold = false, fastTurns = true; };   // fast page turns unless switched to "quality" in the reader menu
static Prefs prefs;
static Paginator pager;
static String bookPath, bookId, bookTitle, cachePath;
static int page = 0, turns = 0;
static lv_obj_t *pageLbl = nullptr, *footLbl = nullptr, *titleLbl = nullptr, *progBar = nullptr;
static lv_timer_t *indexTimer = nullptr, *idleTimer = nullptr;
static int pageW, pageH;
static String lastSearch; static uint32_t lastSearchPos = 0;
static lv_obj_t *buildReader(lv_obj_t *parent);
static void backToLibrary();
static void openBook(const String &path);

static const lv_font_t *curFont() { return prefs.family == 1 ? SANS[prefs.font] : prefs.bold ? SERIFB[prefs.font] : SERIF[prefs.font]; }
static int lineSpace() { return prefs.spacing == 0 ? 2 : prefs.spacing == 1 ? 6 : 12; }
static void loadPrefs() { Preferences p; if (p.begin("adrn", true)) { prefs.font = p.getUChar("rd_font", 1); prefs.family = p.getUChar("rd_fam", 0); prefs.spacing = p.getUChar("rd_sp", 1); prefs.cleanEvery = p.getUChar("rd_clean", 8); prefs.idleSleepMin = p.getUChar("rd_idle", 0); prefs.bold = p.getBool("rd_bold", false); prefs.fastTurns = p.getBool("rd_fast", true); p.end(); } if (prefs.font > 3) prefs.font = 1; }
static void savePrefs() { Preferences p; if (p.begin("adrn", false)) { p.putUChar("rd_font", prefs.font); p.putUChar("rd_fam", prefs.family); p.putUChar("rd_sp", prefs.spacing); p.putUChar("rd_clean", prefs.cleanEvery); p.putUChar("rd_idle", prefs.idleSleepMin); p.putBool("rd_bold", prefs.bold); p.putBool("rd_fast", prefs.fastTurns); p.end(); } }
static void savePos() { if (bookId.isEmpty()) return; Preferences p; if (p.begin("books", false)) { p.putUInt(("b" + bookId).c_str(), pager.pageStart(page)); p.putString("rd_open", bookPath); p.end(); } }
static uint32_t loadPos() { Preferences p; uint32_t v = 0; if (p.begin("books", true)) { String k = "b" + bookId; if (p.isKey(k.c_str())) v = p.getUInt(k.c_str(), 0); p.end(); } return v; }
static int pct() { return (int)((uint64_t)pager.pageStart(page) * 100 / (pager.size() ? pager.size() : 1)); }

static void updateFooter() {
    if (!footLbl) return;
    int total = pager.pageCount(); char b[80];
    if (total > 0) snprintf(b, sizeof b, "%d / %d    %d%%", page + 1, total, pct()); else snprintf(b, sizeof b, "page %d    %d%%", page + 1, pct());
    lv_label_set_text(footLbl, b);
    if (progBar) lv_bar_set_value(progBar, pct(), LV_ANIM_OFF);
}
static void showPage(bool clean) {
    if (!pageLbl) return;
    String t = pager.pageText(page);
    lv_label_set_text(pageLbl, t.c_str());
    updateFooter();
    if (clean || ++turns >= prefs.cleanEvery) { turns = 0; lvport.setRefresh(Refresh::Clean); }
    else lvport.setRefresh(prefs.fastTurns ? Refresh::Fast : Refresh::Normal);
    savePos();
}
static void gotoOffset(uint32_t off, bool clean = true) { page = pager.pageForOffset(off); showPage(clean); }
static void nextPage() { if (pager.indexed() && page >= pager.pageCount() - 1) { shell.toast("End of book"); return; } if (pager.pageStart(page + 1) >= pager.size() && pager.indexed()) { shell.toast("End of book"); return; } page++; showPage(false); }
static void prevPage() { if (page == 0) return; page--; showPage(false); }

// ---- bookmarks, chapters, search ----
static String bmPath() { return "/adrn/cache/" + bookId + ".bm"; }
static void addBookmark() {
    String snippet = pager.pageText(page); snippet.replace("\n", " "); if (snippet.length() > 60) snippet = snippet.substring(0, 60);
    File f = SD.open(bmPath(), FILE_APPEND); if (f) { f.printf("%lu\t%s\n", (unsigned long)pager.pageStart(page), snippet.c_str()); f.close(); shell.toast("Bookmark added"); }
}
static void listFile(const String &path, const char *title, const char *empty, bool deletable) {
    lv_obj_t *body = Shell::popup(title, 800);
    File f = SD.open(path); if (!f) { uiText(body, empty); return; }
    lv_obj_t *list = lv_list_create(body); lv_obj_set_size(list, lv_pct(100), lv_pct(100)); int n = 0;
    struct Item { uint32_t off; };
    while (f.available() && n < 200) {
        String line = f.readStringUntil('\n'); int t = line.indexOf('\t'); if (t < 0) continue;
        uint32_t off = line.substring(0, t).toInt(); String txt = line.substring(t + 1); txt.trim();
        char lab[96]; snprintf(lab, sizeof lab, "%s   (%d%%)", txt.c_str(), (int)((uint64_t)off * 100 / (pager.size() ? pager.size() : 1)));
        lv_obj_t *b = lv_list_add_btn(list, pager.pageStart(page) >= off ? LV_SYMBOL_RIGHT : nullptr, lab);
        lv_obj_add_event_cb(b, [](lv_event_t *e) { uint32_t off = (uint32_t)(uintptr_t)lv_event_get_user_data(e); Shell::closePopup(); gotoOffset(off); }, LV_EVENT_SHORT_CLICKED, (void *)(uintptr_t)off);
        if (deletable) lv_obj_add_event_cb(b, [](lv_event_t *e) {
            uint32_t off = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
            lv_indev_wait_release(lv_indev_get_act());   // the list goes away under the finger: its release is not a tap on what appears there
            File in = SD.open(bmPath()); String keep; while (in && in.available()) { String l = in.readStringUntil('\n'); if (l.length() && (uint32_t)l.toInt() != off) keep += l + "\n"; } if (in) in.close();
            File o = SD.open(bmPath(), FILE_WRITE); if (o) { o.print(keep); o.close(); } Shell::closePopup(); shell.toast("Bookmark removed");
        }, LV_EVENT_LONG_PRESSED, (void *)(uintptr_t)off);
        n++;
    }
    f.close();
    if (!n) { lv_obj_del(list); uiText(body, empty); }
    else if (deletable) uiText(body, "Tap to jump, hold to remove");
}
static bool searchFrom(uint32_t from, const String &needle) {
    File f = SD.open(cachePath); if (!f) return false;
    String n = needle; n.toLowerCase(); size_t nl = n.length(); if (!nl) { f.close(); return false; }
    const size_t BUF = 8192; char *buf = (char *)malloc(BUF + nl); if (!buf) { f.close(); return false; }
    uint32_t pos = from; f.seek(pos); size_t carry = 0; bool found = false; uint32_t at = 0;
    while (f.available()) {
        size_t got = f.read((uint8_t *)buf + carry, BUF); size_t total = carry + got;
        for (size_t i = 0; i < total; i++) buf[i] = tolower((unsigned char)buf[i]);
        for (size_t i = 0; i + nl <= total; i++) if (buf[i] == n[0] && memcmp(buf + i, n.c_str(), nl) == 0) { found = true; at = pos - carry + i; break; }
        if (found) break;
        carry = nl - 1; if (carry > total) carry = total; memmove(buf, buf + total - carry, carry); pos += got;
        yield();
    }
    free(buf); f.close();
    if (!found) return false;
    lastSearchPos = at + 1; gotoOffset(at); return true;
}
static void searchPrompt() {
    promptText(shell.content(), "Search in book", lastSearch.c_str(), false, [](const String &q) {
        if (!promptCancelled()) lastSearch = q; extern void readerRelayout(); readerRelayout();
        if (q.length()) { if (!searchFrom(pager.pageStart(page), q)) shell.toast("Not found"); else shell.toast("Found. Menu > Next match continues.", 2500); }
    });
}

// ---- menu ----
static void relayout();
void readerRelayout() { relayout(); }
static void readerMenu() {
    lv_obj_t *body = Shell::popup(bookTitle.c_str(), 840);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(body, 8, 0);
    char b[90];
    uiButton(body, LV_SYMBOL_LIST "  Chapters", [](lv_event_t *) { Shell::closePopup(); listFile("/adrn/cache/" + bookId + ".toc", "Chapters", "No chapter list for this book (EPUB only).", false); });
    uiButton(body, LV_SYMBOL_PLUS "  Add bookmark here", [](lv_event_t *) { Shell::closePopup(); addBookmark(); });
    uiButton(body, LV_SYMBOL_DIRECTORY "  Bookmarks", [](lv_event_t *) { Shell::closePopup(); listFile(bmPath(), "Bookmarks", "No bookmarks yet.", true); });
    uiButton(body, LV_SYMBOL_EDIT "  Search", [](lv_event_t *) { Shell::closePopup(); searchPrompt(); });
    if (lastSearch.length()) uiButton(body, LV_SYMBOL_RIGHT "  Next match", [](lv_event_t *) { Shell::closePopup(); if (!searchFrom(lastSearchPos, lastSearch)) shell.toast("No more matches"); });
    lv_obj_t *l = lv_label_create(body); lv_label_set_text(l, "Go to position"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    lv_obj_t *s = lv_slider_create(body); lv_obj_set_width(s, lv_pct(96)); lv_slider_set_range(s, 0, 100); lv_slider_set_value(s, pct(), LV_ANIM_OFF);
    lv_obj_add_event_cb(s, [](lv_event_t *e) { int v = lv_slider_get_value(lv_event_get_target(e)); Shell::closePopup(); gotoOffset((uint64_t)pager.size() * v / 100); }, LV_EVENT_RELEASED, nullptr);
    l = lv_label_create(body); lv_label_set_text(l, "Text"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    snprintf(b, sizeof b, LV_SYMBOL_EDIT "  Size: %s", prefs.font == 0 ? "small" : prefs.font == 1 ? "medium" : prefs.font == 2 ? "large" : "extra large");
    uiButton(body, b, [](lv_event_t *) { prefs.font = (prefs.font + 1) % 4; savePrefs(); Shell::closePopup(); relayout(); });
    snprintf(b, sizeof b, LV_SYMBOL_EDIT "  Font: %s%s", prefs.family ? "Sans" : "Serif", prefs.bold && !prefs.family ? " bold" : "");
    uiButton(body, b, [](lv_event_t *) { if (!prefs.family && !prefs.bold) prefs.bold = true; else if (!prefs.family) { prefs.bold = false; prefs.family = 1; } else prefs.family = 0; savePrefs(); Shell::closePopup(); relayout(); });
    snprintf(b, sizeof b, LV_SYMBOL_LIST "  Line spacing: %s", prefs.spacing == 0 ? "tight" : prefs.spacing == 1 ? "normal" : "loose");
    uiButton(body, b, [](lv_event_t *) { prefs.spacing = (prefs.spacing + 1) % 3; savePrefs(); Shell::closePopup(); relayout(); });
    l = lv_label_create(body); lv_label_set_text(l, "Screen"); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
    snprintf(b, sizeof b, LV_SYMBOL_IMAGE "  Page turns: %s", prefs.fastTurns ? "fast (some ghosting)" : "quality");
    uiButton(body, b, [](lv_event_t *e) { prefs.fastTurns = !prefs.fastTurns; savePrefs(); char t[90]; snprintf(t, sizeof t, LV_SYMBOL_IMAGE "  Page turns: %s", prefs.fastTurns ? "fast (some ghosting)" : "quality"); lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), t); });
    snprintf(b, sizeof b, LV_SYMBOL_REFRESH "  Full clean every %d pages", prefs.cleanEvery);
    uiButton(body, b, [](lv_event_t *e) { static const uint8_t v[] = { 1, 4, 8, 16, 32 }; int i = 0; for (int k = 0; k < 5; k++) if (v[k] == prefs.cleanEvery) i = k; prefs.cleanEvery = v[(i + 1) % 5]; savePrefs(); char t[90]; snprintf(t, sizeof t, LV_SYMBOL_REFRESH "  Full clean every %d pages", prefs.cleanEvery); lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), t); });
    snprintf(b, sizeof b, LV_SYMBOL_POWER "  Sleep when idle: %s", prefs.idleSleepMin ? (String(prefs.idleSleepMin) + " min").c_str() : "never");
    uiButton(body, b, [](lv_event_t *e) { static const uint8_t v[] = { 0, 5, 10, 30 }; int i = 0; for (int k = 0; k < 4; k++) if (v[k] == prefs.idleSleepMin) i = k; prefs.idleSleepMin = v[(i + 1) % 4]; savePrefs(); char t[90]; snprintf(t, sizeof t, LV_SYMBOL_POWER "  Sleep when idle: %s", prefs.idleSleepMin ? (String(prefs.idleSleepMin) + " min").c_str() : "never"); lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), t); });
    uiButton(body, LV_SYMBOL_POWER "  Sleep now (page stays on screen)", [](lv_event_t *) { Shell::closePopup(); savePos(); shell.toast("Sleeping. BOOT or touch wakes into the book.", 1500); lvport.flushNow(false); delay(1600); sleeper.deep(0, true); });
    uiButton(body, LV_SYMBOL_LEFT "  Back to library", [](lv_event_t *) { Shell::closePopup(); backToLibrary(); });
}

static void pageTap(lv_event_t *e) {
    lv_point_t p; lv_indev_get_point(lv_indev_get_act(), &p);
    lv_area_t a; lv_obj_get_coords(lv_event_get_target(e), &a);
    int x = p.x - a.x1, w = lv_area_get_width(&a);
    if (x > w * 0.62) nextPage(); else if (x < w * 0.30) prevPage(); else readerMenu();
}
// Sideways swipe turns the page; the release that ends it is not also a tap. Other directions go on to the
// screen (the quick panel opens on a downward swipe).
static void pageGesture(lv_event_t *e) {
    lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_get_act());
    if (d == LV_DIR_LEFT || d == LV_DIR_RIGHT) { lv_indev_wait_release(lv_indev_get_act()); if (d == LV_DIR_LEFT) nextPage(); else prevPage(); }
    else lv_event_send(lv_scr_act(), LV_EVENT_GESTURE, lv_event_get_param(e));
}
// The page is deleted by more than "Back": BOOT and the side key go home, the search prompt replaces it.
static void readingGone(lv_event_t *) {
    pageLbl = footLbl = titleLbl = progBar = nullptr;
    if (indexTimer) { lv_timer_del(indexTimer); indexTimer = nullptr; }
    if (idleTimer) { lv_timer_del(idleTimer); idleTimer = nullptr; }
}

static void buildReadingScreen() {
    lv_obj_t *parent = shell.content();
    lv_obj_clean(parent);
    // top bar: back, title, menu
    lv_obj_t *bar = lv_obj_create(parent); lv_obj_remove_style_all(bar); lv_obj_set_size(bar, lv_pct(100), 44); lv_obj_set_pos(bar, 0, 0);
    lv_obj_t *bb = lv_btn_create(bar); lv_obj_set_size(bb, 92, 40); lv_obj_set_style_pad_all(bb, 2, 0); lv_obj_align(bb, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_add_event_cb(bb, [](lv_event_t *) { backToLibrary(); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *bl = lv_label_create(bb); lv_label_set_text(bl, LV_SYMBOL_LEFT " Back"); lv_obj_set_style_text_font(bl, &lv_font_montserrat_18, 0); lv_obj_center(bl);
    lv_obj_t *mb = lv_btn_create(bar); lv_obj_set_size(mb, 92, 40); lv_obj_set_style_pad_all(mb, 2, 0); lv_obj_align(mb, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(mb, [](lv_event_t *) { readerMenu(); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *ml = lv_label_create(mb); lv_label_set_text(ml, LV_SYMBOL_LIST " Menu"); lv_obj_set_style_text_font(ml, &lv_font_montserrat_18, 0); lv_obj_center(ml);
    titleLbl = lv_label_create(bar); lv_label_set_text(titleLbl, bookTitle.c_str()); lv_obj_set_width(titleLbl, shell.frameWidth() - 24 - 2 * 100); lv_label_set_long_mode(titleLbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(titleLbl, &lv_font_montserrat_18, 0); lv_obj_set_style_text_align(titleLbl, LV_TEXT_ALIGN_CENTER, 0); lv_obj_align(titleLbl, LV_ALIGN_CENTER, 0, 0);
    // page
    pageW = shell.frameWidth() - 24 - 8; pageH = shell.frameHeight() - 44 - 24 - 44 - 40;
    const lv_font_t *f = curFont(); int ls = lineSpace();
    lv_obj_t *box = lv_obj_create(parent); lv_obj_remove_style_all(box); lv_obj_set_size(box, lv_pct(100), pageH + 8); lv_obj_set_pos(box, 0, 50);
    lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(box, pageTap, LV_EVENT_CLICKED, nullptr); lv_obj_add_event_cb(box, pageGesture, LV_EVENT_GESTURE, nullptr);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_GESTURE_BUBBLE);     // with the flag set the gesture went straight to the screen and never reached pageGesture
    lv_obj_add_event_cb(box, readingGone, LV_EVENT_DELETE, nullptr);
    pageLbl = lv_label_create(box); lv_obj_set_pos(pageLbl, 4, 4); lv_obj_set_size(pageLbl, pageW, pageH);
    lv_obj_set_style_text_font(pageLbl, f, 0); lv_obj_set_style_text_line_space(pageLbl, ls, 0); lv_label_set_long_mode(pageLbl, LV_LABEL_LONG_CLIP); lv_obj_clear_flag(pageLbl, LV_OBJ_FLAG_CLICKABLE);
    // footer: progress bar + page numbers
    progBar = lv_bar_create(parent); lv_obj_set_size(progBar, lv_pct(100), 6); lv_obj_align(progBar, LV_ALIGN_BOTTOM_LEFT, 0, -26); lv_bar_set_range(progBar, 0, 100);
    footLbl = lv_label_create(parent); lv_obj_set_style_text_font(footLbl, &lv_font_montserrat_16, 0); lv_obj_set_width(footLbl, lv_pct(100)); lv_obj_set_style_text_align(footLbl, LV_TEXT_ALIGN_CENTER, 0); lv_obj_align(footLbl, LV_ALIGN_BOTTOM_MID, 0, 0);
    pager.open(cachePath, f, pageW, pageH, ls, 0, prefs.family * 100 + (prefs.bold ? 10 : 0) + prefs.font);
    if (indexTimer) { lv_timer_del(indexTimer); indexTimer = nullptr; }
    if (!pager.indexed()) indexTimer = lv_timer_create([](lv_timer_t *t) { if (pager.indexMore(30)) { lv_timer_del(t); indexTimer = nullptr; updateFooter(); } }, 200, nullptr);
    if (idleTimer) { lv_timer_del(idleTimer); idleTimer = nullptr; }
    idleTimer = lv_timer_create([](lv_timer_t *) { if (prefs.idleSleepMin && lv_disp_get_inactive_time(nullptr) > (uint32_t)prefs.idleSleepMin * 60000UL && !bookId.isEmpty()) { savePos(); Log.println("[reader] idle sleep"); sleeper.deep(0, true); } }, 5000, nullptr);
    display.setPolicy(Refresh::Normal);
}
static void relayout() { uint32_t off = pager.pageStart(page); buildReadingScreen(); page = pager.pageForOffset(off); showPage(true); }

static void openBook(const String &path) {
    loadPrefs();
    bookPath = path; bookId = Book::cacheId(path); bookTitle = Book::info(path).title; lastSearch = "";
    lv_obj_t *parent = shell.content(); lv_obj_clean(parent);
    lv_obj_t *l = lv_label_create(parent); lv_label_set_text_fmt(l, "Preparing\n%s", bookTitle.c_str()); lv_obj_set_width(l, lv_pct(100)); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0); lv_obj_align(l, LV_ALIGN_CENTER, 0, -60);
    lv_obj_t *bar = lv_bar_create(parent); lv_obj_set_size(bar, lv_pct(80), 24); lv_obj_align(bar, LV_ALIGN_CENTER, 0, 20); lv_bar_set_range(bar, 0, 100);
    lvport.setRefresh(Refresh::Clean); lvport.flushNow(false);
    int lastShown = -1;
    cachePath = Book::prepare(path, [&](int p) { if (p / 10 != lastShown / 10) { lastShown = p; lv_bar_set_value(bar, p, LV_ANIM_OFF); lvport.setRefresh(Refresh::Fast); lvport.flushNow(false); } });
    if (cachePath.isEmpty()) { shell.toast("Could not read this book"); backToLibrary(); return; }
    turns = 0;
    buildReadingScreen();
    uint32_t off = loadPos(); page = off ? pager.pageForOffset(off) : 0;
    showPage(true);
}
static void backToLibrary() {
    savePos(); { Preferences p; if (p.begin("books", false)) { p.remove("rd_open"); p.end(); } }
    if (indexTimer) { lv_timer_del(indexTimer); indexTimer = nullptr; } if (idleTimer) { lv_timer_del(idleTimer); idleTimer = nullptr; }
    pager.close(); pageLbl = footLbl = titleLbl = progBar = nullptr; bookId = "";
    lv_obj_clean(shell.content()); buildReader(shell.content()); lvport.setRefresh(Refresh::Clean); display.setPolicy(Refresh::Normal);
}

// Library. Tap opens a book; "Select" switches to a selection mode where tapping marks books and one button deletes them all.
static bool selMode = false; static std::vector<String> selected;
static bool isSelected(const String &path) { for (auto &s : selected) if (s == path) return true; return false; }
static void rebuildLibrary() { lv_obj_clean(shell.content()); buildReader(shell.content()); lvport.setRefresh(Refresh::Clean); }
static void deleteBook(const String &path) {
    String id = Book::cacheId(path);
    SD.remove(path);
    File d = SD.open("/adrn/cache");                      // text, index, bookmarks and chapter files of this book
    if (d) { std::vector<String> gone; for (File f = d.openNextFile(); f; f = d.openNextFile()) { String n = f.name(); int s = n.lastIndexOf('/'); if (s >= 0) n = n.substring(s + 1); if (n.startsWith(id)) gone.push_back("/adrn/cache/" + n); f.close(); } d.close(); for (auto &g : gone) SD.remove(g); }
    Preferences p; if (p.begin("books", false)) { String k = "b" + id; if (p.isKey(k.c_str())) p.remove(k.c_str()); p.end(); }
    Log.printf("[reader] deleted %s\n", path.c_str());
}
static void deleteSelected() {
    unsigned n = selected.size(); for (auto &s : selected) deleteBook(s);
    selected.clear(); selMode = false;
    char b[48]; snprintf(b, sizeof b, "%u book%s deleted", n, n == 1 ? "" : "s"); shell.toast(b); rebuildLibrary();
}
static lv_obj_t *buildReader(lv_obj_t *parent) {
    loadPrefs();
    Shell::makeHeader(parent, selMode ? "Select books" : "Reader");
    lv_obj_t *col = uiColumn(parent); lv_obj_set_style_pad_row(col, 8, 0);
    std::vector<String> paths;
    File d = SD.open("/books");
    if (d) { for (File f = d.openNextFile(); f && paths.size() < 100; f = d.openNextFile()) { String name = f.name(); int s = name.lastIndexOf('/'); if (s >= 0) name = name.substring(s + 1); if (!f.isDirectory() && !name.startsWith(".") && Book::isBook(name)) paths.push_back("/books/" + name); f.close(); } d.close(); }
    if (!paths.empty()) {
        lv_obj_t *bar = lv_obj_create(col); lv_obj_remove_style_all(bar); lv_obj_set_size(bar, lv_pct(100), 52);
        lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW); lv_obj_set_style_pad_column(bar, 8, 0);
        if (!selMode) {
            lv_obj_t *b1 = uiButton(bar, LV_SYMBOL_OK "  Select", [](lv_event_t *) { selMode = true; selected.clear(); rebuildLibrary(); }); lv_obj_set_height(b1, 48); lv_obj_set_flex_grow(b1, 1);
        } else {
            char t[40]; snprintf(t, sizeof t, LV_SYMBOL_TRASH "  Delete %u", (unsigned)selected.size());
            lv_obj_t *b1 = uiButton(bar, t, [](lv_event_t *) {
                if (selected.empty()) { shell.toast("Tap the books to delete first"); return; }
                char q[80]; snprintf(q, sizeof q, "Delete %u book%s?", (unsigned)selected.size(), selected.size() == 1 ? "" : "s");
                lv_obj_t *body = Shell::popup(q, 300);
                uiText(body, "The files and their reading positions are removed from the card.");
                uiButton(body, LV_SYMBOL_TRASH "  Delete", [](lv_event_t *) { Shell::closePopup(); deleteSelected(); });
            }); lv_obj_set_height(b1, 48); lv_obj_set_flex_grow(b1, 2);
            if (selected.empty()) lv_obj_set_style_text_color(b1, lv_color_make(120, 120, 120), 0);
            lv_obj_t *b2 = uiButton(bar, "All", [](lv_event_t *e) {
                lv_obj_t *c = lv_obj_get_parent(lv_obj_get_parent(lv_event_get_target(e)));
                selected.clear(); for (uint32_t i = 0; i < lv_obj_get_child_cnt(c); i++) { lv_obj_t *o = lv_obj_get_child(c, i); if (lv_obj_get_user_data(o) && lv_obj_check_type(o, &lv_btn_class)) selected.push_back((const char *)lv_obj_get_user_data(o)); }
                rebuildLibrary();
            }); lv_obj_set_height(b2, 48); lv_obj_set_flex_grow(b2, 1);
            lv_obj_t *b3 = uiButton(bar, "Cancel", [](lv_event_t *) { selMode = false; selected.clear(); rebuildLibrary(); }); lv_obj_set_height(b3, 48); lv_obj_set_flex_grow(b3, 1);
        }
    }
    for (auto &path : paths) {
        BookInfo bi = Book::info(path);
        String id = Book::cacheId(bi.path); Preferences p; uint32_t pos = 0; if (p.begin("books", true)) { String k = "b" + id; if (p.isKey(k.c_str())) pos = p.getUInt(k.c_str(), 0); p.end(); }
        char b[160];
        String prog; if (pos) { File c = SD.open("/adrn/cache/" + id + ".txt"); if (c) { prog = "  " + String((int)((uint64_t)pos * 100 / (c.size() ? c.size() : 1))) + "% read"; c.close(); } }
        String title = bi.title; if (title.length() > 52) title = title.substring(0, 50) + "...";   // at most two lines of title
        bool sel = selMode && isSelected(bi.path);
        snprintf(b, sizeof b, "%s%s\n%s  %lu KB%s", selMode ? (sel ? LV_SYMBOL_OK "  " : "      ") : "", title.c_str(), bi.format.c_str(), (unsigned long)bi.sizeKB, prog.c_str());
        lv_obj_t *bt = uiButton(col, b, [](lv_event_t *e) {
            const char *path = (const char *)lv_obj_get_user_data(lv_event_get_target(e));
            if (!selMode) { openBook(path); return; }
            String s = path; bool was = isSelected(s);
            if (was) selected.erase(std::remove(selected.begin(), selected.end(), s), selected.end()); else selected.push_back(s);
            rebuildLibrary();
        });
        lv_obj_set_height(bt, title.length() > 26 ? 112 : 84); lv_obj_t *lbl = lv_obj_get_child(bt, 0); lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_LEFT, 0); lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 0, 0); lv_obj_set_width(lbl, lv_pct(100)); lv_label_set_long_mode(lbl, LV_LABEL_LONG_WRAP);
        if (sel) { lv_obj_set_style_bg_color(bt, lv_color_black(), 0); lv_obj_set_style_text_color(bt, lv_color_white(), 0); lv_obj_set_style_bg_color(bt, lv_color_black(), LV_STATE_PRESSED); lv_obj_set_style_text_color(bt, lv_color_white(), LV_STATE_PRESSED); }
        lv_obj_set_user_data(bt, strdup(bi.path.c_str()));
        lv_obj_add_event_cb(bt, [](lv_event_t *e) { free(lv_obj_get_user_data(lv_event_get_target(e))); }, LV_EVENT_DELETE, nullptr);
    }
    if (paths.empty()) uiText(col, "No books yet. Copy EPUB, TXT, MD, FB2 or HTML files to /books on the SD card, or upload them in the browser (Network > Web server).");
    else uiText(col, selMode ? "Tap the books to delete, then Delete." : "Tap a book to read it. Select lets you delete several at once.");
    return col;
}
// Reopen the book that was open when the device went to sleep.
bool readerResumeIfSleeping() {
    Preferences p; String path; if (p.begin("books", true)) { path = p.isKey("rd_open") ? p.getString("rd_open", "") : String(); p.end(); }
    if (path.isEmpty() || !SD.exists(path)) return false;
    shell.open(shell.appIndex("Reader")); openBook(path); return true;
}
// Side key while a book is on the screen: next page. False when the reader is not showing a page.
bool readerSideKey() {
    if (!pageLbl || bookId.isEmpty() || shell.currentApp() != shell.appIndex("Reader") || Shell::popupOpen() || quickPanel.isOpen()) return false;
    nextPage(); return true;
}
void readerOpenFile(const String &path) { shell.open(shell.appIndex("Reader")); openBook(path); }
void registerReaderApp() { shell.registerApp({ "Reader", LV_SYMBOL_FILE, [](lv_obj_t *p) { selMode = false; selected.clear(); return buildReader(p); } }); }
}
