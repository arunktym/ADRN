#pragma once
#include <Arduino.h>
#include <SD.h>

namespace adrn {
class Storage {
public:
    bool begin();
    void end();              // unmount (safe to pull the card)
    bool mounted() const { return ok_; }
    uint64_t totalMB() const { return ok_ ? SD.totalBytes() >> 20 : 0; }
    uint64_t usedMB() const { return ok_ ? SD.usedBytes() >> 20 : 0; }
    uint64_t cardMB() const { return ok_ ? SD.cardSize() >> 20 : 0; }
    const char *cardTypeName() const;
    void ensureLayout();     // standard folders
    bool format();           // erases everything, remounts, recreates the folders
    uint32_t countFiles(const char *dir, uint64_t *bytes = nullptr) const;
private:
    bool ok_ = false;
};
extern Storage storage;
}
