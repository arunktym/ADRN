#include "../hal/Log.h"
#include "BleKeyboard.h"
#include "../ui/AdrnKeyboard.h"
#include "../ui/Lock.h"
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <lvgl.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

namespace adrn {
BleKeyboardHost bleKb;
static const char *NS = "adrn";
static NimBLEUUID HID_SVC((uint16_t)0x1812), REPORT_CHR((uint16_t)0x2A4D), REPORT_REF((uint16_t)0x2908), PROTO_MODE((uint16_t)0x2A4E);
static NimBLEClient *client = nullptr;
static QueueHandle_t keyQ = nullptr;          // 32-bit items: bit 31 = LVGL key, else unicode char
static std::vector<BleKbDevice> found;
static std::function<void(const std::vector<BleKbDevice> &)> scanDone;

// HID usage -> ASCII (US layout). index = usage, [0] plain [1] shifted
static const char KEYS[][2] = {
    {0,0},{0,0},{0,0},{0,0},{'a','A'},{'b','B'},{'c','C'},{'d','D'},{'e','E'},{'f','F'},{'g','G'},{'h','H'},{'i','I'},{'j','J'},{'k','K'},{'l','L'},
    {'m','M'},{'n','N'},{'o','O'},{'p','P'},{'q','Q'},{'r','R'},{'s','S'},{'t','T'},{'u','U'},{'v','V'},{'w','W'},{'x','X'},{'y','Y'},{'z','Z'},
    {'1','!'},{'2','@'},{'3','#'},{'4','$'},{'5','%'},{'6','^'},{'7','&'},{'8','*'},{'9','('},{'0',')'},
    {'\n','\n'},{27,27},{8,8},{'\t','\t'},{' ',' '},{'-','_'},{'=','+'},{'[','{'},{']','}'},{'\\','|'},{'#','~'},{';',':'},{'\'','"'},{'`','~'},{',','<'},{'.','>'},{'/','?'},
};

class KbClientCb : public NimBLEClientCallbacks {
    void onConnect(NimBLEClient *c) override { Log.println("[blekb] connected"); c->updateConnParams(12, 24, 0, 400); }
    void onDisconnect(NimBLEClient *) override { Log.println("[blekb] disconnected"); bleKb.connected_ = false; }
    uint32_t onPassKeyRequest() override { return 0; }
    bool onConfirmPIN(uint32_t pin) override { Log.printf("[blekb] confirm pin %06u\n", pin); return true; }
    void onAuthenticationComplete(ble_gap_conn_desc *d) override { Log.printf("[blekb] auth %s bonded=%d\n", d->sec_state.encrypted ? "ok" : "FAILED", d->sec_state.bonded); }
};
static KbClientCb clientCb;

void bleNotify(void *, uint8_t *data, size_t len, bool) { bleKb.handleReport(data, len); }

void BleKeyboardHost::handleReport(const uint8_t *d, size_t n) {
    if (n < 8) return;                      // boot/report-mode keyboard report: mods, reserved, 6 keys
    if (n > 8) d = d + (n - 8);            // some keyboards prepend a report id
    uint8_t mods = d[0]; bool shift = mods & 0x22; bool ctrl = mods & 0x11;
    for (int i = 2; i < 8; i++) {
        uint8_t k = d[i]; if (!k) continue;
        bool wasDown = false; for (int j = 0; j < 6; j++) if (prevKeys_[j] == k) wasDown = true;
        if (wasDown) continue;
        uint32_t ev = 0;
        switch (k) {
            case 0x28: case 0x58: ev = 0x80000000 | LV_KEY_ENTER; break;
            case 0x29: ev = 0x80000000 | LV_KEY_ESC; break;
            case 0x2A: ev = 0x80000000 | LV_KEY_BACKSPACE; break;
            case 0x4C: ev = 0x80000000 | LV_KEY_DEL; break;
            case 0x4F: ev = 0x80000000 | LV_KEY_RIGHT; break;
            case 0x50: ev = 0x80000000 | LV_KEY_LEFT; break;
            case 0x51: ev = 0x80000000 | LV_KEY_DOWN; break;
            case 0x52: ev = 0x80000000 | LV_KEY_UP; break;
            case 0x4A: ev = 0x80000000 | LV_KEY_HOME; break;
            case 0x4D: ev = 0x80000000 | LV_KEY_END; break;
            default:
                if (k < sizeof(KEYS) / 2 && KEYS[k][0] && !ctrl) ev = (uint8_t)KEYS[k][shift ? 1 : 0];
        }
        if (ev && keyQ) xQueueSend(keyQ, &ev, 0);
    }
    memcpy(prevKeys_, d + 2, 6);
}

void BleKeyboardHost::ensureStack() {
    if (started_) return;
    NimBLEDevice::init("ADRN");
    NimBLEDevice::setPower(ESP_PWR_LVL_P6);
    NimBLEDevice::setSecurityAuth(true, false, true);                  // bond, no MITM, secure connections
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);          // "just works" pairing
    started_ = true;
    Log.printf("[blekb] stack up, heap %u\n", ESP.getFreeHeap());
}
void BleKeyboardHost::begin() {
    keyQ = xQueueCreate(64, sizeof(uint32_t));
    if (!savedAddr().isEmpty()) ensureStack();                          // otherwise Bluetooth stays off (saves ~30 KB RAM)
    Log.printf("[blekb] saved=%s\n", savedAddr().c_str());
}

String BleKeyboardHost::savedAddr() const { Preferences p; p.begin(NS, true); String s = p.isKey("ble_kb") ? p.getString("ble_kb", "") : String(); p.end(); return s; }
String BleKeyboardHost::savedName() const { Preferences p; p.begin(NS, true); String s = p.isKey("ble_kbname") ? p.getString("ble_kbname", "") : String(); p.end(); return s; }
String BleKeyboardHost::status() const {
    String a = savedAddr();
    if (a.isEmpty()) return "No keyboard paired";
    return (connected_ ? "Connected: " : "Paired (not connected): ") + savedName();
}

class ScanCb : public NimBLEAdvertisedDeviceCallbacks {
    void onResult(NimBLEAdvertisedDevice *d) override {
        if (!d->isAdvertisingService(HID_SVC) && !(d->haveAppearance() && (d->getAppearance() >> 6) == 0x0F)) return;
        String addr = d->getAddress().toString().c_str();
        for (auto &f : found) if (f.addr == addr) { f.rssi = d->getRSSI(); if (f.name.isEmpty() && d->haveName()) f.name = d->getName().c_str(); return; }
        BleKbDevice dev; dev.addr = addr; dev.rssi = d->getRSSI(); dev.name = d->haveName() ? d->getName().c_str() : "Keyboard";
        found.push_back(dev);
        Log.printf("[blekb] found %s %s %d\n", dev.name.c_str(), addr.c_str(), dev.rssi);
    }
};
static ScanCb scanCb;
static volatile bool scanFinished = false;
void BleKeyboardHost::scan(uint32_t seconds, std::function<void(const std::vector<BleKbDevice> &)> done) {
    ensureStack();
    found.clear(); scanDone = done; scanFinished = false;
    NimBLEScan *s = NimBLEDevice::getScan();
    s->setAdvertisedDeviceCallbacks(&scanCb, false);
    s->setActiveScan(true); s->setInterval(45); s->setWindow(30);
    if (!s->start(seconds, [](NimBLEScanResults) { scanFinished = true; }, false)) scanFinished = true;   // refused (a reconnect is in progress): report an empty result, or the page waits for ever
}

// Reconnecting blocks for up to 16 s when the keyboard is switched off or out of range, so it runs in its own task.
static volatile bool reconnecting = false;
void BleKeyboardHost::reconnectTask(void *arg) { String *a = (String *)arg; bleKb.connectTo(*a); delete a; reconnecting = false; vTaskDelete(nullptr); }

bool BleKeyboardHost::connectTo(const String &addr) {
    ensureStack();
    if (!client) { client = NimBLEDevice::createClient(); client->setClientCallbacks(&clientCb, false); client->setConnectTimeout(8); }
    if (client->isConnected()) {
        if (String(client->getPeerAddress().toString().c_str()).equalsIgnoreCase(addr)) return true;
        client->disconnect(); delay(300);            // another keyboard is connected: pairing a new one must not report success and keep the old
    }
    NimBLEAddress a(std::string(addr.c_str()));
    bool ok = client->connect(a, true);
    if (!ok) { a = NimBLEAddress(std::string(addr.c_str()), BLE_ADDR_RANDOM); ok = client->connect(a, true); }
    if (!ok) { Log.println("[blekb] connect failed"); return false; }
    if (!client->secureConnection()) { Log.println("[blekb] secure failed"); client->disconnect(); return false; }
    NimBLERemoteService *svc = client->getService(HID_SVC);
    if (!svc) { Log.println("[blekb] no HID service"); client->disconnect(); return false; }
    NimBLERemoteCharacteristic *pm = svc->getCharacteristic(PROTO_MODE);
    if (pm && pm->canWriteNoResponse()) { uint8_t rep = 1; pm->writeValue(&rep, 1, false); }   // report protocol
    int subs = 0;
    for (auto *c : *svc->getCharacteristics(true)) {
        if (c->getUUID() != REPORT_CHR || !c->canNotify()) continue;
        NimBLERemoteDescriptor *ref = c->getDescriptor(REPORT_REF);
        if (ref) { NimBLEAttValue v = ref->readValue(); if (v.size() >= 2 && v[1] != 1) continue; }   // input reports only
        if (c->subscribe(true, bleNotify)) subs++;
    }
    Log.printf("[blekb] subscribed to %d input reports\n", subs);
    if (!subs) { client->disconnect(); return false; }
    connected_ = true; memset(prevKeys_, 0, 6);
    return true;
}

bool BleKeyboardHost::pair(const String &addr) {
    for (int i = 0; i < 180 && reconnecting; i++) delay(100);   // let a background reconnect finish first
    if (!connectTo(addr)) return false;
    String name = "Keyboard"; for (auto &f : found) if (f.addr == addr && !f.name.isEmpty()) name = f.name;
    Preferences p; p.begin(NS, false); p.putString("ble_kb", addr); p.putString("ble_kbname", name); p.end();
    return true;
}
void BleKeyboardHost::forget() {
    if (client && client->isConnected()) client->disconnect();
    NimBLEDevice::deleteAllBonds();
    Preferences p; p.begin(NS, false); p.remove("ble_kb"); p.remove("ble_kbname"); p.end();
    connected_ = false;
}

void BleKeyboardHost::tick() {
    if (!started_) return;
    if (scanFinished) { scanFinished = false; if (scanDone) { auto cb = scanDone; scanDone = nullptr; cb(found); } }
    uint32_t ev;
    while (keyQ && xQueueReceive(keyQ, &ev, 0) == pdTRUE) {
        if (screenLock.locked()) continue;           // nothing typed on a paired keyboard reaches a page behind the PIN pad
        if (ev & 0x80000000) AdrnKeyboard::externalKey(ev & 0x7fffffff); else AdrnKeyboard::externalChar(ev);
        lv_disp_trig_activity(nullptr);              // typing is use: no idle sleep in the middle of a sentence
        if (keyCb_) keyCb_();
    }
    // background reconnect to the saved keyboard (it advertises when a key is pressed)
    if (!connected_ && !scanDone && millis() - lastReconnect_ > 10000) {
        lastReconnect_ = millis();
        String a = savedAddr();
        if (!a.isEmpty() && !reconnecting && !NimBLEDevice::getScan()->isScanning()) {
            reconnecting = true;
            if (xTaskCreatePinnedToCore(reconnectTask, "blekb", 8192, new String(a), 1, nullptr, 1) != pdPASS) reconnecting = false;
        }
    }
}
}
