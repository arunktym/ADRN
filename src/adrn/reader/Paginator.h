// Lays out a cached plain-text book into pages with LVGL's own line breaker, so what the label
// draws is exactly what was measured. Page starts are indexed lazily and cached on the SD card.
#pragma once
#include <Arduino.h>
#include <lvgl.h>
#include <vector>
#include <SD.h>

namespace adrn {
class Paginator {
public:
    bool open(const String &cachePath, const lv_font_t *font, int width, int height, int lineSpace, int paraSpace, int fontId = 0);
    void close();
    uint32_t size() const { return size_; }
    int pageCount() const { return indexed_ ? (int)starts_.size() : -1; }   // -1 while unknown
    int pagesKnown() const { return starts_.size(); }
    bool indexed() const { return indexed_; }
    // Builds more of the index; returns true when finished. Call repeatedly (budget in ms).
    bool indexMore(uint32_t budgetMs);
    String pageText(int page);                      // text of page n (layouts on the fly if needed)
    int pageForOffset(uint32_t byteOffset);
    uint32_t pageStart(int page) const { return page < (int)starts_.size() ? starts_[page] : size_; }
    String layoutKey() const { return key_; }
private:
    uint32_t layoutPage(uint32_t start, String *textOut);   // returns next page start
    bool readAt(uint32_t off, char *buf, size_t n, size_t &got);
    File f_;
    uint32_t size_ = 0;
    const lv_font_t *font_ = nullptr;
    int width_ = 0, height_ = 0, lineSpace_ = 0, paraSpace_ = 0, linesPerPage_ = 0, lineH_ = 0;
    std::vector<uint32_t> starts_;
    bool indexed_ = false;
    bool err_ = false;            // a read failed: the index is not complete and must not be saved as if it were
    String key_, idxPath_;
    void saveIndex();
};
}
