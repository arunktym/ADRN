#include "Book.h"
#include "Zip.h"
#include "../hal/Log.h"
#include <SD.h>

namespace adrn {
static const char *CACHE_DIR = "/adrn/cache";

bool Book::isBook(const String &name) {
    String l = name; l.toLowerCase();
    return l.endsWith(".txt") || l.endsWith(".md") || l.endsWith(".epub") || l.endsWith(".fb2") || l.endsWith(".html") || l.endsWith(".htm") || l.endsWith(".xhtml");
}
String Book::formatOf(const String &path) { String l = path.substring(path.lastIndexOf('.') + 1); l.toUpperCase(); if (l == "HTM" || l == "XHTML") l = "HTML"; return l; }
String Book::cacheId(const String &path) {
    uint32_t h = 2166136261u; for (size_t i = 0; i < path.length(); i++) { h ^= (uint8_t)path[i]; h *= 16777619u; }
    File f = SD.open(path); uint32_t sz = f ? f.size() : 0; if (f) f.close();
    char b[24]; snprintf(b, sizeof b, "%08lx%06lx", (unsigned long)h, (unsigned long)(sz & 0xFFFFFF)); return b;
}
BookInfo Book::info(const String &path) {
    BookInfo i; i.path = path; i.format = formatOf(path);
    String n = path.substring(path.lastIndexOf('/') + 1); n = n.substring(0, n.lastIndexOf('.')); n.replace("_", " "); i.title = n;
    File f = SD.open(path); if (f) { i.sizeKB = f.size() / 1024; f.close(); }
    return i;
}

// ---- HTML to text ----
static void putUtf8(Print &out, uint32_t cp) {
    if (cp < 0x80) out.write((uint8_t)cp);
    else if (cp < 0x800) { out.write(0xC0 | (cp >> 6)); out.write(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { out.write(0xE0 | (cp >> 12)); out.write(0x80 | ((cp >> 6) & 0x3F)); out.write(0x80 | (cp & 0x3F)); }
    else { out.write(0xF0 | (cp >> 18)); out.write(0x80 | ((cp >> 12) & 0x3F)); out.write(0x80 | ((cp >> 6) & 0x3F)); out.write(0x80 | (cp & 0x3F)); }
}
void Book::HtmlToText::para(Print &out, int n) { while (newlines_ < n) { if (!atLineStart_ || newlines_ > 0) { out.write('\n'); } newlines_++; atLineStart_ = true; } pendingSpace_ = false; }
void Book::HtmlToText::emit(Print &out, uint32_t cp) {
    if (cp == '\r') return;
    if (cp == ' ' || cp == '\n' || cp == '\t' || cp == 0xA0) { if (!atLineStart_) pendingSpace_ = true; return; }
    if (pendingSpace_) { out.write(' '); pendingSpace_ = false; }
    putUtf8(out, cp); atLineStart_ = false; newlines_ = 0;
}
static uint32_t entity(const String &e) {
    if (e == "amp") return '&'; if (e == "lt") return '<'; if (e == "gt") return '>'; if (e == "quot") return '"'; if (e == "apos") return '\'';
    if (e == "nbsp") return 0xA0; if (e == "mdash") return 0x2014; if (e == "ndash") return 0x2013; if (e == "hellip") return 0x2026;
    if (e == "lsquo") return 0x2018; if (e == "rsquo") return 0x2019; if (e == "ldquo") return 0x201C; if (e == "rdquo") return 0x201D; if (e == "copy") return 0xA9;
    if (e.startsWith("#x") || e.startsWith("#X")) return strtoul(e.c_str() + 2, nullptr, 16);
    if (e.startsWith("#")) return strtoul(e.c_str() + 1, nullptr, 10);
    return '?';
}
void Book::HtmlToText::feed(const char *data, size_t n, Print &out) {
    static uint32_t cp = 0; static int more = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t c = data[i];
        if (state_ == 1) {          // inside tag
            if (c == '>') {
                state_ = 0; String t = tag_; t.toLowerCase(); tag_ = "";
                bool close = t.startsWith("/"); if (close) t = t.substring(1);
                bool selfClosing = lastCh_ == '/';       // the stored tag text is capped, so its last character is kept apart
                int sp = -1; for (size_t q = 0; q < t.length(); q++) if (isspace((unsigned char)t[q])) { sp = q; break; }   // a tag name ends at any white space, a line break included
                String name = sp > 0 ? t.substring(0, sp) : t; name.trim(); if (name.endsWith("/")) name.remove(name.length() - 1);
                if (skip_) {                                 // inside <script>, <style>, <head> only its own end tag counts...
                    if (close && name == skipTag_) { skip_ = false; continue; }
                    if (skipTag_ == "head" && name == "body" && !close) skip_ = false;   // ...and <body>, for pages that leave </head> out
                    else continue;
                }
                if (name == "style" || name == "script" || name == "head" || name == "title") { if (!close && !selfClosing) { skip_ = true; skipTag_ = name; } continue; }
                if (name == "p" || name == "div" || name == "li" || name == "tr" || name == "blockquote" || name == "dd" || name == "dt" || name == "section" || name == "article") { if (!close) para(out, 2); else para(out, 1); }
                else if (name == "h1" || name == "h2" || name == "h3" || name == "h4" || name == "h5" || name == "h6") para(out, 2);
                else if (name == "br" || name == "hr" || name == "td" || name == "th") para(out, 1);
                else if (name == "body") { if (!close) para(out, 2); }
            } else if (c == '<' && skip_) { tag_ = ""; lastCh_ = 0; }                                      // "i<n" inside a script is not a tag: start again at the next "<"
            else { lastCh_ = (char)c; if (tag_.length() < 64) tag_ += (char)c; }
            continue;
        }
        if (state_ == 2) {          // entity
            if (c == ';') { state_ = 0; if (!skip_) emit(out, entity(ent_)); ent_ = ""; }
            else if (ent_.length() > 10 || !(isalnum(c) || c == '#')) { state_ = 0; if (!skip_) { emit(out, '&'); for (size_t k = 0; k < ent_.length(); k++) emit(out, ent_[k]); } ent_ = ""; i--; }
            else ent_ += (char)c;
            continue;
        }
        if (c == '<') { state_ = 1; lastCh_ = 0; continue; }
        if (skip_) continue;
        if (c == '&') { state_ = 2; ent_ = ""; continue; }
        // utf-8 passthrough as code points
        if (c < 0x80) { emit(out, c); }
        else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; more = 1; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; more = 2; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; more = 3; }
        else if ((c & 0xC0) == 0x80 && more) { cp = (cp << 6) | (c & 0x3F); if (--more == 0) emit(out, cp); }
    }
}
void Book::HtmlToText::finish(Print &out) { para(out, 1); }

// ---- plain text copy with latin-1 fallback ----
static void copyText(File &in, Print &out) {
    uint8_t buf[2048]; static uint8_t carry[4]; (void)carry;
    bool checkedUtf8 = false, latin1 = false;
    uint32_t sinceYield = 0;
    while (in.available()) {
        size_t n = in.read(buf, sizeof buf);
        sinceYield += n; if (sinceYield > 65536) { sinceYield = 0; delay(1); }   // keep the idle task (watchdog) alive on big files
        if (!checkedUtf8) {           // sniff: invalid utf-8 lead/continuation pattern -> treat as latin-1
            checkedUtf8 = true; int bad = 0, hi = 0;
            for (size_t i = 0; i < n; i++) if (buf[i] >= 0x80) { hi++; if ((buf[i] & 0xE0) == 0xC0) { if (i + 1 >= n || (buf[i + 1] & 0xC0) != 0x80) bad++; else i++; } else if ((buf[i] & 0xF0) == 0xE0) { if (i + 2 >= n || (buf[i + 1] & 0xC0) != 0x80) bad++; else i += 2; } else if ((buf[i] & 0xF0) == 0xF0) { i += 3; } else bad++; }
            latin1 = hi && bad > hi / 4;
        }
        for (size_t i = 0; i < n; i++) { uint8_t c = buf[i]; if (c == '\r') continue; if (latin1 && c >= 0x80) putUtf8(out, c); else out.write(c); }
    }
}

static String dirOf(const String &p) { int s = p.lastIndexOf('/'); return s < 0 ? String() : p.substring(0, s + 1); }
static String attr(const String &tag, const char *name) {
    String key = String(name) + "=\""; int i = tag.indexOf(key); char q = '"';
    if (i < 0) { key = String(name) + "='"; i = tag.indexOf(key); q = '\''; }
    if (i < 0) return String();
    int s = i + key.length(), e = tag.indexOf(q, s); return e < 0 ? String() : tag.substring(s, e);
}
static String urlDecodeSimple(String s) { s.replace("%20", " "); return s; }

static String firstLine(const String &cachePath, uint32_t off) {
    File f = SD.open(cachePath); if (!f) return String(); f.seek(off); String l;
    while (f.available() && l.length() < 70) { int c = f.read(); if (c == '\n') { if (l.length()) break; else continue; } l += (char)c; }
    f.close(); l.trim(); return l;
}
static bool prepareEpub(const String &path, File &out, std::function<void(int)> progress) {
    ZipReader z; if (!z.open(path)) return false;
    String container = z.readString("META-INF/container.xml", 8192);
    String opfPath; int i = container.indexOf("full-path=\""); if (i >= 0) { int e = container.indexOf('"', i + 11); opfPath = container.substring(i + 11, e); }
    if (opfPath.isEmpty()) { Log.println("[epub] no OPF"); return false; }
    String opf = z.readString(opfPath, 524288); String base = dirOf(opfPath);
    // manifest id -> href
    std::vector<std::pair<String, String>> manifest;
    int p = 0;
    while ((p = opf.indexOf("<item", p)) >= 0) { int e = opf.indexOf('>', p); if (e < 0) break; String tag = opf.substring(p, e); String id = attr(tag, "id"), href = attr(tag, "href"); if (id.length() && href.length()) manifest.push_back({ id, href }); p = e; }
    std::vector<String> spine; p = 0;
    while ((p = opf.indexOf("<itemref", p)) >= 0) { int e = opf.indexOf('>', p); if (e < 0) break; String id = attr(opf.substring(p, e), "idref"); for (auto &m : manifest) if (m.first == id) { spine.push_back(m.second); break; } p = e; }
    if (spine.empty()) { Log.println("[epub] empty spine"); return false; }
    // title line
    int t = opf.indexOf("<dc:title"); if (t >= 0) { int a = opf.indexOf('>', t), b = opf.indexOf('<', a); if (a > 0 && b > a) { String title = opf.substring(a + 1, b); title.trim(); if (title.length()) { out.print(title); out.print("\n\n"); } } }
    Book::HtmlToText h; size_t n = 0;
    String tocPath = String(out.path()); tocPath = tocPath.substring(0, tocPath.lastIndexOf(".txt.part")) + ".toc";
    File toc = SD.open(tocPath, FILE_WRITE);
    for (auto &href : spine) {
        String name = base + urlDecodeSimple(href); int hash = name.indexOf('#'); if (hash >= 0) name = name.substring(0, hash);
        const ZipEntry *e = z.find(name);
        if (!e) { Log.printf("[epub] missing %s\n", name.c_str()); continue; }
        h = Book::HtmlToText();
        uint32_t chapStart = out.position();
        size_t sinceYield = 0;
        if (!z.extract(*e, [&](const uint8_t *d, size_t len) { h.feed((const char *)d, len, out); sinceYield += len; if (sinceYield > 65536) { sinceYield = 0; delay(1); } return true; })) Log.printf("[epub] %s did not unpack completely\n", name.c_str());   // delay(1) lets the idle task feed the watchdog; yield() alone does not
        if (toc && out.position() > chapStart + 40) { out.flush(); String t = firstLine(out.path(), chapStart); if (t.isEmpty()) t = "Section " + String(n + 1); toc.printf("%lu\t%s\n", (unsigned long)chapStart, t.c_str()); }
        h.finish(out); out.print("\n");
        progress(++n * 100 / spine.size());
        delay(1);
    }
    if (toc) toc.close();
    return out.position() > 0;
}

String Book::prepare(const String &path, std::function<void(int)> progress) {
    if (!SD.exists(CACHE_DIR)) SD.mkdir(CACHE_DIR);
    String cache = String(CACHE_DIR) + "/" + cacheId(path) + ".txt";
    if (SD.exists(cache)) { File c = SD.open(cache); bool ok = c && c.size() > 0; if (c) c.close(); if (ok) return cache; }
    String tmp = cache + ".part";
    File out = SD.open(tmp, FILE_WRITE); if (!out) return String();
    String fmt = formatOf(path); bool ok = false;
    uint32_t t0 = millis();
    if (fmt == "EPUB") ok = prepareEpub(path, out, progress);
    else if (fmt == "HTML" || fmt == "FB2") {
        File in = SD.open(path); if (in) { HtmlToText h; uint8_t buf[2048]; uint32_t total = in.size(), done = 0; while (in.available()) { size_t n = in.read(buf, sizeof buf); h.feed((const char *)buf, n, out); done += n; progress(done * 100 / (total ? total : 1)); if ((done & 0xFFFF) < sizeof buf) delay(1); } h.finish(out); in.close(); ok = true; }
    } else { File in = SD.open(path); if (in) { copyText(in, out); in.close(); ok = true; progress(100); } }
    // Card full: writes go to a buffer and report success, so compare what was written with what is on the card.
    // A short file must not become the cached book.
    size_t want = out.position();
    out.close();
    { File c = SD.open(tmp); size_t onCard = c ? c.size() : 0; if (c) c.close(); if (onCard != want) { Log.printf("[book] only %u of %u bytes reached the card\n", (unsigned)onCard, (unsigned)want); ok = false; } }
    if (!ok) { SD.remove(tmp); return String(); }
    SD.rename(tmp, cache);
    Log.printf("[book] prepared %s in %lu ms\n", path.c_str(), millis() - t0);
    return cache;
}
}
