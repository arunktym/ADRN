#include "Zip.h"
#include "../hal/Log.h"
#include <rom/miniz.h>

namespace adrn {
static uint16_t rd16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

bool ZipReader::open(const String &path) {
    close();
    f_ = SD.open(path); if (!f_) return false;
    uint32_t size = f_.size(); if (size < 22) return false;
    // find end of central directory (search last 64 KB)
    uint32_t tail = size < 65557 ? size : 65557; uint8_t *buf = (uint8_t *)malloc(tail); if (!buf) return false;
    f_.seek(size - tail); f_.read(buf, tail);
    int eocd = -1; for (int i = tail - 22; i >= 0; i--) if (rd32(buf + i) == 0x06054b50) { eocd = i; break; }
    if (eocd < 0) { free(buf); Log.println("[zip] no central directory"); return false; }
    uint16_t count = rd16(buf + eocd + 10); uint32_t cdSize = rd32(buf + eocd + 12), cdOff = rd32(buf + eocd + 16);
    free(buf);
    if (cdSize == 0 || cdSize > size || cdOff > size - cdSize) { Log.println("[zip] bad central directory"); return false; }
    uint8_t *cd = (uint8_t *)ps_malloc(cdSize); if (!cd) return false;
    f_.seek(cdOff); if (f_.read(cd, cdSize) != cdSize) { free(cd); return false; }
    uint32_t p = 0;
    for (uint16_t i = 0; i < count && p + 46 <= cdSize; i++) {
        if (rd32(cd + p) != 0x02014b50) break;
        ZipEntry e; e.method = rd16(cd + p + 10); e.compSize = rd32(cd + p + 20); e.size = rd32(cd + p + 24);
        uint16_t nl = rd16(cd + p + 28), el = rd16(cd + p + 30), cl = rd16(cd + p + 32); e.localOffset = rd32(cd + p + 42);
        if (p + 46 + (uint32_t)nl > cdSize) break;       // name runs past the directory: damaged or hostile archive
        e.name = ""; e.name.reserve(nl); for (uint16_t k = 0; k < nl; k++) e.name += (char)cd[p + 46 + k];
        entries_.push_back(e);
        p += 46 + nl + el + cl;
    }
    free(cd);
    return !entries_.empty();
}
void ZipReader::close() { if (f_) f_.close(); entries_.clear(); }
const ZipEntry *ZipReader::find(const String &name) const { for (auto &e : entries_) if (e.name == name) return &e; return nullptr; }

bool ZipReader::extract(const ZipEntry &e, std::function<bool(const uint8_t *, size_t)> sink) {
    uint8_t lh[30]; f_.seek(e.localOffset); if (f_.read(lh, 30) != 30 || rd32(lh) != 0x04034b50) return false;
    uint32_t data = e.localOffset + 30 + rd16(lh + 26) + rd16(lh + 28);
    f_.seek(data);
    if (e.method == 0) {
        uint8_t buf[2048]; uint32_t left = e.size;
        while (left) { size_t n = f_.read(buf, left < sizeof buf ? left : sizeof buf); if (!n) return false; if (!sink(buf, n)) return false; left -= n; }
        return true;
    }
    if (e.method != 8) { Log.printf("[zip] unsupported method %u\n", e.method); return false; }
    tinfl_decompressor *inf = (tinfl_decompressor *)ps_malloc(sizeof(tinfl_decompressor)); if (!inf) return false;
    tinfl_init(inf);
    const size_t DICT = 32768; uint8_t *dict = (uint8_t *)ps_malloc(DICT); uint8_t *in = (uint8_t *)ps_malloc(4096);
    if (!dict || !in) { free(inf); free(dict); free(in); return false; }
    size_t inLen = 0, inPos = 0, dictPos = 0; uint32_t compLeft = e.compSize; bool ok = true;
    // A crafted or damaged archive must not unpack without end: stop at the size the archive states (and at 32 MB
    // whatever it states), and stop when the decoder makes no progress.
    const uint64_t maxOut = e.size < 32UL * 1024 * 1024 ? (uint64_t)e.size : 32ULL * 1024 * 1024; uint64_t outTotal = 0; int stalled = 0;
    for (;;) {
        if (inPos == inLen) { inLen = f_.read(in, compLeft < 4096 ? compLeft : 4096); inPos = 0; compLeft -= inLen; }
        size_t inBytes = inLen - inPos, outBytes = DICT - dictPos;
        tinfl_status st = tinfl_decompress(inf, in + inPos, &inBytes, dict, dict + dictPos, &outBytes, (compLeft || inPos + inBytes < inLen) ? TINFL_FLAG_HAS_MORE_INPUT : 0);
        inPos += inBytes;
        outTotal += outBytes; if (outTotal > maxOut) { Log.println("[zip] entry larger than stated, stopped"); ok = false; break; }
        if (inBytes == 0 && outBytes == 0) { if (++stalled > 2) { ok = false; break; } } else stalled = 0;
        if (outBytes && !sink(dict + dictPos, outBytes)) { ok = false; break; }
        dictPos = (dictPos + outBytes) & (DICT - 1);
        if (st == TINFL_STATUS_DONE) break;
        if (st < 0) { Log.printf("[zip] inflate error %d\n", (int)st); ok = false; break; }
        if (st == TINFL_STATUS_NEEDS_MORE_INPUT && inLen == 0) { ok = false; break; }
    }
    free(inf); free(dict); free(in);
    return ok;
}
String ZipReader::readString(const String &name, size_t maxBytes) {
    const ZipEntry *e = find(name); if (!e) return String();
    String s; s.reserve(e->size < maxBytes ? e->size : maxBytes);
    extract(*e, [&](const uint8_t *d, size_t n) { if (s.length() + n > maxBytes) return false; for (size_t i = 0; i < n; i++) s += (char)d[i]; return true; });
    return s;
}
}
