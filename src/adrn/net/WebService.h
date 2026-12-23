// HTTP interface: file manager, share links, drop box, text share, status, screenshot, logs, settings backup.
// Digest-authenticated (except share links and the drop box), off by default.
#pragma once
#include <Arduino.h>
#include <vector>

namespace adrn {
struct ShareLink { String token; String path; uint32_t expires = 0; };      // expires: epoch seconds, 0 = never
struct AccessEntry { uint32_t t; char ip[16]; char what[48]; uint16_t code; };

class WebService {
public:
    void begin();                // loads password (random on first run), options, share links
    void start();
    void stop();
    void handle();
    void tick();                 // auto start with Wi-Fi, idle auto-off
    bool running() const { return running_; }
    String password() const { return pass_; }
    void setPassword(const String &p);
    String url() const;          // base URL for the interface we are on
    uint32_t lastActivity() const { return lastActivity_; }
    void touchActivity() { lastActivity_ = millis(); }
    static const char *USER;

    struct Options {
        String name = "adrn";
        bool shareBooks = true, shareNotes = true, sharePictures = true, shareAll = false;
        bool readOnly = false, allowOta = true, autoStart = false;
        uint16_t port = 80;
        uint8_t scope = 0;          // 0 Wi-Fi + hotspot, 1 Wi-Fi only, 2 hotspot only
        uint16_t idleOffMin = 0;    // 0 = never
        String uploadDir = "/books";
        uint16_t uploadCapMB = 0;   // 0 = unlimited
        bool dropBox = false;       // public upload-only page at /drop
    };
    const Options &options() const { return opt_; }
    void setOptions(const Options &o);
    bool pathAllowed(const String &p) const;

    // share links
    const std::vector<ShareLink> &shares() const { return shares_; }
    String addShare(const String &path, uint32_t hours);   // returns token
    void removeShare(const String &token);
    String shareUrl(const String &token) const;
    void purgeExpiredShares();

    // quick text share (both directions), kept on the SD card
    String sharedText() const;
    void setSharedText(const String &t);
    bool textChanged() { bool c = textDirty_; textDirty_ = false; return c; }
    bool textDirty_ = false;

    const std::vector<AccessEntry> &accessLog() const { return access_; }
    void logAccess(const char *ip, const String &what, uint16_t code);

    String exportSettings() const;
    bool importSettings(const String &text);
private:
    bool running_ = false;
    String pass_;
    Options opt_;
    uint32_t lastActivity_ = 0;
    std::vector<ShareLink> shares_;
    std::vector<AccessEntry> access_;
    void loadOptions();
    void loadShares();
    void saveShares();
};
extern WebService web;
}
