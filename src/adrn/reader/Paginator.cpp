#include "Paginator.h"
#include "../hal/Log.h"
#include <SD.h>

namespace adrn {
static const size_t CHUNK = 12288;      // max bytes read for one page layout

bool Paginator::open(const String &cachePath, const lv_font_t *font, int width, int height, int lineSpace, int paraSpace, int fontId) {
    close(); err_ = false;
    f_ = SD.open(cachePath); if (!f_) return false;
    size_ = f_.size(); font_ = font; width_ = width; height_ = height; lineSpace_ = lineSpace; paraSpace_ = paraSpace;
    lineH_ = lv_font_get_line_height(font) + lineSpace;
    linesPerPage_ = height / lineH_; if (linesPerPage_ < 1) linesPerPage_ = 1;
    char k[64]; snprintf(k, sizeof k, "%p-%d-%d-%d-%d", (void *)font, width, height, lineSpace, paraSpace); key_ = k;
    // font identity and line spacing are part of the name: two faces with the same line height break lines differently
    idxPath_ = cachePath.substring(0, cachePath.lastIndexOf('.')) + ".v3-" + String(fontId) + "-" + String(lineH_) + "-" + String(width) + "-" + String(height) + "-" + String(paraSpace) + ".idx";
    starts_.clear(); starts_.push_back(0); indexed_ = false;
    File idx = SD.open(idxPath_);
    if (idx) {
        // a page is at least one byte: more entries than bytes, a size that is not whole entries, or starts that do
        // not rise mean a damaged file (power lost while writing, card error)
        uint32_t n = idx.size() / 4; bool good = n > 0 && idx.size() % 4 == 0 && n <= size_ + 1;
        if (good) { starts_.resize(n); good = idx.read((uint8_t *)starts_.data(), n * 4) == n * 4 && starts_[0] == 0; }
        idx.close();
        for (uint32_t i = 1; good && i < n; i++) if (starts_[i] <= starts_[i - 1] || starts_[i] >= size_) good = false;
        if (good) indexed_ = true; else { starts_.clear(); starts_.push_back(0); SD.remove(idxPath_); }
    }
    return true;
}
void Paginator::close() { if (f_) f_.close(); starts_.clear(); starts_.push_back(0); indexed_ = false; }   // never empty: callers use back()
bool Paginator::readAt(uint32_t off, char *buf, size_t n, size_t &got) { if (!f_.seek(off)) return false; got = f_.read((uint8_t *)buf, n); return true; }

// lays out one page starting at byte offset start; returns the offset where the next page begins
uint32_t Paginator::layoutPage(uint32_t start, String *textOut) {
    if (start >= size_) return size_;
    char *buf = (char *)malloc(CHUNK + 1); if (!buf) { err_ = true; return size_; }
    size_t got = 0; if (!readAt(start, buf, CHUNK, got) || got == 0) { err_ = true; free(buf); return size_; }   // not the end of the book: a failed read
    buf[got] = 0;
    // do not cut a UTF-8 sequence at the end of the chunk
    if (got == CHUNK) { size_t cut = got; while (cut > got - 4 && (buf[cut - 1] & 0xC0) == 0x80) cut--; if (cut > 0 && (buf[cut - 1] & 0x80)) cut--; buf[cut] = 0; got = cut; }
    uint32_t pos = 0; int usedH = 0; String text;
    while (pos < got) {
        // paragraph: text up to the next '\n'
        char *nl = strchr(buf + pos, '\n'); uint32_t paraEnd = nl ? (uint32_t)(nl - buf) : got;
        if (paraEnd == pos) {                                 // blank line(s) = one paragraph gap, drawn as one empty line
            uint32_t q = pos; while (q < got && buf[q] == '\n') q++;
            if (q >= got) { pos = q; break; }
            if (text.length() == 0 && textOut) { pos = q; continue; }   // never start a page with a gap
            if (usedH + lineH_ + lineH_ > height_) { pos = q; break; } // a gap must be followed by at least one line
            if (textOut) text += '\n';
            usedH += lineH_; pos = q; continue;
        }
        char save = buf[paraEnd]; buf[paraEnd] = 0;
        uint32_t p = pos;
        while (p < paraEnd) {
            if (usedH + lineH_ > height_) break;
            lv_coord_t used; uint32_t len = _lv_txt_get_next_line(buf + p, font_, 0, width_, &used, LV_TEXT_FLAG_NONE);
            if (len == 0) len = 1;
            if (textOut) { text.concat(buf + p, len); if (p + len < paraEnd) text += '\n'; }
            p += len; usedH += lineH_;
        }
        buf[paraEnd] = save;
        if (p < paraEnd) { pos = p; break; }                  // page full mid-paragraph
        pos = paraEnd; if (nl) { pos++; if (textOut) text += '\n'; }
        if (usedH + lineH_ > height_) break;
    }
    // skip whitespace-only tail so pages never start with blank lines
    while (pos < got && (buf[pos] == ' ' || buf[pos] == '\n')) pos++;
    free(buf);
    if (textOut) { while (text.endsWith("\n")) text.remove(text.length() - 1); *textOut = text; }
    return start + pos;
}
bool Paginator::indexMore(uint32_t budgetMs) {
    if (indexed_) return true;
    uint32_t t0 = millis();
    while (millis() - t0 < budgetMs) {
        uint32_t last = starts_.back();
        uint32_t next = layoutPage(last, nullptr);
        if (next >= size_ || next <= last) { if (!err_) { indexed_ = true; saveIndex(); Log.printf("[book] indexed %u pages\n", (unsigned)starts_.size()); } return true; }
        starts_.push_back(next);
    }
    return false;
}
void Paginator::saveIndex() { File idx = SD.open(idxPath_, FILE_WRITE); if (idx) { idx.write((const uint8_t *)starts_.data(), starts_.size() * 4); idx.close(); } }
String Paginator::pageText(int page) {
    if (page < 0) page = 0;
    while ((int)starts_.size() <= page && !indexed_) { uint32_t last = starts_.back(); uint32_t next = layoutPage(last, nullptr); if (next >= size_ || next <= last) { if (!err_) { indexed_ = true; saveIndex(); } break; } starts_.push_back(next); }
    if (page >= (int)starts_.size()) page = starts_.size() - 1;
    String t; layoutPage(starts_[page], &t); return t;
}
int Paginator::pageForOffset(uint32_t off) {
    while (!indexed_ && starts_.back() < off) { uint32_t last = starts_.back(); uint32_t next = layoutPage(last, nullptr); if (next >= size_ || next <= last) { if (!err_) { indexed_ = true; saveIndex(); } break; } starts_.push_back(next); }
    int lo = 0; for (size_t i = 0; i < starts_.size(); i++) if (starts_[i] <= off) lo = i; return lo;
}
}
