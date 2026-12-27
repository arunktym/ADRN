// Book text extraction: EPUB, FB2, HTML, TXT, MD -> plain UTF-8 text cached on the SD card.
#pragma once
#include <Arduino.h>
#include <functional>

namespace adrn {
struct BookInfo { String path; String title; String author; String format; uint32_t sizeKB = 0; };
class Book {
public:
    static bool isBook(const String &name);
    static String formatOf(const String &path);
    static String cacheId(const String &path);                 // stable id for cache file names
    // Ensures /adrn/cache/<id>.txt exists; progress(0..100). Returns the cache path or empty.
    static String prepare(const String &path, std::function<void(int)> progress);
    static BookInfo info(const String &path);                  // cheap: title from file name, format, size
    // HTML/XHTML -> text with paragraph breaks, streamed by chunks (keeps state across calls).
    class HtmlToText {
    public:
        void feed(const char *data, size_t n, Print &out);
        void finish(Print &out);
    private:
        String tag_, ent_; int state_ = 0; bool skip_ = false, pendingSpace_ = false, atLineStart_ = true; int newlines_ = 0; String skipTag_; char lastCh_ = 0;
        void emit(Print &out, uint32_t cp);
        void para(Print &out, int n);
    };
};
}
