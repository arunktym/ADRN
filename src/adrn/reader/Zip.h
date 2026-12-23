// Minimal ZIP reader for EPUB: central directory lookup + stored/deflate extraction via the ROM's miniz.
#pragma once
#include <Arduino.h>
#include <SD.h>
#include <vector>
#include <functional>

namespace adrn {
struct ZipEntry { String name; uint32_t compSize, size, localOffset; uint16_t method; };
class ZipReader {
public:
    bool open(const String &path);
    void close();
    const std::vector<ZipEntry> &entries() const { return entries_; }
    const ZipEntry *find(const String &name) const;
    // Streams the decompressed bytes of an entry to sink; returns false on error.
    bool extract(const ZipEntry &e, std::function<bool(const uint8_t *, size_t)> sink);
    String readString(const String &name, size_t maxBytes = 262144);
private:
    File f_;
    std::vector<ZipEntry> entries_;
};
}
