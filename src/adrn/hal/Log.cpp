#include "Log.h"
namespace adrn {
LogTee Log;
void LogTee::begin(size_t bytes) { if (buf_) return; buf_ = (char *)(psramFound() ? ps_malloc(bytes) : malloc(bytes)); if (buf_) cap_ = bytes; }
// Tasks on both cores log (touch, radio, main loop): the ring buffer index is guarded.
static portMUX_TYPE logMux = portMUX_INITIALIZER_UNLOCKED;
size_t LogTee::write(uint8_t c) { return write(&c, 1); }
size_t LogTee::write(const uint8_t *b, size_t n) {
    if (buf_) { portENTER_CRITICAL(&logMux); for (size_t i = 0; i < n; i++) { buf_[head_] = b[i]; head_ = (head_ + 1) % cap_; if (!head_) wrapped_ = true; } portEXIT_CRITICAL(&logMux); }
    return Serial.write(b, n);
}
String LogTee::tail(size_t maxBytes) const {
    if (!buf_) return String();
    size_t avail = wrapped_ ? cap_ : head_; if (maxBytes > avail) maxBytes = avail;
    String s; s.reserve(maxBytes + 1);
    size_t start = (head_ + cap_ - maxBytes) % cap_;
    for (size_t i = 0; i < maxBytes; i++) s += buf_[(start + i) % cap_];
    int nl = s.indexOf('\n'); if (nl > 0 && (size_t)nl < s.length() - 1 && maxBytes == avail && !wrapped_) {} else if (nl > 0) s = s.substring(nl + 1);
    return s;
}
}
