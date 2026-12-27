// Bluetooth LE HID keyboard host: scan, bond, receive key reports, feed the active text field.
#pragma once
#include <Arduino.h>
#include <vector>
#include <functional>

namespace adrn {
struct BleKbDevice { String name; String addr; int rssi; };

class BleKeyboardHost {
public:
    void begin();                       // starts NimBLE, reconnects to the saved keyboard in the background
    void tick();                        // call from loop: delivers queued keys to the UI thread
    void scan(uint32_t seconds, std::function<void(const std::vector<BleKbDevice> &)> done);
    bool pair(const String &addr);      // connect + bond + subscribe; remembers the device
    void forget();                      // drop bond and saved address
    bool connected() const { return connected_; }
    String savedName() const;
    String savedAddr() const;
    String status() const;
    void onKeyEvent(void (*cb)()) { keyCb_ = cb; }
private:
    friend class KbClientCb;
    friend void bleNotify(void *, uint8_t *, size_t, bool);
    bool connectTo(const String &addr);
    static void reconnectTask(void *arg);
    void ensureStack();
    void handleReport(const uint8_t *d, size_t n);
    volatile bool connected_ = false;
    bool started_ = false;
    uint32_t lastReconnect_ = 0;
    uint8_t prevKeys_[6] = { 0 };
    void (*keyCb_)() = nullptr;
};
extern BleKeyboardHost bleKb;
}
