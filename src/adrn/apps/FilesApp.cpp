// Files: browse the memory card; open books, pictures and notes from any folder; rename, move, delete, new folder.
#include "Apps.h"
#include <SD.h>
#include <vector>
#include <algorithm>
#include "../ui/Shell.h"
#include "../ui/LvglPort.h"
#include "../hal/Storage.h"
#include "../reader/Book.h"

namespace adrn {
struct FsEntry { String name; bool dir; uint32_t size; time_t mtime; };
static String cwd = "/";
static std::vector<FsEntry> entries;
static String selPath, selName; static bool selDir = false; static uint32_t delArmed = 0, longAt = 0;
static lv_obj_t *buildFiles(lv_obj_t *parent);
static void rebuild() { lv_obj_clean(shell.content()); buildFiles(shell.content()); lvport.setRefresh(Refresh::Clean); }

static String join(const String &dir, const String &name) { return (dir == "/" ? "" : dir) + "/" + name; }
static String parentOf(const String &p) { int s = p.lastIndexOf('/'); return s <= 0 ? "/" : p.substring(0, s); }
static String sizeText(uint32_t b) {
    char t[24];
    if (b < 1024) snprintf(t, sizeof t, "%lu B", (unsigned long)b);
    else if (b < 1048576) snprintf(t, sizeof t, "%lu KB", (unsigned long)(b / 1024));
    else snprintf(t, sizeof t, "%.1f MB", b / 1048576.0);
    return t;
}
static bool isJpeg(String n) { n.toLowerCase(); return n.endsWith(".jpg") || n.endsWith(".jpeg"); }
static const char *iconFor(const FsEntry &e) {
    if (e.dir) return LV_SYMBOL_DIRECTORY;
    if (isJpeg(e.name)) return LV_SYMBOL_IMAGE;
    if (Book::isBook(e.name)) return LV_SYMBOL_FILE;
    return LV_SYMBOL_LIST;
}
static String cleanName(String n) { n.trim(); n.replace("/", "_"); n.replace("\\", "_"); n.replace("..", "_"); if (n.length() > 80) n = n.substring(0, 80); return n; }

static void scan() {
    entries.clear();
    File d = SD.open(cwd);
    if (!d || !d.isDirectory()) { if (d) d.close(); cwd = "/"; d = SD.open("/"); if (!d) return; }
    for (File f = d.openNextFile(); f && entries.size() < 200; f = d.openNextFile()) {
        String n = f.name(); int s = n.lastIndexOf('/'); if (s >= 0) n = n.substring(s + 1);
        if (n == "System Volume Information" || n.startsWith("._") || n == ".Spotlight-V100" || n == ".Trashes" || n == ".fseventsd") { f.close(); continue; }
        entries.push_back({ n, f.isDirectory(), (uint32_t)f.size(), f.getLastWrite() });
        f.close();
    }
    d.close();
    std::sort(entries.begin(), entries.end(), [](const FsEntry &a, const FsEntry &b) {
        if (a.dir != b.dir) return a.dir;
        String x = a.name, y = b.name; x.toLowerCase(); y.toLowerCase(); return x < y;
    });
}

static void openEntry() {
    if (isJpeg(selName)) { Shell::closePopup(); displayShowPicture(selPath); return; }
    if (parentOf(selPath) == "/notes" && selName.endsWith(".txt")) { Shell::closePopup(); notesOpenFile(selPath); return; }
    if (Book::isBook(selName)) { Shell::closePopup(); readerOpenFile(selPath); return; }
    shell.toast("No app on this device opens that file type");
}

static void filePopup(const FsEntry &e) {
    selPath = join(cwd, e.name); selName = e.name; selDir = e.dir; delArmed = 0;
    lv_obj_t *body = Shell::popup(e.dir ? "Folder" : "File", 640);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(body, 12, 0);
    char b[260], dt[32] = "";
    if (e.mtime > 100000) { struct tm t; localtime_r(&e.mtime, &t); strftime(dt, sizeof dt, "%Y-%m-%d %H:%M", &t); }
    if (e.dir) snprintf(b, sizeof b, "%s\nin %s", e.name.c_str(), cwd.c_str());
    else snprintf(b, sizeof b, "%s\n%s   %s\nin %s", e.name.c_str(), sizeText(e.size).c_str(), dt, cwd.c_str());
    lv_obj_t *l = uiText(body, b); lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);

    if (e.dir) uiButton(body, LV_SYMBOL_DIRECTORY "  Open folder", [](lv_event_t *) { Shell::closePopup(); cwd = selPath; rebuild(); });
    else if (isJpeg(e.name) || Book::isBook(e.name)) uiButton(body, LV_SYMBOL_EYE_OPEN "  Open", [](lv_event_t *) { openEntry(); });

    uiButton(body, LV_SYMBOL_EDIT "  Rename", [](lv_event_t *) {
        Shell::closePopup();
        promptText(shell.content(), "New name", selName.c_str(), false, [](const String &n) {
            String nn = cleanName(n);
            if (nn.length() && nn != selName) {
                String np = join(parentOf(selPath), nn);
                if (SD.exists(np)) shell.toast("That name is already used");
                else if (!SD.rename(selPath, np)) shell.toast("Rename failed");
            }
            rebuild();
        });
    });
    if (!e.dir) {
        static const char *dests[] = { "/books", "/notes", "/pictures" };
        for (auto d : dests) {
            if (parentOf(selPath) == d) continue;
            snprintf(b, sizeof b, LV_SYMBOL_RIGHT "  Move to %s", d + 1);
            uiButton(body, b, [](lv_event_t *ev) {
                const char *d = (const char *)lv_event_get_user_data(ev);
                String np = String(d) + "/" + selName;
                if (SD.exists(np)) { shell.toast("A file with that name is already there"); return; }
                if (!SD.exists(d)) SD.mkdir(d);
                Shell::closePopup(); shell.toast(SD.rename(selPath, np) ? "Moved" : "Move failed"); rebuild();
            }, (void *)d);
        }
    }
    uiButton(body, LV_SYMBOL_TRASH "  Delete", [](lv_event_t *ev) {
        if (millis() - delArmed < 5000) {
            bool ok = selDir ? SD.rmdir(selPath) : SD.remove(selPath);
            Shell::closePopup(); shell.toast(ok ? "Deleted" : (selDir ? "Folder is not empty" : "Delete failed")); rebuild();
        } else {
            delArmed = millis();
            lv_label_set_text(lv_obj_get_child(lv_event_get_target(ev), 0), LV_SYMBOL_WARNING "  Tap again within 5 s to delete");
        }
    });
}

static lv_obj_t *buildFiles(lv_obj_t *parent) {
    Shell::makeHeader(parent, "Files");
    lv_obj_t *col = uiColumn(parent); lv_obj_set_style_pad_row(col, 10, 0);
    if (!storage.mounted()) { uiText(col, "No memory card mounted."); uiButton(col, LV_SYMBOL_SD_CARD "  Memory card (mount)", [](lv_event_t *) { sdCardPopup(); }); return col; }
    scan();
    lv_obj_t *row = lv_obj_create(col); lv_obj_remove_style_all(row); lv_obj_set_size(row, lv_pct(100), 54);
    lv_obj_t *up = lv_btn_create(row); lv_obj_set_size(up, 96, 54);
    lv_obj_add_event_cb(up, [](lv_event_t *) { if (cwd != "/") { cwd = parentOf(cwd); rebuild(); } }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *ul = lv_label_create(up); lv_label_set_text(ul, LV_SYMBOL_UP " Up"); lv_obj_center(ul);
    lv_obj_t *nf = lv_btn_create(row); lv_obj_set_size(nf, 150, 54); lv_obj_align(nf, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(nf, [](lv_event_t *) {
        promptText(shell.content(), "New folder name", "", false, [](const String &n) {
            String nn = cleanName(n);
            if (nn.length() && !SD.mkdir(join(cwd, nn))) shell.toast("Could not create the folder");
            rebuild();
        });
    }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *nl = lv_label_create(nf); lv_label_set_text(nl, LV_SYMBOL_PLUS " Folder"); lv_obj_center(nl);
    lv_obj_t *pl = lv_label_create(row); lv_label_set_text(pl, cwd.c_str());
    lv_obj_set_width(pl, 220); lv_obj_align(pl, LV_ALIGN_LEFT_MID, 108, 0);
    lv_label_set_long_mode(pl, LV_LABEL_LONG_DOT); lv_obj_set_style_text_font(pl, &lv_font_montserrat_18, 0);

    char b[120]; snprintf(b, sizeof b, LV_SYMBOL_SD_CARD "  Memory card: %llu of %llu MB used  (info, unmount, format)", storage.usedMB(), storage.totalMB());
    lv_obj_t *card = uiButton(col, b, [](lv_event_t *) { sdCardPopup(); });
    lv_obj_set_style_text_font(lv_obj_get_child(card, 0), &lv_font_montserrat_14, 0);
    snprintf(b, sizeof b, "%u item(s). Tap to open, hold for options.", (unsigned)entries.size());
    lv_obj_t *hint = uiText(col, b); lv_obj_set_style_text_font(hint, &lv_font_montserrat_14, 0);
    lv_obj_set_height(col, shell.frameHeight() - 44 - 64 - 12);                 // column ends at the frame bottom
    lv_obj_t *list = lv_list_create(col); lv_obj_set_width(list, lv_pct(100)); lv_obj_set_height(list, 10); lv_obj_set_flex_grow(list, 1);   // fills the rest
    if (entries.empty()) { lv_obj_t *e = lv_list_add_text(list, "Empty folder"); (void)e; }
    for (size_t i = 0; i < entries.size(); i++) {
        auto &e = entries[i];
        String txt = e.name; if (!e.dir) txt += "   " + sizeText(e.size);
        lv_obj_t *bt = lv_list_add_btn(list, iconFor(e), txt.c_str());
        lv_obj_set_height(bt, 78);                                   // room for two lines, then an ellipsis
        lv_obj_t *lbl = lv_obj_get_child(bt, 1); if (lbl) { lv_obj_set_height(lbl, 62); lv_label_set_long_mode(lbl, LV_LABEL_LONG_DOT); }
        lv_obj_add_event_cb(bt, [](lv_event_t *ev) {
            if (millis() - longAt < 1500) return;                      // release after a long press is not a tap
            size_t i = (size_t)(intptr_t)lv_event_get_user_data(ev); if (i >= entries.size()) return;
            FsEntry &e = entries[i];
            if (e.dir) { cwd = join(cwd, e.name); rebuild(); } else filePopup(e);
        }, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_add_event_cb(bt, [](lv_event_t *ev) {
            size_t i = (size_t)(intptr_t)lv_event_get_user_data(ev); if (i >= entries.size()) return;
            longAt = millis(); filePopup(entries[i]);
        }, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)i);
    }
    return col;
}
void registerFilesApp() { shell.registerApp({ "Files", LV_SYMBOL_DIRECTORY, buildFiles }); }
}
