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
#include "ui/Lock.h"
#include "net/WifiManager.h"
#include "net/WebService.h"
#include "input/BleKeyboard.h"
#include "mesh/MeshCore.h"
#include "mesh/MeshFacade.h"

using namespace adrn;

static void onButton(Btn b, BtnEvent e) {
    lv_disp_trig_activity(nullptr);                  // a key press is use: no idle sleep or light-off in the middle of page turning
    if (b == Btn::Boot && e == BtnEvent::LongPress) sleepNow();
    if (screenLock.locked() || !shell.content()) return;   // nothing behind the PIN pad is reachable from the keys
    if (e == BtnEvent::Click && displayHandleButton()) return;   // a full-screen picture, card or sign closes first
    if (b == Btn::Home) shell.showLauncher();
    if (b == Btn::Side && e == BtnEvent::Click) shell.open(shell.appIndex("Mesh"));
    if (b == Btn::Side && e == BtnEvent::LongPress) lvport.requestFullClean();
    if (b == Btn::Boot && e == BtnEvent::Click) powerMenu();
}

// On battery, stop before the cell is empty: a brown-out in the middle of a card write or a panel refresh
// corrupts the card or leaves a half-drawn page. Voltage, not the gauge's percentage, decides.
static const uint16_t BATT_LOW_MV = 3450, BATT_EMPTY_MV = 3300;
static void batteryGuard() {
    static uint32_t last = 0; static uint8_t emptyReads = 0; static bool warned = false;
    if (millis() - last < 5000) return;              // the board reads the battery every 5 s
    last = millis();
    const BatteryInfo &b = power.last();
    if (b.usb || b.mv == 0 || b.mv >= BATT_LOW_MV) { emptyReads = 0; if (b.usb || b.mv >= BATT_LOW_MV + 100) warned = false; return; }
    if (!warned) { warned = true; Log.printf("[power] battery low, %u mV\n", b.mv); shell.toast("Battery low. Connect USB power soon.", 6000); }
    if (b.mv >= BATT_EMPTY_MV) { emptyReads = 0; return; }
    if (++emptyReads < 3) return;                    // three readings in a row: a load dip does not count
    Log.printf("[power] battery empty, %u mV, powering off\n", b.mv);
    Shell::showOffScreen("Battery empty", "Connect USB power to charge, then hold the PWR key.");
    display.powerOff();
    sleeper.flush(); storage.end();                  // an open note, contacts, and a clean card before the power goes
    if (power.powerOff()) delay(3000);               // battery path opens here
    sleeper.deep(0);                          // charger refused: sleep, BOOT wakes
}

void setup() {
    heap_caps_malloc_extmem_enable(4096);
    Log.begin();
    // Plugged into a computer with no program reading the port, every log line used to block for up to 100 ms
    // once the 256-byte buffer was full. A larger buffer and a 5 ms limit keep logging from stalling the UI.
    Serial.setTxBufferSize(4096);
    Serial.begin(115200);
    Serial.setTxTimeoutMs(5);
    Log.printf("\nADRN by Pentapod (pentapod.io) boot, wake=%d\n", (int)sleeper.lastWake());
    { Preferences pr; if (pr.begin("adrn", false)) { if (pr.getUChar("lora_v", 0) < 3) { pr.putUChar("lora_preset", LORA_PRESET_DEFAULT); pr.putUChar("lora_v", 3); } pr.end(); }   // preset table v3: the old default (915.8, SF10) matched no network; move everyone to the new default once
      bool meshOn = false; { Preferences mp; if (mp.begin("meshcore", false)) { meshOn = mp.getBool("on", false); mp.end(); } }   // LoRa is powered only while the mesh is switched on
      board.init(LORA_PRESETS[loraPresetIndex()].p, meshOn); }
    Rtc::applyTimeZone();                               // clock and file dates in local time
    buttons.onEvent(onButton);
    sleeper.beforeSleep = []() { notesFlush(); meshFlush(); };
    wifi.begin();
    web.begin();
    lvport.begin();
    if (sleeper.lastWake() == WakeSource::PowerOn || sleeper.lastWake() == WakeSource::Other) {    // deep-sleep wakes go straight back to the page
        shell.showSplash(esp_ota_get_app_description()->version);
        for (int i = 0; i < 6; i++) { lv_timer_handler(); lvport.tick(); delay(20); }
    }
    registerBuiltinApps();
    bleKb.begin();
    meshBegin([](const MsgView &m) { if (shell.currentApp() != shell.appIndex("Mesh")) { String t = "Mesh " + m.thread + "  " + m.sender + ": " + m.text.substring(0, 60); shell.toast(t.c_str(), 4000); } });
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
        if (!(dashboardLowPowerArmed() && sleeper.lastWake() == WakeSource::Timer)) screenLock.lock();   // every start and wake, when a PIN is set
    if (dashboardLowPowerArmed()) {
        if (sleeper.lastWake() == WakeSource::Timer) {
            // this path never reaches loop(): check the battery here, or days of timer wakes run the cell flat
            const BatteryInfo &b = power.last();
            if (!b.usb && b.mv && b.mv < BATT_EMPTY_MV) { dashboardArm(false); Shell::showOffScreen("Battery empty", "Connect USB power to charge, then hold the PWR key."); display.powerOff(); sleeper.flush(); storage.end(); if (power.powerOff()) delay(3000); sleeper.deep(0); }
            dashboardLowPowerCycle();                                                  // never returns
        }
        dashboardArm(false);                                                       // woken by the key: back to normal
    }
    if (sleeper.lastWake() == WakeSource::Button) readerResumeIfSleeping();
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
#ifndef ADRN_RELEASE   // test hooks: injected input and radio traffic are left out of release images
    if (line == "O") { if (!displaySleepPicture()) Shell::showOffScreen("Sleeping", "Press BOOT to wake."); return; }   // the sleep page without sleeping, for a screenshot; R restarts
    if (line == "C") {   // memory card write/read check
        const char *path = "/adrn/cardtest.tmp"; bool ok = false;
        File f = SD.open(path, FILE_WRITE); if (f) { for (int i = 0; i < 64; i++) f.println("ADRN card test 0123456789"); f.close(); }
        f = SD.open(path); if (f) { ok = f.size() == 64 * 27 && f.readStringUntil('\n').startsWith("ADRN card test"); f.close(); }
        SD.remove(path); Log.printf("[cmd] card test %s\n", ok ? "ok" : "FAILED"); return;
    }
    if (line.startsWith("LT")) { radio.selfTest(line.length() > 3 ? line.substring(3).toFloat() : 0); return; }   // radio self-test, optional TCXO voltage
    if (line == "GR") {   // raw GPS output for two seconds (GPS must be on)
        Log.printf("[cmd] gps raw, %u baud\n", (unsigned)gps.baud()); uint32_t t0 = millis();
        while (millis() - t0 < 2000) { while (Serial2.available()) Serial.write(Serial2.read()); delay(2); }
        Log.println("\n[cmd] gps raw end"); return;
    }
    if (line == "G0" || line == "G1") { board.setGps(line == "G1"); return; }
    if (line == "X0" || line == "X1") { McSettings s = meshcore.settings(); s.enabled = line == "X1"; meshcore.saveSettings(s); board.setLoRa(s.enabled); return; }
    if (line == "B") { onButton(Btn::Side, BtnEvent::Click); return; }
    if (line == "H") { onButton(Btn::Boot, BtnEvent::Click); return; }
    if (line == "PIN") { screenLock.settings(); return; }
    if (line == "LK") { screenLock.lock(); return; }
    if (line == "K") { onButton(Btn::Home, BtnEvent::Click); return; }
    if (line == "MC") { meshClearMessages(); Log.println("[cmd] mesh messages deleted"); return; }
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
#endif
}

void loop() {
    serialCommands();
    static uint32_t lastStatus = 0;
    // anything here that holds the loop for long freezes touch and the screen: name it in the log
    #define TIMED(name, call) { uint32_t t_ = millis(); call; t_ = millis() - t_; if (t_ > 150) Log.printf("[slow] %s held the loop for %lu ms\n", name, (unsigned long)t_); }
    TIMED("board", board.tick());
    TIMED("wifi", wifi.tick());
    TIMED("web", web.handle());
    TIMED("web tick", web.tick());
    TIMED("keyboard", bleKb.tick());
    TIMED("mesh", meshTick());
    #undef TIMED
    frontlight.tick(lv_disp_get_inactive_time(nullptr));
    lv_timer_handler();
    lvport.tick();
    if (millis() - lastStatus > 30000) { lastStatus = millis(); shell.refreshStatus(); }
    batteryGuard();
    if (g_idleSleepMin && lv_disp_get_inactive_time(nullptr) > (uint32_t)g_idleSleepMin * 60000UL && !display.held()
        && (!web.running() || millis() - web.lastActivity() > 120000) && !dashboardLowPowerArmed()) {
        Log.println("[power] idle, deep sleep"); sleepNow();
    }
    delay(5);
}
