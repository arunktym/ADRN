// Serial log tee: everything printed through Log also lands in a ring buffer the web UI can show.
#pragma once
#include <Arduino.h>
namespace adrn {
class LogTee : public Print {
public:
    void begin(size_t bytes = 16384);
    size_t write(uint8_t c) override;
    size_t write(const uint8_t *b, size_t n) override;
    String tail(size_t maxBytes = 8192) const;      // most recent text
private:
    char *buf_ = nullptr; size_t cap_ = 0, head_ = 0; bool wrapped_ = false;
};
extern LogTee Log;
}
