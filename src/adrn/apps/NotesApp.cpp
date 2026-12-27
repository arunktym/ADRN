// Notes: plain text files in /sd/notes, edited with the on-screen keyboard.
#include "Apps.h"
#include <SD.h>
#include "../ui/Shell.h"
#include "../ui/LvglPort.h"
#include "../ui/AdrnKeyboard.h"
#include "../hal/Display.h"
#include "../hal/Storage.h"

namespace adrn {
static String currentNote;
static lv_obj_t *editor = nullptr;
static Refresh prevPolicy = Refresh::Normal;
static lv_obj_t *buildNotes(lv_obj_t *parent);
static void saveNote();
static void leaveEditor();
static void openEditor(const String &path);
static bool keyboardShown = false;
// editor height: the space between the title line and the keyboard (or the bottom when hidden)
static int editorHeight(bool withKeyboard) { int content = shell.frameHeight() - 44; return max(60, withKeyboard ? content - AdrnKeyboard::height() + 12 - 90 - 6 : content - 90 - 30); }
static void showKeyboard() {
    if (!editor) return;
    keyboardShown = true;
    lv_obj_set_height(editor, editorHeight(true));
    AdrnKeyboard::create(shell.content(), editor, shell.frameWidth(), 12, [](bool ok) {
        keyboardShown = false;
        if (ok) { saveNote(); leaveEditor(); return; }
        saveNote();                                  // keyboard hidden: keep editing, show more text
        if (editor) lv_obj_set_height(editor, editorHeight(false));
        lvport.setRefresh(Refresh::Clean);
    });
}
static void renameNote(lv_event_t *);

// Write to a temporary file and swap it in only when every byte is on the card: opening the note itself for
// writing empties it first, and a full card then left a truncated note behind a "Saved" message.
static bool editorLive = false;                  // an editor is open and its text has not been dealt with yet
static bool writeNote(const char *text) {
    String tmp = currentNote + ".tmp"; size_t len = strlen(text);
    File f = SD.open(tmp, FILE_WRITE); if (!f) return false;
    size_t w = len ? f.print(text) : 0; f.close();
    // the write call only fills a buffer and reports success; what reached the card shows in the file's size
    { File c = SD.open(tmp); size_t onCard = c ? c.size() : 0; if (c) c.close(); if (w != len || onCard != len) { SD.remove(tmp); return false; } }
    SD.remove(currentNote);
    return SD.rename(tmp, currentNote);
}
static void saveNote() {
    if (!editor) return;
    shell.toast(writeNote(lv_textarea_get_text(editor)) ? "Saved" : "Save failed (memory card full?)");
}
void notesFlush() { if (editor && editorLive) writeNote(lv_textarea_get_text(editor)); }   // before sleep
static void leaveEditor() {
    editorLive = false;
    AdrnKeyboard::destroy();
    display.setPolicy(prevPolicy); lvport.setCoalesce(0); editor = nullptr;
    lv_obj_clean(shell.content()); buildNotes(shell.content()); lvport.setRefresh(Refresh::Clean);
}

static void openEditor(const String &path) {
    // Read first. The editor holds plain text only: a file with a zero byte (UTF-16, binary) or too large for memory
    // would be shown cut short, and saving would then destroy the rest.
    String text; bool editable = true;
    { File f = SD.open(path); if (f) { size_t sz = f.size(); if (sz > 65536) editable = false; else { text.reserve(sz); char buf[256]; while (f.available()) { int n = f.readBytes(buf, sizeof buf); if (n <= 0) break; text.concat(buf, n); } if (text.length() != sz || strlen(text.c_str()) != sz) editable = false; } f.close(); } }
    if (!editable) { shell.toast("This file cannot be edited here (over 64 KB, or not plain text)", 5000); lv_obj_clean(shell.content()); buildNotes(shell.content()); lvport.setRefresh(Refresh::Clean); return; }
    currentNote = path;
    lv_obj_t *parent = shell.content();
    lv_obj_clean(parent);
    lv_obj_t *hdr = lv_obj_create(parent); lv_obj_remove_style_all(hdr); lv_obj_set_size(hdr, lv_pct(100), 56);
    lv_obj_t *bb = lv_btn_create(hdr); lv_obj_set_size(bb, 110, 48);
    lv_obj_add_event_cb(bb, [](lv_event_t *) { saveNote(); leaveEditor(); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *bl = lv_label_create(bb); lv_label_set_text(bl, LV_SYMBOL_LEFT " Save"); lv_obj_center(bl);
    lv_obj_t *db = lv_btn_create(hdr); lv_obj_set_size(db, 120, 48); lv_obj_align(db, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(db, [](lv_event_t *e) {
        static uint32_t armed = 0;
        if (millis() - armed < 4000) { editorLive = false; SD.remove(currentNote); shell.toast("Deleted"); armed = 0; leaveEditor(); }
        else { armed = millis(); lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), "Sure?"); shell.toast("Tap delete again to confirm"); }
    }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *dl = lv_label_create(db); lv_label_set_text(dl, LV_SYMBOL_TRASH " Delete"); lv_obj_center(dl);
    String name = path.substring(path.lastIndexOf('/') + 1);
    lv_obj_t *t = lv_label_create(parent); lv_label_set_text_fmt(t, LV_SYMBOL_EDIT "  %s   (tap to rename)", name.c_str()); lv_obj_set_pos(t, 0, 62);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_18, 0);
    lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_ext_click_area(t, 12);
    lv_obj_add_event_cb(t, renameNote, LV_EVENT_CLICKED, nullptr);

    editor = lv_textarea_create(parent);
    lv_obj_set_size(editor, lv_pct(100), editorHeight(true)); lv_obj_set_pos(editor, 0, 90);
    lv_obj_set_style_text_font(editor, &lv_font_montserrat_24, 0);
    lv_obj_set_style_anim_time(editor, 0, LV_PART_CURSOR);
    lv_textarea_set_text(editor, text.c_str());
    // left by BOOT, the side key or a rename prompt (the page is cleaned without "Save"): keep the text, undo the display mode
    lv_obj_add_event_cb(editor, [](lv_event_t *e) {
        if (!editorLive || lv_event_get_target(e) != editor) return;
        editorLive = false; writeNote(lv_textarea_get_text(editor));
        display.setPolicy(prevPolicy); lvport.setCoalesce(0); editor = nullptr;
    }, LV_EVENT_DELETE, nullptr);
    lv_textarea_set_cursor_pos(editor, LV_TEXTAREA_CURSOR_LAST);

    showKeyboard();
    lv_obj_add_event_cb(editor, [](lv_event_t *) { if (!keyboardShown) showKeyboard(); }, LV_EVENT_CLICKED, nullptr);
    lvport.setRefresh(Refresh::Clean);
    prevPolicy = display.policy(); display.setPolicy(Refresh::Fast); lvport.setCoalesce(350);
    editorLive = true;
}

static String safeName(String n) {
    n.trim();
    String out;
    for (size_t i = 0; i < n.length(); i++) { char c = n[i]; out += (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') ? '_' : c; }
    if (out.length() > 60) out = out.substring(0, 60);
    return out;
}
static void newNote(lv_event_t *) {
    time_t now = time(nullptr); struct tm t; localtime_r(&now, &t);
    char def[48]; strftime(def, sizeof def, "%Y-%m-%d %H%M", &t);
    promptText(shell.content(), "Name for the new note", def, false, [](const String &name) {
        String n = safeName(name);
        if (n.isEmpty()) { lv_obj_clean(shell.content()); buildNotes(shell.content()); lvport.setRefresh(Refresh::Clean); return; }
        String path = "/notes/" + n + ".txt";
        if (!SD.exists(path)) { File f = SD.open(path, FILE_WRITE); if (f) f.close(); }
        openEditor(path);
    });
}
static void renameNote(lv_event_t *) {
    saveNote();
    String cur = currentNote.substring(currentNote.lastIndexOf('/') + 1); if (cur.endsWith(".txt")) cur.remove(cur.length() - 4);
    display.setPolicy(prevPolicy); lvport.setCoalesce(0); editor = nullptr;
    promptText(shell.content(), "Rename note", cur.c_str(), false, [](const String &name) {
        String n = safeName(name);
        if (n.length()) { String np = "/notes/" + n + ".txt"; if (np != currentNote && !SD.exists(np) && SD.rename(currentNote, np)) currentNote = np; else if (np != currentNote) shell.toast("Name already used"); }
        openEditor(currentNote);
    });
}
static void openCb(lv_event_t *e) { const char *n = (const char *)lv_event_get_user_data(e); openEditor(String("/notes/") + n); }

static lv_obj_t *buildNotes(lv_obj_t *parent) {
    Shell::makeHeader(parent, "Notes");
    lv_obj_t *col = lv_obj_create(parent); lv_obj_remove_style_all(col);
    lv_obj_set_size(col, lv_pct(100), lv_pct(100)); lv_obj_set_pos(col, 0, 64);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(col, 12, 0);
    if (!storage.mounted()) { lv_obj_t *l = lv_label_create(col); lv_label_set_text(l, "No SD card. Notes need the card."); return col; }
    lv_obj_t *b = lv_btn_create(col); lv_obj_set_size(b, lv_pct(100), 56); lv_obj_add_event_cb(b, newNote, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *l = lv_label_create(b); lv_label_set_text(l, LV_SYMBOL_PLUS "  New note"); lv_obj_center(l);
    lv_obj_t *list = lv_list_create(col); lv_obj_set_size(list, lv_pct(100), shell.frameHeight() - 44 - 64 - 56 - 40);
    static std::vector<String> names; names.clear();
    File d = SD.open("/notes");
    for (File f = d.openNextFile(); f; f = d.openNextFile()) { if (!f.isDirectory()) { String n = f.name(); n = n.substring(n.lastIndexOf('/') + 1); names.push_back(n); } f.close(); }
    std::sort(names.begin(), names.end(), [](const String &a, const String &b) { return a > b; });
    for (auto &n : names) {
        lv_obj_t *it = lv_list_add_btn(list, LV_SYMBOL_FILE, n.c_str());
        lv_obj_add_event_cb(it, openCb, LV_EVENT_SHORT_CLICKED, (void *)n.c_str());
        lv_obj_add_event_cb(it, [](lv_event_t *e) { lv_indev_wait_release(lv_indev_get_act()); SD.remove(String("/notes/") + (const char *)lv_event_get_user_data(e)); shell.toast("Deleted"); lv_obj_clean(shell.content()); buildNotes(shell.content()); }, LV_EVENT_LONG_PRESSED, (void *)n.c_str());
    }
    lv_obj_t *hint = lv_label_create(col); lv_label_set_text(hint, "Tap to open, hold to delete"); lv_obj_set_style_text_font(hint, &lv_font_montserrat_16, 0);
    if (names.empty()) lv_list_add_text(list, "No notes yet");
    return col;
}

void notesOpenFile(const String &path) { shell.open(shell.appIndex("Notes")); openEditor(path); }
void registerNotesApp() { shell.registerApp({ "Notes", LV_SYMBOL_EDIT, buildNotes }); }
}
