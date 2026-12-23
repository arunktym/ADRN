#include "hal/Log.h"
#include <esp_heap_caps.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
// ADRN entry point
#include <Arduino.h>
#include "hal/Board.h"
#include "ui/LvglPort.h"
#include "ui/Shell.h"
#include "apps/Apps.h"
#include "ui/Calibrate.h"
#include "ui/QuickPanel.h"
#include "net/WifiManager.h"
#include "net/WebService.h"
#include "input/BleKeyboard.h"
#include "net/Monitor.h"
#include "mesh/MeshCore.h"
#include "mesh/MeshFacade.h"
#include "apps/Apps.h"

using namespace adrn;

static void onButton(Btn b, BtnEvent e) {
    if (b == Btn::Side && e == BtnEvent::Click) { if (shell.currentApp() >= 0) shell.back(); else lvport.requestFullClean(); }
    if (b == Btn::Side && e == BtnEvent::LongPress) lvport.requestFullClean();
    if (b == Btn::Boot && e == BtnEvent::LongPress) { shell.toast("Sleeping. BOOT or touch wakes."); lv_timer_handler(); delay(1500); sleeper.deep(0, true); }
    if (b == Btn::Boot && e == BtnEvent::Click) shell.back();
}

void setup() {
    heap_caps_malloc_extmem_enable(4096);
    Log.begin();
    Serial.begin(115200);
    uint32_t w = millis(); while (!Serial && millis() - w < 1500) delay(10);
    Log.printf("\nADRN boot, wake=%d\n", (int)sleeper.lastWake());
    { Preferences pr; if (pr.begin("adrn", false)) { if (pr.getUChar("lora_v", 0) < 2) { pr.putUChar("lora_preset", LORA_PRESET_DEFAULT); pr.putUChar("lora_v", 2); } pr.end(); }   // preset table v2 (MeshCore first)
      board.init(LORA_PRESETS[loraPresetIndex()].p); }
    Rtc::applyTimeZone();                               // clock and file dates in local time
    buttons.onEvent(onButton);
    wifi.begin();
    web.begin();
    lvport.begin();
    if (sleeper.lastWake() == WakeSource::PowerOn || sleeper.lastWake() == WakeSource::Other) {    // deep-sleep wakes go straight back to the page
        shell.showSplash(esp_ota_get_app_description()->version);
        for (int i = 0; i < 6; i++) { lv_timer_handler(); lvport.tick(); delay(20); }
    }
    registerBuiltinApps();
    bleKb.begin();
    monitor.begin();
    meshBegin([](const MsgView &m) { if (shell.currentApp() != shell.appIndex("Mesh")) { String t = "Mesh " + m.thread + "  " + m.sender + ": " + m.text.substring(0, 60); shell.toast(t.c_str(), 4000); } });
    monitor.onChange([](const Check &c) { char b[120]; snprintf(b, sizeof b, "%s %s: %s", c.name.c_str(), c.up ? "is back UP" : "is DOWN", c.up ? "" : c.error.c_str()); shell.toast(b, c.up ? 4000 : 8000); });
    Insets in = Calibrate::load();
    if (!in.valid) {
        Log.println("[ui] no calibration stored, starting corner calibration");
        calibrate.start([](const Insets &) { delay(1500); ESP.restart(); });
    } else {
        if (display.landscape()) { Insets l; l.left = in.top; l.right = in.bottom; l.top = in.right; l.bottom = in.left; l.valid = true; in = l; }   // glass edges rotate with the screen
        Log.printf("[ui] insets top %d bottom %d left %d right %d (%s)\n", in.top, in.bottom, in.left, in.right, display.landscape() ? "landscape" : "portrait");
        shell.begin(in.top, in.bottom, in.left, in.right);
        shell.refreshStatus();
        shell.showLauncher();
        quickPanel.attach(lv_scr_act());
    if (dashboardLowPowerArmed()) {
        if (sleeper.lastWake() == WakeSource::Timer) dashboardLowPowerCycle();     // never returns
        dashboardArm(false);                                                       // touch or button: back to normal
    }
    if (sleeper.lastWake() == WakeSource::Button || sleeper.lastWake() == WakeSource::Touch) readerResumeIfSleeping();
    }
    Log.printf("ADRN ready, heap %u psram %u\n", ESP.getFreeHeap(), ESP.getFreePsram());
}

static void serialCommands() {
    if (!Serial.available()) return;
    String line = Serial.readStringUntil('\n'); line.trim();
    if (line == "S") { display.dumpFramebuffer(); return; }
    if (line == "W") { web.start(); return; }
    if (line == "R") { Log.println("[cmd] restart"); delay(100); ESP.restart(); }
    if (line == "Z") { Rtc::applyTimeZone(); return; }   // logs zone and local time
    if (line == "B") { onButton(Btn::Side, BtnEvent::Click); return; }
    if (line == "H") { onButton(Btn::Boot, BtnEvent::Click); return; }
    if (line == "Q") { if (quickPanel.isOpen()) quickPanel.close(); else quickPanel.open(); return; }
    if (line == "N") { wifi.setAutoConnect(true); Log.println("[cmd] wifi auto-connect on"); return; }
    if (line == "L") { Display::setLandscape(!display.landscape()); Log.printf("[cmd] landscape %s, restarting\n", display.landscape() ? "off" : "on"); delay(100); ESP.restart(); }
    if (line == "A") { Log.printf("[cmd] flood advert %s\n", meshcore.sendAdvert(true) ? "sent" : "failed"); return; }
    if (line == "P") { Log.printf("[cmd] public hello %s\n", meshSend("hello from ADRN", "#Public") ? "sent" : "failed"); return; }
    if (line.startsWith("M ")) {   // inject a mesh packet given as hex (test only)
        uint8_t pkt[256]; size_t n = 0; const char *h = line.c_str() + 2;
        while (h[0] && h[1] && n < sizeof pkt) { unsigned v; if (sscanf(h, "%2x", &v) != 1) break; pkt[n++] = v; h += 2; }
        Log.printf("[cmd] mesh inject %u bytes\n", (unsigned)n); meshcore.handlePacket(pkt, n, 7.5f, -90.0f); return;
    }
    int x, y;
    if (sscanf(line.c_str() + 1, "%d %d", &x, &y) == 2) {
        char c = line[0];
        if (c == 'T') { touch.inject(x, y, true); touch.inject(x, y, true); delay(60); touch.inject(x, y, false); }
        else if (c == 'D') touch.inject(x, y, true);
        else if (c == 'U') touch.inject(x, y, false);
        Log.printf("[cmd] %c %d %d\n", c, x, y);
    }
}

void loop() {
    serialCommands();
    static uint32_t lastStatus = 0;
    board.tick();
    wifi.tick();
    web.handle();
    web.tick();
    bleKb.tick();
    monitor.tick();
    meshTick();
    frontlight.tick(lv_disp_get_inactive_time(nullptr));
    lv_timer_handler();
    lvport.tick();
    if (millis() - lastStatus > 30000) { lastStatus = millis(); shell.refreshStatus(); }
    if (g_idleSleepMin && lv_disp_get_inactive_time(nullptr) > (uint32_t)g_idleSleepMin * 60000UL && !display.held()
        && (!web.running() || millis() - web.lastActivity() > 120000) && !dashboardLowPowerArmed()) {
        Log.println("[power] idle, deep sleep"); shell.toast("Idle, going to sleep", 1500); lv_timer_handler(); lvport.tick(); delay(600); sleeper.deep(0, g_wakeTouch);
    }
    delay(5);
}
