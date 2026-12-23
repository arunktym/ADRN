// Wi-Fi station with a list of known networks, optional setup access point, NTP time sync.
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <vector>

namespace adrn {
struct WifiNet { String ssid; int rssi; bool open; };
struct KnownNet { String ssid; String pass; };

class WifiManager {
public:
    void begin();
    void tick();
    bool connect(const String &ssid, const String &pass, bool remember = true);
    void disconnect();
    void forget(const String &ssid);
    bool connected() const { return WiFi.status() == WL_CONNECTED; }
    bool connecting() const { return connecting_; }
    String ssid() const { return connected() || connecting_ ? current_ : String(); }
    String ip() const { return connected() ? WiFi.localIP().toString() : String(); }
    int rssi() const { return connected() ? WiFi.RSSI() : 0; }
    const std::vector<KnownNet> &known() const { return known_; }
    const KnownNet *findKnown(const String &ssid) const;
    bool autoConnect() const { return autoConnect_; }
    void setAutoConnect(bool on);
    String lastError() const { return lastError_; }

    void startScan();
    bool scanDone();
    std::vector<WifiNet> scanResults();     // also used internally to pick the strongest known network

    void startSetupAp();
    void stopSetupAp();
    bool apActive() const { return apActive_; }
    String apSsid() const { return apSsid_; }
    String apPassword() const { return apPass_; }
    bool timeSynced() const { return timeSynced_; }
    void resyncTime();           // ask NTP again (after a zone change or a manual set)

    String lastError_;   // written from the Wi-Fi event callback
private:
    std::vector<KnownNet> known_;
    String current_, apSsid_, apPass_;
    bool autoConnect_ = false, apActive_ = false, timeSynced_ = false, connecting_ = false, autoScan_ = false;
    uint32_t connectStart_ = 0, lastRetry_ = 0;
    void load(); void save();
    void onConnected();
    void autoPick();
};
extern WifiManager wifi;
}
