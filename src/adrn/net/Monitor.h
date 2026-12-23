// Service monitor: HTTP(S), TCP and ping checks on a schedule, run in a background task.
#pragma once
#include <Arduino.h>
#include <vector>
#include <functional>

namespace adrn {
struct Check {
    String name; char type = 'h';        // 'h' http(s) GET, 't' tcp connect, 'p' icmp ping
    String target;                        // url, host:port, host
    uint16_t intervalMin = 5; String expect; bool insecure = false;
    // state
    bool known = false, up = false; uint32_t lastRun = 0, lastChange = 0; int latencyMs = -1; String error;
    uint32_t okCount = 0, failCount = 0, history = 0;   // history: 1 bit per run, newest in bit 0
};
class Monitor {
public:
    void begin();                         // loads /adrn/monitor.txt and starts the task
    void tick();                          // UI thread: delivers change events
    std::vector<Check> checks() const;    // snapshot
    size_t count() const;
    bool add(const Check &c);
    bool remove(size_t i);
    void runNow(size_t i);                // -1 (SIZE_MAX) = all
    void runAllBlocking(uint32_t maxMs);  // used by the low-power dashboard cycle
    int upCount() const; int downCount() const;
    void onChange(std::function<void(const Check &)> cb) { changeCb_ = cb; }
    static bool runCheck(Check &c);       // performs one check synchronously, updates state
private:
    void load(); void save();
    static void taskEntry(void *);
    void task();
    std::vector<Check> checks_;
    std::vector<Check> changed_;
    SemaphoreHandle_t mtx_ = nullptr;
    volatile int runReq_ = -2;            // -2 none, -1 all, n index
    std::function<void(const Check &)> changeCb_;
};
extern Monitor monitor;
}
