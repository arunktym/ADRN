#include "../hal/Log.h"
#include "Monitor.h"
#include "WifiManager.h"
#include <SD.h>
#include "Https.h"
#include <ping/ping_sock.h>

namespace adrn {
Monitor monitor;
static const char *FILE_PATH = "/adrn/monitor.txt";

static String esc(String s) { s.replace("\\", "\\\\"); s.replace("\t", "\\t"); s.replace("\n", "\\n"); return s; }
static String unesc(const String &s) { String o; for (size_t i = 0; i < s.length(); i++) { if (s[i] == '\\' && i + 1 < s.length()) { char c = s[++i]; o += c == 't' ? '\t' : c == 'n' ? '\n' : c; } else o += s[i]; } return o; }

void Monitor::load() {
    checks_.clear();
    File f = SD.open(FILE_PATH); if (!f) return;
    while (f.available()) {
        String line = f.readStringUntil('\n'); line.trim(); if (line.isEmpty() || line[0] == '#') continue;
        std::vector<String> parts; int s = 0; while (true) { int t = line.indexOf('\t', s); parts.push_back(line.substring(s, t < 0 ? line.length() : t)); if (t < 0) break; s = t + 1; }
        if (parts.size() < 4) continue;
        Check c; c.name = unesc(parts[0]); c.type = parts[1].length() ? parts[1][0] : 'h'; c.target = unesc(parts[2]); c.intervalMin = parts[3].toInt(); if (!c.intervalMin) c.intervalMin = 5;
        if (parts.size() > 4) c.expect = unesc(parts[4]); if (parts.size() > 5) c.insecure = parts[5] == "1";
        checks_.push_back(c);
    }
    f.close();
    Log.printf("[mon] %u check(s) loaded\n", (unsigned)checks_.size());
}
void Monitor::save() {
    if (!SD.exists("/adrn")) SD.mkdir("/adrn");
    File f = SD.open(FILE_PATH, FILE_WRITE); if (!f) return;
    f.println("# name\ttype\ttarget\tinterval_min\texpect\tinsecure");
    for (auto &c : checks_) f.printf("%s\t%c\t%s\t%u\t%s\t%d\n", esc(c.name).c_str(), c.type, esc(c.target).c_str(), c.intervalMin, esc(c.expect).c_str(), c.insecure ? 1 : 0);
    f.close();
}
void Monitor::begin() {
    mtx_ = xSemaphoreCreateMutex();
    load();
    xTaskCreatePinnedToCore(taskEntry, "monitor", 24576, this, 1, nullptr, 0);   // TLS handshakes need a deep stack
}
std::vector<Check> Monitor::checks() const { std::vector<Check> out; if (xSemaphoreTake(mtx_, pdMS_TO_TICKS(200))) { out = checks_; xSemaphoreGive(mtx_); } return out; }
size_t Monitor::count() const { return checks_.size(); }
int Monitor::upCount() const { int n = 0; for (auto &c : checks_) if (c.known && c.up) n++; return n; }
int Monitor::downCount() const { int n = 0; for (auto &c : checks_) if (c.known && !c.up) n++; return n; }
bool Monitor::add(const Check &c) { if (checks_.size() >= 24 || c.target.isEmpty()) return false; if (!xSemaphoreTake(mtx_, pdMS_TO_TICKS(2000))) return false; checks_.push_back(c); save(); xSemaphoreGive(mtx_); runReq_ = checks_.size() - 1; return true; }
bool Monitor::remove(size_t i) { if (i >= checks_.size()) return false; if (!xSemaphoreTake(mtx_, pdMS_TO_TICKS(2000))) return false; checks_.erase(checks_.begin() + i); save(); xSemaphoreGive(mtx_); return true; }
void Monitor::runNow(size_t i) { runReq_ = i == SIZE_MAX ? -1 : (int)i; }

// ---- the checks themselves ----
struct PingResult { volatile bool done = false; bool ok = false; uint32_t ms = 0; };
static void pingOk(esp_ping_handle_t h, void *a) { PingResult *r = (PingResult *)a; uint32_t t = 0; esp_ping_get_profile(h, ESP_PING_PROF_TIMEGAP, &t, sizeof t); r->ok = true; r->ms = t; }
static void pingEnd(esp_ping_handle_t h, void *a) { ((PingResult *)a)->done = true; }
static bool doPing(const String &host, int &latency, String &err) {
    IPAddress ip; if (!WiFi.hostByName(host.c_str(), ip)) { err = "DNS failed"; return false; }
    esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG(); cfg.count = 2; cfg.timeout_ms = 2000; cfg.interval_ms = 500;
    ip_addr_t target; target.type = IPADDR_TYPE_V4; target.u_addr.ip4.addr = (uint32_t)ip; cfg.target_addr = target;
    PingResult res; esp_ping_callbacks_t cbs = {}; cbs.cb_args = &res; cbs.on_ping_success = pingOk; cbs.on_ping_end = pingEnd;
    esp_ping_handle_t h; if (esp_ping_new_session(&cfg, &cbs, &h) != ESP_OK) { err = "ping init failed"; return false; }
    esp_ping_start(h); uint32_t t0 = millis(); while (!res.done && millis() - t0 < 6000) vTaskDelay(pdMS_TO_TICKS(20));
    esp_ping_stop(h); esp_ping_delete_session(h);
    if (!res.ok) { err = "no reply"; return false; }
    latency = res.ms; return true;
}
static bool doTcp(const String &target, int &latency, String &err) {
    int c = target.lastIndexOf(':'); if (c < 0) { err = "use host:port"; return false; }
    String host = target.substring(0, c); int port = target.substring(c + 1).toInt();
    WiFiClient cl; uint32_t t0 = millis(); bool ok = cl.connect(host.c_str(), port, 5000); latency = millis() - t0; cl.stop();
    if (!ok) err = "connection refused or timed out";
    return ok;
}
static bool doHttp(const Check &c, int &latency, String &err) {
    HttpsResult r = httpsGet(c.target, c.expect.length() ? 16384 : 0, 8000, c.insecure, "ADRN-monitor/1.0");
    latency = r.ms;
    bool ok = r.status >= 200 && r.status < 400;
    if (r.status < 0) err = r.error; else if (!ok) err = "HTTP " + String(r.status);
    if (ok && c.expect.length() && r.body.indexOf(c.expect) < 0) { ok = false; err = "text not found"; }
    return ok;
}
bool Monitor::runCheck(Check &c) {
    int latency = -1; String err; bool ok = false;
    if (!wifi.connected()) { err = "no Wi-Fi"; }
    else if (c.type == 'p') ok = doPing(c.target, latency, err);
    else if (c.type == 't') ok = doTcp(c.target, latency, err);
    else ok = doHttp(c, latency, err);
    bool changed = !c.known || c.up != ok;
    c.known = true; c.up = ok; c.lastRun = millis(); c.latencyMs = ok ? latency : -1; c.error = ok ? "" : err;
    if (ok) c.okCount++; else c.failCount++;
    c.history = (c.history << 1) | (ok ? 1 : 0);
    if (changed) c.lastChange = millis();
    Log.printf("[mon] %s: %s %s%s\n", c.name.c_str(), ok ? "up" : "DOWN", ok ? (String(latency) + " ms").c_str() : err.c_str(), changed ? " (changed)" : "");
    return changed;
}
void Monitor::taskEntry(void *self) { ((Monitor *)self)->task(); }
void Monitor::task() {
    vTaskDelay(pdMS_TO_TICKS(8000));
    for (;;) {
        int req = runReq_; runReq_ = -2;
        for (size_t i = 0; i < checks_.size(); i++) {
            Check c; if (!xSemaphoreTake(mtx_, pdMS_TO_TICKS(500))) continue; if (i >= checks_.size()) { xSemaphoreGive(mtx_); break; } c = checks_[i]; xSemaphoreGive(mtx_);
            bool due = !c.known || millis() - c.lastRun >= (uint32_t)c.intervalMin * 60000UL || req == -1 || req == (int)i;
            if (!due) continue;
            bool changed = runCheck(c);
            if (xSemaphoreTake(mtx_, pdMS_TO_TICKS(500))) { if (i < checks_.size() && checks_[i].target == c.target) { checks_[i] = c; if (changed) changed_.push_back(c); } xSemaphoreGive(mtx_); }
            vTaskDelay(pdMS_TO_TICKS(50));
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
void Monitor::runAllBlocking(uint32_t maxMs) {
    uint32_t t0 = millis();
    for (size_t i = 0; i < checks_.size() && millis() - t0 < maxMs; i++) { Check c = checks_[i]; runCheck(c); if (xSemaphoreTake(mtx_, pdMS_TO_TICKS(500))) { checks_[i] = c; xSemaphoreGive(mtx_); } }
}
void Monitor::tick() {
    if (changed_.empty() || !changeCb_) return;
    std::vector<Check> ev; if (xSemaphoreTake(mtx_, pdMS_TO_TICKS(50))) { ev.swap(changed_); xSemaphoreGive(mtx_); }
    for (auto &c : ev) changeCb_(c);
}
}
