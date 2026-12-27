// Status bar + launcher + navigation stack.
#pragma once
#include <lvgl.h>
#include <functional>
#include <vector>

namespace adrn {
struct AppDef { const char *name; const char *symbol; std::function<lv_obj_t *(lv_obj_t *parent)> build; };

class Shell {
public:
    void begin(int top, int bottom, int left, int right);
    int frameWidth() const { return frameW_; }
    int frameX() const { return frameX_; }   // top left of the visible glass on the panel
    int frameY() const { return frameY_; }
    void registerApp(const AppDef &app);
    void showLauncher();
    void showSplash(const char *version);                 // boot screen: mark, wordmark, version
    static lv_obj_t *makeMark(lv_obj_t *parent, int size);  // the ADRN mark: rounded square with a chevron A
    void open(int appIndex);
    void back();
    void refreshStatus();                // clock, battery, link state
    lv_obj_t *content() { return content_; }
    lv_obj_t *frame() { return frame_; }
    int frameHeight() const { return frameH_; }
    void toast(const char *msg, uint32_t ms = 2500);
    // Replace everything on the panel with a plain page (mark, title, hint) and refresh it before returning.
    // Shown before sleep and power off, so the panel does not keep a page that looks live. No-op in picture mode.
    static void showOffScreen(const char *title, const char *hint);
    static lv_obj_t *makeHeader(lv_obj_t *parent, const char *title);   // app title bar with back button
    static lv_obj_t *makeHeader(lv_obj_t *parent, const char *title, lv_event_cb_t back);   // same, custom Back action
    // Modal popup on the top layer with a title and Close button. Returns the scrollable body.
    static lv_obj_t *popup(const char *title, int height = 700);
    static void closePopup();
    static bool popupOpen();
    int currentApp() const { return current_; }
    int appIndex(const char *name) const { for (size_t i = 0; i < apps_.size(); i++) if (!strcmp(apps_[i].name, name)) return i; return -1; }
private:
    lv_obj_t *root_ = nullptr, *frame_ = nullptr, *bar_ = nullptr, *content_ = nullptr;
    int frameW_ = 540, frameH_ = 960, frameX_ = 0, frameY_ = 0;
    lv_obj_t *lblTitle_ = nullptr, *lblClock_ = nullptr, *lblBatt_ = nullptr, *lblLink_ = nullptr;
    std::vector<AppDef> apps_;
    int current_ = -1;
};
extern Shell shell;
}
