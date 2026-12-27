#include "../hal/Log.h"
#include "WifiManager.h"
#include <Preferences.h>
#include <esp_wifi.h>
#include <esp_sntp.h>
#include <time.h>
#include <algorithm>
#include "../hal/Rtc.h"

#ifndef ADRN_SEED_WIFI_SSID
#define ADRN_SEED_WIFI_SSID ""
#endif
#ifndef ADRN_SEED_WIFI_PASS
#define ADRN_SEED_WIFI_PASS ""
#endif

namespace adrn {
WifiManager wifi;
static const char *NS = "adrn";

static String randomToken(int n) {
    const char *alphabet = "abcdefghjkmnpqrstuvwxyz23456789";
    String s; for (int i = 0; i < n; i++) s += alphabet[esp_random() % 31];
    return s;
}

// known networks are stored as one blob: ssid \t pass \n ...
void WifiManager::load() {
    Preferences p; if (!p.begin(NS, false)) return;
    known_.clear();
    String blob = p.getString("wifi_known", "");
    int start = 0;
    while (start < (int)blob.length()) {
        int nl = blob.indexOf('\n', start); if (nl < 0) nl = blob.length();
        String line = blob.substring(start, nl); start = nl + 1;
        int tab = line.indexOf('\t'); if (tab <= 0) continue;
        known_.push_back({ line.substring(0, tab), line.substring(tab + 1) });
    }
    // migrate the single credential of earlier builds
    String oldSsid = p.isKey("wifi_ssid") ? p.getString("wifi_ssid", "") : String();
    if (oldSsid.length() && !findKnown(oldSsid) && p.getString("wifi_pass", "").length()) known_.push_back({ oldSsid, p.getString("wifi_pass", "") });
    // compiled seed (git-ignored secrets.ini) is added once, so a fresh device knows the home network
    if (strlen(ADRN_SEED_WIFI_SSID) && !findKnown(ADRN_SEED_WIFI_SSID)) known_.push_back({ ADRN_SEED_WIFI_SSID, ADRN_SEED_WIFI_PASS });
    autoConnect_ = p.getBool("wifi_auto", known_.size() > 0);
    apPass_ = p.getString("ap_pass", "");
    if (apPass_.length() < 8) { apPass_ = randomToken(10); p.putString("ap_pass", apPass_); }
    p.end();
    save();
    uint8_t mac[6]; esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    char b[24]; snprintf(b, sizeof b, "ADRN-%02X%02X", mac[4], mac[5]); apSsid_ = b;
}
void WifiManager::save() {
    Preferences p; if (!p.begin(NS, false)) return;
    String blob; for (auto &k : known_) blob += k.ssid + "\t" + k.pass + "\n";
    p.putString("wifi_known", blob); p.putBool("wifi_auto", autoConnect_);
    if (p.isKey("wifi_ssid")) p.remove("wifi_ssid"); if (p.isKey("wifi_pass")) p.remove("wifi_pass");
    p.end();
}
const KnownNet *WifiManager::findKnown(const String &ssid) const { for (auto &k : known_) if (k.ssid == ssid) return &k; return nullptr; }

static const char *reasonText(uint8_t r) {
    switch (r) {
        case 2: return "authentication expired"; case 15: return "handshake timeout (wrong password?)"; case 201: return "network not found";
        case 202: return "authentication failed"; case 203: return "association failed"; case 204: return "wrong password"; case 205: return "connection failed";
        case 8: return "left the network"; default: return "disconnected";
    }
}

void WifiManager::begin() {
    load();
    WiFi.onEvent([](WiFiEvent_t ev, WiFiEventInfo_t info) {
        if (ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            uint8_t r = info.wifi_sta_disconnected.reason;
            wifi.lastError_ = String(reasonText(r)) + " (" + String(r) + ")";
        } else if (ev == ARDUINO_EVENT_WIFI_STA_GOT_IP) wifi.lastError_ = "";
    });
    WiFi.persistent(false);
    WiFi.setHostname("adrn");
    WiFi.mode(WIFI_OFF);
    Log.printf("[wifi] %d known network(s), auto %d\n", known_.size(), autoConnect_);
    if (autoConnect_ && !known_.empty()) { autoScan_ = true; startScan(); }
}

// pick the strongest visible known network and connect to it
void WifiManager::autoPick() {
    auto nets = scanResults();
    for (auto &n : nets) { const KnownNet *k = findKnown(n.ssid); if (k) { Log.printf("[wifi] auto: %s (%d dBm)\n", k->ssid.c_str(), n.rssi); connect(k->ssid, k->pass, false); return; } }
    Log.println("[wifi] auto: no known network in range");
    if (!apActive_) WiFi.mode(WIFI_OFF);
}

bool WifiManager::connect(const String &ssid, const String &pass, bool remember) {
    if (ssid.isEmpty()) return false;
    if (remember) {
        bool found = false; for (auto &k : known_) if (k.ssid == ssid) { k.pass = pass; found = true; }
        if (!found) known_.push_back({ ssid, pass });
        autoConnect_ = true; save();
    }
    current_ = ssid;
    WiFi.mode(apActive_ ? WIFI_AP_STA : WIFI_STA);
    WiFi.setSleep(true);
    WiFi.begin(ssid.c_str(), pass.c_str());
    connecting_ = true; connectStart_ = millis(); timeSynced_ = false; lastError_ = "";
    Log.printf("[wifi] connecting to \"%s\"\n", ssid.c_str());
    return true;
}

void WifiManager::disconnect() { WiFi.disconnect(true, false); connecting_ = false; if (!apActive_) WiFi.mode(WIFI_OFF); }
void WifiManager::forget(const String &ssid) {
    known_.erase(std::remove_if(known_.begin(), known_.end(), [&](const KnownNet &k) { return k.ssid == ssid; }), known_.end());
    save();
    if (current_ == ssid) disconnect();
}
void WifiManager::setAutoConnect(bool on) { autoConnect_ = on; save(); if (on && !known_.empty() && !connected()) { autoScan_ = true; startScan(); } if (!on) disconnect(); }

// configTime() would overwrite TZ with UTC; configTzTime keeps the chosen zone
// SNTP reports when it has actually set the clock; the system time alone is no proof (the RTC already seeded it at boot)
static volatile bool ntpArrived = false;
static void ntpCb(struct timeval *) { ntpArrived = true; }
void WifiManager::onConnected() { sntp_set_time_sync_notification_cb(ntpCb); configTzTime(Rtc::timeZone().c_str(), "pool.ntp.org", "time.google.com"); }
void WifiManager::resyncTime() { timeSynced_ = false; if (connected()) onConnected(); }

void WifiManager::tick() {
    if (autoScan_ && scanDone()) { autoScan_ = false; autoPick(); }
    else if (autoScan_ && WiFi.scanComplete() == WIFI_SCAN_FAILED) autoScan_ = false;   // the scan failed or its result was taken by the Wi-Fi page: let the next retry start one
    if (connecting_ && connected()) { connecting_ = false; onConnected(); Log.printf("[wifi] connected %s ip %s\n", current_.c_str(), ip().c_str()); }
    if (connecting_ && millis() - connectStart_ > 25000) { connecting_ = false; if (lastError_.isEmpty()) lastError_ = "timeout"; Log.printf("[wifi] connect failed: %s\n", lastError_.c_str()); }
    if (!connecting_ && !autoScan_ && !connected() && autoConnect_ && !known_.empty() && !apActive_ && millis() - lastRetry_ > 60000) { lastRetry_ = millis(); autoScan_ = true; startScan(); }
    if (connected() && !timeSynced_) {
        if (ntpArrived) { ntpArrived = false; timeSynced_ = true; rtc.syncRtcFromSystem(); Log.println("[wifi] time synced from NTP, RTC updated"); }
    }
}

void WifiManager::startScan() { if (WiFi.getMode() == WIFI_OFF) WiFi.mode(WIFI_STA); WiFi.scanNetworks(true, false); }
bool WifiManager::scanDone() { return WiFi.scanComplete() >= 0; }
std::vector<WifiNet> WifiManager::scanResults() {
    std::vector<WifiNet> v; int n = WiFi.scanComplete();
    for (int i = 0; i < n; i++) {
        if (WiFi.SSID(i).isEmpty()) continue;
        bool dup = false; for (auto &w : v) if (w.ssid == WiFi.SSID(i)) { dup = true; break; }
        if (!dup) v.push_back({ WiFi.SSID(i), WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN });
    }
    std::sort(v.begin(), v.end(), [](const WifiNet &a, const WifiNet &b) { return a.rssi > b.rssi; });
    WiFi.scanDelete();
    return v;
}

void WifiManager::startSetupAp() {
    WiFi.mode(connected() ? WIFI_AP_STA : WIFI_AP);
    WiFi.softAP(apSsid_.c_str(), apPass_.c_str(), 1, 0, 2);
    apActive_ = true;
}
void WifiManager::stopSetupAp() { WiFi.softAPdisconnect(true); apActive_ = false; WiFi.mode(connected() ? WIFI_STA : WIFI_OFF); }
}
