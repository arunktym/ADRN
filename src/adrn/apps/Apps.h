#pragma once
#include <lvgl.h>
#include <Arduino.h>
#include <functional>
namespace adrn {
void registerBuiltinApps();
void applyLoraPreset(uint8_t i);   // save the region preset, retune the radio if it is on, and say what happened
void registerNetworkApp();
void registerNotesApp();
void registerShareApp();
void registerDisplayApp();
void registerReaderApp();
void registerFilesApp();
void sdCardPopup();
extern uint16_t g_idleSleepMin;               // 0 = never (Settings > Battery and sleep)
[[noreturn]] void sleepNow();                    // sleep page, then deep sleep; the BOOT key wakes
[[noreturn]] void powerOffNow();                 // battery path off (PWR key starts); on USB power, deep sleep
void powerMenu();                                // BOOT key: sleep, power off, lock, restart
void loadPowerPrefs();                           // memory card info, mount/unmount, format
void readerOpenFile(const String &path);      // open any book file in the Reader
void displayShowPicture(const String &path);  // show a JPEG full screen (Display app)
void notesOpenFile(const String &path);       // open a text file in the Notes editor
void registerMeshApp();
bool readerResumeIfSleeping();
bool displaySleepPicture();                   // draws /pictures/sleep.jpg full screen if the card has one; false when it has none
bool displayHandleButton();                   // closes a full-screen card, sign or picture; true when there was one
void notesFlush();                            // writes an open note to the card (before sleep)
void registerDashboardApp();
void dashboardLowPowerCycle();
bool dashboardLowPowerArmed();
void dashboardArm(bool on);
bool promptCancelled();                       // inside a promptText callback: the user backed out (the text is empty then)
void promptText(lv_obj_t *parent, const char *title, const char *initial, bool password, std::function<void(const String &)> cb);
lv_obj_t *buildStatus(lv_obj_t *parent, lv_event_cb_t back);     // system information page
void showBleKeyboardPopup();
// small shared widgets
lv_obj_t *uiButton(lv_obj_t *parent, const char *txt, lv_event_cb_t cb, void *ud = nullptr);
lv_obj_t *uiText(lv_obj_t *parent, const char *txt);
lv_obj_t *uiToggle(lv_obj_t *parent, const char *txt, bool on, lv_event_cb_t cb);
lv_obj_t *uiColumn(lv_obj_t *parent);                              // scrollable column under a header
}
