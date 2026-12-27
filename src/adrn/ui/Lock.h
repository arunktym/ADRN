// Screen lock: an optional four-digit PIN, asked for at every start and every wake from sleep.
// It keeps a finder out of the screens. It is not encryption: the memory card and the flash chip stay readable
// to anyone who takes the device apart or connects it to a computer.
#pragma once
#include <Arduino.h>

namespace adrn {
class ScreenLock {
public:
    bool hasPin();
    bool locked() const;         // the PIN pad is up and nothing behind it may be used
    void lock();                 // ask for the PIN now; does nothing when no PIN is set
    void settings();             // set, change or remove the PIN; the current one is asked for first
};
extern ScreenLock screenLock;
}
