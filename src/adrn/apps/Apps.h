#pragma once
#include <lvgl.h>
#include <Arduino.h>
#include <functional>
namespace adrn {
void registerBuiltinApps();
void registerNetworkApp();
void registerNotesApp();
void registerShareApp();
void registerDisplayApp();
void registerReaderApp();
void registerFilesApp();
void sdCardPopup();
extern uint16_t g_idleSleepMin;               // 0 = never (Settings > Battery and sleep)
extern bool g_wakeTouch;
void loadPowerPrefs();                           // memory card info, mount/unmount, format
void readerOpenFile(const String &path);      // open any book file in the Reader
void displayShowPicture(const String &path);  // show a JPEG full screen (Display app)
void notesOpenFile(const String &path);       // open a text file in the Notes editor
void registerMeshApp();
bool readerResumeIfSleeping();
void registerMonitorApp();
void registerDashboardApp();
void dashboardLowPowerCycle();
bool dashboardLowPowerArmed();
void dashboardArm(bool on);
void promptText(lv_obj_t *parent, const char *title, const char *initial, bool password, std::function<void(const String &)> cb);
lv_obj_t *buildStatus(lv_obj_t *parent, lv_event_cb_t back);     // system information page
void showBleKeyboardPopup();
// small shared widgets
lv_obj_t *uiButton(lv_obj_t *parent, const char *txt, lv_event_cb_t cb, void *ud = nullptr);
lv_obj_t *uiText(lv_obj_t *parent, const char *txt);
lv_obj_t *uiToggle(lv_obj_t *parent, const char *txt, bool on, lv_event_cb_t cb);
lv_obj_t *uiColumn(lv_obj_t *parent);                              // scrollable column under a header
}
