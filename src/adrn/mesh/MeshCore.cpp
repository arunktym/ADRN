#include "MeshCore.h"
#include "../hal/Radio.h"
#include "../hal/Board.h"
#include "../hal/Gps.h"
#include "../hal/Log.h"
#include <SD.h>
#include <Preferences.h>
#include <esp_random.h>
#include <mbedtls/aes.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>
#include <mbedtls/base64.h>
#include <time.h>
extern "C" {
#include <ed_25519.h>
}

namespace adrn {
MeshCore meshcore;
enum : uint8_t { T_REQ = 0, T_RESPONSE = 1, T_TXT = 2, T_ACK = 3, T_ADVERT = 4, T_GRP_TXT = 5, T_GRP_DATA = 6, T_ANON_REQ = 7, T_PATH = 8, T_TRACE = 9, T_MULTIPART = 10, T_CONTROL = 11 };
enum : uint8_t { R_TFLOOD = 0, R_FLOOD = 1, R_DIRECT = 2, R_TDIRECT = 3 };
static const char *PUBLIC_PSK = "izOH6cXN6mrJ5e26oRXNcg==";
static const char *CONTACTS_FILE = "/adrn/mesh/contacts.txt", *CHANNELS_FILE = "/adrn/mesh/channels.txt", *MSG_FILE = "/adrn/mesh/mc_messages.txt";
static const int MAX_TEXT = 160;

static void sha256(uint8_t *out, size_t outLen, const uint8_t *a, size_t al, const uint8_t *b = nullptr, size_t bl = 0) {
    uint8_t h[32]; mbedtls_sha256_context c; mbedtls_sha256_init(&c); mbedtls_sha256_starts(&c, 0); mbedtls_sha256_update(&c, a, al); if (b) mbedtls_sha256_update(&c, b, bl); mbedtls_sha256_finish(&c, h); mbedtls_sha256_free(&c); memcpy(out, h, outLen);
}
static String hex(const uint8_t *d, size_t n) { String s; char b[3]; for (size_t i = 0; i < n; i++) { snprintf(b, sizeof b, "%02X", d[i]); s += b; } return s; }
static bool unhex(const String &s, uint8_t *d, size_t n) { if (s.length() != n * 2) return false; for (size_t i = 0; i < n; i++) { char b[3] = { s[2 * i], s[2 * i + 1], 0 }; char *e; d[i] = strtoul(b, &e, 16); if (*e) return false; } return true; }
String MeshCore::myPubHex() const { return hex(pub_, 32); }

// ---- crypto: AES-128 ECB (zero padded) then HMAC-SHA256 truncated to 2 bytes, keyed with the full 32-byte secret ----
int MeshCore::encryptThenMac(const uint8_t *secret, uint8_t *dest, const uint8_t *src, int len) {
    mbedtls_aes_context aes; mbedtls_aes_init(&aes); mbedtls_aes_setkey_enc(&aes, secret, 128);
    int n = 0; uint8_t blk[16];
    while (len > 0) { memset(blk, 0, 16); memcpy(blk, src, len >= 16 ? 16 : len); mbedtls_aes_crypt_ecb(&aes, MBEDTLS_AES_ENCRYPT, blk, dest + 2 + n); n += 16; src += 16; len -= 16; }
    mbedtls_aes_free(&aes);
    uint8_t mac[32]; mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), secret, 32, dest + 2, n, mac); memcpy(dest, mac, 2);
    return 2 + n;
}
int MeshCore::macThenDecrypt(const uint8_t *secret, uint8_t *dest, const uint8_t *src, int len) {
    if (len <= 2 || (len - 2) % 16) return 0;
    uint8_t mac[32]; mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), secret, 32, src + 2, len - 2, mac);
    if (memcmp(mac, src, 2) != 0) return 0;
    mbedtls_aes_context aes; mbedtls_aes_init(&aes); mbedtls_aes_setkey_dec(&aes, secret, 128);
    int n = 0; for (int i = 2; i < len; i += 16) { mbedtls_aes_crypt_ecb(&aes, MBEDTLS_AES_DECRYPT, src + i, dest + n); n += 16; }
    mbedtls_aes_free(&aes); return n;
}
const uint8_t *MeshCore::secretFor(McContact &c) { if (!c.secretValid) { ed25519_key_exchange(c.secret, c.pub, prv_); c.secretValid = true; } return c.secret; }

// ---- packets ----
bool MeshCore::parse(Pkt &p, const uint8_t *raw, size_t len) {
    if (len < 2) return false; size_t i = 0; p.header = raw[i++];
    if ((p.header >> 6) != 0) return false;
    if (p.hasTc()) { if (len < 6) return false; memcpy(&p.tc[0], raw + i, 2); memcpy(&p.tc[1], raw + i + 2, 2); i += 4; } else p.tc[0] = p.tc[1] = 0;
    p.pathLen = raw[i++]; if ((p.pathLen >> 6) == 3) return false;
    size_t pb = p.hashCount() * p.hashSize(); if (pb > 64 || i + pb > len) return false;
    memcpy(p.path, raw + i, pb); i += pb;
    if (i >= len || len - i > sizeof p.payload) return false;
    p.payloadLen = len - i; memcpy(p.payload, raw + i, p.payloadLen); return true;
}
size_t MeshCore::write(const Pkt &p, uint8_t *raw) {
    size_t i = 0; raw[i++] = p.header; if (p.hasTc()) { memcpy(raw + i, &p.tc[0], 2); memcpy(raw + i + 2, &p.tc[1], 2); i += 4; }
    raw[i++] = p.pathLen; size_t pb = p.hashCount() * p.hashSize(); memcpy(raw + i, p.path, pb); i += pb; memcpy(raw + i, p.payload, p.payloadLen); return i + p.payloadLen;
}
void MeshCore::hashOf(const Pkt &p, uint8_t out[8]) { uint8_t t = p.type(); mbedtls_sha256_context c; mbedtls_sha256_init(&c); mbedtls_sha256_starts(&c, 0); mbedtls_sha256_update(&c, &t, 1); if (t == T_TRACE) mbedtls_sha256_update(&c, &p.pathLen, 1); mbedtls_sha256_update(&c, p.payload, p.payloadLen); uint8_t h[32]; mbedtls_sha256_finish(&c, h); mbedtls_sha256_free(&c); memcpy(out, h, 8); }
bool MeshCore::seen(const Pkt &p, bool mark) { uint8_t h[8]; hashOf(p, h); for (auto &s : seen_) if (!memcmp(s, h, 8)) return true; if (mark) { memcpy(seen_[seenPos_], h, 8); seenPos_ = (seenPos_ + 1) % 160; } return false; }
bool MeshCore::transmit(Pkt &p) {
    if (!board.status().lora || !s_.enabled) return false;
    uint8_t raw[256]; size_t n = write(p, raw); if (n > 255) return false;
    int st = radio.send(raw, n); if (st != 0) Log.println("[mc] packet not queued for sending");   // the radio task listens first, then transmits
    return st == 0;
}
bool MeshCore::sendFlood(Pkt &p) { p.header = (p.header & ~3) | R_FLOOD; p.pathLen = (pathHash_ - 1) << 6; seen(p, true); hashOf(p, own_[ownPos_]); ownPos_ = (ownPos_ + 1) % 16; return transmit(p); }
bool MeshCore::sendDirect(Pkt &p, const uint8_t *path, uint8_t pathLen) { p.header = (p.header & ~3) | R_DIRECT; p.pathLen = pathLen; memcpy(p.path, path, p.hashCount() * p.hashSize()); seen(p, true); return transmit(p); }
bool MeshCore::sendZeroHop(Pkt &p) { p.header = (p.header & ~3) | R_DIRECT; p.pathLen = 0; seen(p, true); return transmit(p); }

// ---- identity / settings ----
void MeshCore::begin() {
    Preferences p;
    bool haveId = false;
    if (p.begin("meshcore", false)) {
        if (p.getBytesLength("prv") == 64 && p.getBytesLength("pub") == 32) { p.getBytes("prv", prv_, 64); p.getBytes("pub", pub_, 32); haveId = true; }
        if (!haveId) { uint8_t seed[32]; esp_fill_random(seed, 32); ed25519_create_keypair(pub_, prv_, seed); p.putBytes("prv", prv_, 64); p.putBytes("pub", pub_, 32); Log.println("[mc] new identity created"); }
        s_.name = p.getString("name", ""); s_.enabled = p.getBool("on", false); s_.shareLocation = p.getBool("loc", false); s_.advertHours = p.getUShort("advh", 0); s_.floodAdvert = p.getBool("advf", false);
        p.end();
    }
    if (s_.name.isEmpty()) s_.name = "ADRN " + myId().substring(0, 4);
    pathHash_ = LORA_PRESETS[loraPresetIndex()].pathHash;
    SD.mkdir("/adrn/mesh");
    memset(seen_, 0, sizeof seen_);
    loadChannels(); if (channels_.empty()) { String e; addChannel("Public", PUBLIC_PSK, e); }
    loadContacts(); loadMessages();
    lastAdvert_ = millis() - 20000;   // first (zero-hop) advert 20 s after boot... handled in tick via advertHours; see below
    Log.printf("[mc] identity %s pub %s name '%s' path hash %u B, %u contacts, %u channels\n", myId().c_str(), myPubHex().c_str(), s_.name.c_str(), pathHash_, (unsigned)contacts_.size(), (unsigned)channels_.size());
}
void MeshCore::saveSettings(const McSettings &s) { s_ = s; Preferences p; if (p.begin("meshcore", false)) { p.putString("name", s.name); p.putBool("on", s.enabled); p.putBool("loc", s.shareLocation); p.putUShort("advh", s.advertHours); p.putBool("advf", s.floodAdvert); p.end(); } }

// ---- channels ----
bool MeshCore::addChannel(const String &name, const String &psk, String &err) {
    if (name.isEmpty() || name.length() > 31) { err = "name must be 1 to 31 characters"; return false; }
    for (auto &c : channels_) if (c.name == name) { err = "a channel with that name exists"; return false; }
    McChannel c; memset(c.secret, 0, 32); size_t n = 0;
    if (mbedtls_base64_decode(c.secret, 32, &n, (const uint8_t *)psk.c_str(), psk.length()) != 0 || !(n == 16 || n == 32)) { err = "key must be 16 or 32 bytes in base64"; return false; }
    c.keyLen = n; c.name = name; uint8_t h[1]; sha256(h, 1, c.secret, n); c.hash = h[0];
    channels_.push_back(c); saveChannels(); return true;
}
void MeshCore::removeChannel(const String &name) { for (size_t i = 0; i < channels_.size(); i++) if (channels_[i].name == name) { channels_.erase(channels_.begin() + i); break; } saveChannels(); }
void MeshCore::saveChannels() { File f = SD.open(CHANNELS_FILE, FILE_WRITE); if (!f) return; for (auto &c : channels_) { size_t ol = 0; uint8_t b64[48]; mbedtls_base64_encode(b64, sizeof b64, &ol, c.secret, c.keyLen); b64[ol] = 0; f.printf("%s\t%s\n", c.name.c_str(), (const char *)b64); } f.close(); }
void MeshCore::loadChannels() { File f = SD.open(CHANNELS_FILE); if (!f) return; while (f.available() && channels_.size() < 8) { String l = f.readStringUntil('\n'); l.trim(); int t = l.indexOf('\t'); if (t < 0) continue; String e; addChannel(l.substring(0, t), l.substring(t + 1), e); } f.close(); }

// ---- contacts ----
const McContact *MeshCore::contact(const String &id) const { for (auto &c : contacts_) if (c.id() == id) return &c; return nullptr; }
McContact *MeshCore::findByHash(uint8_t h, int from, int &idx) { for (size_t i = from; i < contacts_.size(); i++) if (contacts_[i].pub[0] == h) { idx = i; return &contacts_[i]; } idx = -1; return nullptr; }
void MeshCore::saveContacts() {
    File f = SD.open(CONTACTS_FILE, FILE_WRITE); if (!f) return;
    for (auto &c : contacts_) f.printf("%s\t%s\t%u\t%.6f\t%.6f\t%lu\t%ld\t%u\t%s\n", hex(c.pub, 32).c_str(), c.name.c_str(), c.type, c.lat, c.lon, (unsigned long)c.lastAdvert, (long)c.lastHeard, c.outPathLen, c.outPathLen == 0xFF ? "" : hex(c.outPath, (c.outPathLen & 63) * ((c.outPathLen >> 6) + 1)).c_str());
    f.close();
}
void MeshCore::loadContacts() {
    File f = SD.open(CONTACTS_FILE); if (!f) return;
    while (f.available() && contacts_.size() < 150) {
        String l = f.readStringUntil('\n'); String c[9]; int k = 0, s = 0;
        for (int i = 0; i <= (int)l.length() && k < 9; i++) if (i == (int)l.length() || l[i] == '\t') { c[k++] = l.substring(s, i); s = i + 1; }
        if (k < 8) continue; McContact m; if (!unhex(c[0], m.pub, 32)) continue;
        m.name = c[1]; m.type = c[2].toInt(); m.lat = c[3].toFloat(); m.lon = c[4].toFloat(); m.lastAdvert = strtoul(c[5].c_str(), nullptr, 10); m.lastHeard = atol(c[6].c_str()); m.outPathLen = c[7].toInt();
        if (m.outPathLen != 0xFF) { size_t n = (m.outPathLen & 63) * ((m.outPathLen >> 6) + 1); if (n > 64 || !unhex(c[8], m.outPath, n)) m.outPathLen = 0xFF; }
        contacts_.push_back(m);
    }
    f.close();
}
void MeshCore::clearContacts() { contacts_.clear(); SD.remove(CONTACTS_FILE); }

// ---- messages ----
static void writeMessage(File &f, const McMessage &m) {
    String t = m.text; t.replace("\n", " "); t.replace("\t", " ");
    String sn = m.sender; sn.replace("\n", " "); sn.replace("\t", " ");   // the sender name comes off the air too
    f.printf("%ld\t%c\t%s\t%d\t%s\t%s\n", (long)m.when, m.channel ? 'C' : 'D', m.peer.c_str(), m.outgoing ? (m.acked ? 2 : 1) : 0, sn.c_str(), t.c_str());
}
void MeshCore::appendMessage(const McMessage &m) { File f = SD.open(MSG_FILE, FILE_APPEND); if (!f) return; writeMessage(f, m); f.close(); }
void MeshCore::saveMessages() {
    File f = SD.open(MSG_FILE, FILE_WRITE); if (!f) return;
    for (auto &m : msgs_) writeMessage(f, m);
    f.close();
}
void MeshCore::presetChanged() { pathHash_ = LORA_PRESETS[loraPresetIndex()].pathHash; }
void MeshCore::flush() { if (contactsDirty_) { saveContacts(); contactsDirty_ = 0; } }
void MeshCore::loadMessages() {
    if (!SD.exists(MSG_FILE)) return;                // no messages stored yet
    File f = SD.open(MSG_FILE); if (!f) return;
    if (f.size() > 200000) { f.seek(f.size() - 200000); f.readStringUntil('\n'); }
    while (f.available()) {
        String l = f.readStringUntil('\n'); String c[6]; int k = 0, s = 0;
        for (int i = 0; i <= (int)l.length() && k < 6; i++) if (k == 5) { c[k++] = l.substring(s); break; } else if (i == (int)l.length() || l[i] == '\t') { c[k++] = l.substring(s, i); s = i + 1; }
        if (k < 6) continue; McMessage m; m.when = atol(c[0].c_str()); m.channel = c[1] == "C"; m.peer = c[2]; m.outgoing = c[3] != "0"; m.acked = c[3] == "2"; m.sender = c[4]; m.text = c[5]; m.text.trim();
        msgs_.push_back(m); if (msgs_.size() > 300) msgs_.erase(msgs_.begin());
    }
    f.close();
}
void MeshCore::clearMessages() { msgs_.clear(); SD.remove(MSG_FILE); unread_ = 0; }

// ---- sending ----
bool MeshCore::sendAdvert(bool flood) {
    if (!s_.enabled || !board.status().lora) return false;
    Pkt p; p.header = T_ADVERT << 2; int n = 0;
    memcpy(p.payload + n, pub_, 32); n += 32;
    uint32_t ts = time(nullptr); memcpy(p.payload + n, &ts, 4); n += 4;
    uint8_t *sig = p.payload + n; n += 64;
    uint8_t app[32]; int al = 1; app[0] = 1;   // ADV_TYPE_CHAT
    GpsFix f = gps.fix();
    if (s_.shareLocation && f.valid) { app[0] |= 0x10; int32_t la = f.lat * 1e6, lo = f.lng * 1e6; memcpy(app + al, &la, 4); memcpy(app + al + 4, &lo, 4); al += 8; }
    { size_t nl = s_.name.length(); if (nl > (size_t)(32 - al)) nl = 32 - al; if (nl) { app[0] |= 0x80; memcpy(app + al, s_.name.c_str(), nl); al += nl; } }
    memcpy(p.payload + n, app, al); n += al;
    uint8_t msg[32 + 4 + 32]; memcpy(msg, pub_, 32); memcpy(msg + 32, &ts, 4); memcpy(msg + 36, app, al);
    ed25519_sign(sig, msg, 36 + al, pub_, prv_);
    p.payloadLen = n;
    if (!(flood ? sendFlood(p) : sendZeroHop(p))) return false;
    lastAdvert_ = millis();
    Log.printf("[mc] advert sent (%s)\n", flood ? "flood" : "zero hop");
    return true;
}
bool MeshCore::sendText(const String &text, const String &contactId) {
    McContact *c = nullptr; for (auto &k : contacts_) if (k.id() == contactId) c = &k;
    if (!c || text.isEmpty() || !s_.enabled) return false;
    String t = text.substring(0, MAX_TEXT);
    uint8_t data[5 + MAX_TEXT + 2]; uint32_t ts = time(nullptr); memcpy(data, &ts, 4); data[4] = 0; memcpy(data + 5, t.c_str(), t.length() + 1);
    McMessage m; m.when = ts; m.peer = contactId; m.outgoing = true; m.sender = "me"; m.text = t; m.attempt = 0; m.sentMs = millis();
    sha256((uint8_t *)&m.expectAck, 4, data, 5 + t.length(), pub_, 32);
    Pkt p; p.header = T_TXT << 2; p.payload[0] = c->pub[0]; p.payload[1] = pub_[0];
    p.payloadLen = 2 + encryptThenMac(secretFor(*c), p.payload + 2, data, 5 + t.length());
    if (!(c->outPathLen != 0xFF ? sendDirect(p, c->outPath, c->outPathLen) : sendFlood(p))) return false;   // not queued: not stored as sent
    msgs_.push_back(m); appendMessage(m); changes_++;
    return true;
}
bool MeshCore::sendChannel(const String &text, const String &channelName) {
    McChannel *ch = nullptr; for (auto &k : channels_) if (k.name == channelName) ch = &k;
    if (!ch || text.isEmpty() || !s_.enabled) return false;
    String body = s_.name + ": " + text; if (body.length() > MAX_TEXT) body = body.substring(0, MAX_TEXT);
    uint8_t data[5 + MAX_TEXT + 1]; uint32_t ts = time(nullptr); memcpy(data, &ts, 4); data[4] = 0; memcpy(data + 5, body.c_str(), body.length() + 1);
    Pkt p; p.header = T_GRP_TXT << 2; p.payload[0] = ch->hash; p.payloadLen = 1 + encryptThenMac(ch->secret, p.payload + 1, data, 5 + body.length());
    if (!sendFlood(p)) return false;
    McMessage m; m.when = ts; m.peer = channelName; m.channel = true; m.outgoing = true; m.sender = s_.name; m.text = text; msgs_.push_back(m); appendMessage(m); changes_++;
    return true;
}
void MeshCore::sendPathReturn(McContact &c, const uint8_t *secret, const uint8_t *inPath, uint8_t inPathLen, uint8_t extraType, const uint8_t *extra, uint8_t extraLen, bool flood, const uint8_t *viaPath, uint8_t viaLen) {
    uint8_t data[184]; int n = 0; uint8_t cnt = inPathLen & 63, sz = (inPathLen >> 6) + 1;
    data[n++] = inPathLen; memcpy(data + n, inPath, cnt * sz); n += cnt * sz;
    if (extraLen) { data[n++] = extraType; memcpy(data + n, extra, extraLen); n += extraLen; } else { data[n++] = 0xFF; uint32_t r = esp_random(); memcpy(data + n, &r, 4); n += 4; }
    Pkt p; p.header = T_PATH << 2; p.payload[0] = c.pub[0]; p.payload[1] = pub_[0]; p.payloadLen = 2 + encryptThenMac(secret, p.payload + 2, data, n);
    if (flood) sendFlood(p); else sendDirect(p, viaPath, viaLen);
}

// ---- receiving ----
void MeshCore::onAdvert(Pkt &p, float snr) {
    if (p.payloadLen < 32 + 4 + 64) return;
    const uint8_t *pub = p.payload; uint32_t ts; memcpy(&ts, p.payload + 32, 4); const uint8_t *sig = p.payload + 36;
    int al = p.payloadLen - 100; if (al > 32) al = 32; const uint8_t *app = p.payload + 100;
    if (!memcmp(pub, pub_, 32)) return;
    uint8_t msg[68]; memcpy(msg, pub, 36); memcpy(msg + 36, app, al);
    if (!ed25519_verify(sig, msg, 36 + al, pub)) { Log.println("[mc] advert with bad signature dropped"); return; }
    if (al < 1) return;
    uint8_t flags = app[0]; int i = 1; double lat = 0, lon = 0; bool hasLoc = false;
    if (flags & 0x10) { if (al < i + 8) return; int32_t la, lo; memcpy(&la, app + i, 4); memcpy(&lo, app + i + 4, 4); lat = la / 1e6; lon = lo / 1e6; hasLoc = true; i += 8; }
    if (flags & 0x20) i += 2; if (flags & 0x40) i += 2;
    String name; if ((flags & 0x80) && al > i) { char b[33]; memcpy(b, app + i, al - i); b[al - i] = 0; name = b; }
    for (size_t k = 0; k < name.length(); k++) if ((unsigned char)name[k] < 0x20 || name[k] == 0x7F) name.setCharAt(k, ' ');   // tabs and newlines would break the contact file
    name.trim();
    if (name.isEmpty()) return;
    McContact *c = nullptr; for (auto &k : contacts_) if (!memcmp(k.pub, pub, 32)) c = &k;
    if (c && ts <= c->lastAdvert) return;   // replay
    // a full table makes room by dropping the contact not heard for longest (it used to drop the first one ever added)
    if (!c) { if (contacts_.size() >= 150) { size_t old = 0; for (size_t i = 1; i < contacts_.size(); i++) if (contacts_[i].lastHeard < contacts_[old].lastHeard) old = i; contacts_.erase(contacts_.begin() + old); } McContact m; memcpy(m.pub, pub, 32); contacts_.push_back(m); c = &contacts_.back(); }
    c->name = name; c->type = flags & 0x0F; if (hasLoc) { c->lat = lat; c->lon = lon; } c->lastAdvert = ts; c->lastHeard = time(nullptr); c->snr = snr; c->hops = p.hashCount();
    if (!contactsDirty_) contactsDirty_ = millis() | 1;
    Log.printf("[mc] advert from %s '%s' type %u, %u hops\n", c->id().c_str(), name.c_str(), c->type, c->hops);
}
void MeshCore::onAck(uint32_t crc) {
    bool any = false;
    for (auto &m : msgs_) if (m.outgoing && !m.channel && !m.acked && (m.expectAck == crc || (m.expectAck2 && m.expectAck2 == crc))) { m.acked = true; any = true; Log.printf("[mc] ack for message to %s\n", m.peer.c_str()); }
    if (any) { changes_++; saveMessages(); }      // "delivered" used to live in memory only and read "sending" again after every restart
}
void MeshCore::onPeerData(Pkt &p, float snr) {
    if (p.payloadLen < 4) return; uint8_t dest = p.payload[0], src = p.payload[1];
    if (dest != pub_[0]) return;
    int idx = 0; McContact *c;
    while ((c = findByHash(src, idx, idx))) {
        uint8_t data[200]; int len = macThenDecrypt(secretFor(*c), data, p.payload + 2, p.payloadLen - 2);
        idx++;
        if (len <= 0) continue;
        data[len] = 0; c->lastHeard = time(nullptr); c->snr = snr; c->hops = p.hashCount(); if (!contactsDirty_) contactsDirty_ = millis() | 1;
        if (p.type() == T_TXT && len > 5) {
            uint32_t ts; memcpy(&ts, data, 4); uint8_t flags = data[4] >> 2;
            if (flags != 0) { Log.printf("[mc] text type %u from %s ignored\n", flags, c->name.c_str()); return; }
            const char *text = (const char *)data + 5; int tl = strlen(text);
            McMessage m; m.when = time(nullptr); m.peer = c->id(); m.sender = c->name; m.text = text; m.snr = snr; m.hops = p.hashCount(); m.ts = ts;
            bool dup = false; { String id = c->id(); size_t from = msgs_.size() > 40 ? msgs_.size() - 40 : 0; for (size_t q = from; q < msgs_.size(); q++) { auto &x = msgs_[q]; if (!x.outgoing && !x.channel && x.ts == ts && x.peer == id && x.text == m.text) dup = true; } }
            if (!dup) { msgs_.push_back(m); if (msgs_.size() > 300) msgs_.erase(msgs_.begin()); appendMessage(m); unread_++; changes_++; }
            Log.printf("[mc] message from %s%s: %s\n", c->name.c_str(), dup ? " (repeat, already shown)" : "", text);
            uint8_t ack[6]; sha256(ack, 4, data, 5 + tl, c->pub, 32); ack[4] = (5 + tl + 1 < len) ? data[5 + tl + 1] : 0; ack[5] = esp_random();   // never a byte from beyond the decrypted message
            if (p.flood()) sendPathReturn(*c, c->secret, p.path, p.pathLen, T_ACK, ack, 6, true);
            else { Pkt a; a.header = T_ACK << 2; memcpy(a.payload, ack, 6); a.payloadLen = 6; if (c->outPathLen != 0xFF) sendDirect(a, c->outPath, c->outPathLen); else sendFlood(a); }
            if (onMessage && !dup) onMessage(m);
        } else if (p.type() == T_PATH && len > 1) {
            uint8_t pl = data[0]; uint8_t cnt = pl & 63, sz = (pl >> 6) + 1; if ((pl >> 6) == 3 || cnt * sz > 64 || 1 + cnt * sz > len) return;
            c->outPathLen = pl; memcpy(c->outPath, data + 1, cnt * sz);
            int k = 1 + cnt * sz; uint8_t extraType = data[k++] & 0x0F;
            if (extraType == T_ACK && len - k >= 4) { uint32_t crc; memcpy(&crc, data + k, 4); onAck(crc); }
            Log.printf("[mc] path to %s learned (%u hops)\n", c->name.c_str(), cnt);
            if (p.flood()) sendPathReturn(*c, c->secret, p.path, p.pathLen, 0, nullptr, 0, false, c->outPath, c->outPathLen);
        }
        return;
    }
}
void MeshCore::onGroup(Pkt &p, float snr) {
    if (p.payloadLen < 4) return; uint8_t h = p.payload[0];
    for (auto &ch : channels_) {
        if (ch.hash != h) continue;
        uint8_t data[200]; int len = macThenDecrypt(ch.secret, data, p.payload + 1, p.payloadLen - 1); if (len <= 5) continue;
        data[len] = 0; if ((data[4] >> 2) != 0) continue;
        uint32_t ts; memcpy(&ts, data, 4); String body = (const char *)data + 5; int colon = body.indexOf(": ");
        McMessage m; m.when = time(nullptr); m.peer = ch.name; m.channel = true; m.snr = snr; m.hops = p.hashCount();
        if (colon > 0) { m.sender = body.substring(0, colon); m.text = body.substring(colon + 2); } else { m.sender = "?"; m.text = body; }
        msgs_.push_back(m); if (msgs_.size() > 300) msgs_.erase(msgs_.begin()); appendMessage(m); unread_++; changes_++;
        Log.printf("[mc] #%s %s: %s\n", ch.name.c_str(), m.sender.c_str(), m.text.c_str());
        if (onMessage) onMessage(m);
        return;
    }
}
void MeshCore::handlePacket(const uint8_t *raw, size_t len, float snr, float rssi) {
    rxTotal_++; Pkt p;
    if (!parse(p, raw, len)) { rxBad_++; Log.printf("[mc] rx %u bytes undecodable, RSSI %.0f SNR %.1f\n", (unsigned)len, rssi, snr); return; }
    Log.printf("[mc] rx type %u %s hops %u len %u RSSI %.0f SNR %.1f\n", p.type(), p.flood() ? "flood" : "direct", p.hashCount(), (unsigned)len, rssi, snr);
    if (!s_.enabled) return;
    { uint8_t h[8]; hashOf(p, h); for (auto &o : own_) if (!memcmp(o, h, 8)) {   // one of my own flood packets came back: a repeater relayed it
        if (p.hashCount() > 0) { relays_++; lastRelayMs_ = millis(); char hex[20]; size_t hs = p.hashSize(); for (size_t i = 0; i < hs && i < 3; i++) snprintf(hex + i * 2, 3, "%02X", p.path[(p.hashCount() - 1) * hs + i]); Log.printf("[mc] my packet relayed by repeater %s (%u hops, RSSI %.0f)\n", hex, p.hashCount(), rssi); }
        return; } }
    if (!p.flood() && p.hashCount() > 0) {   // direct packet still in transit: only early ACKs matter to us
        if (p.type() == T_ACK && p.payloadLen >= 4) { uint32_t crc; memcpy(&crc, p.payload, 4); onAck(crc); }
        return;
    }
    if (seen(p, true)) return;
    switch (p.type()) {
        case T_ACK: if (p.payloadLen >= 4) { uint32_t crc; memcpy(&crc, p.payload, 4); onAck(crc); } break;
        case T_TXT: case T_PATH: case T_REQ: case T_RESPONSE: onPeerData(p, snr); break;
        case T_GRP_TXT: onGroup(p, snr); break;
        case T_ADVERT: onAdvert(p, snr); break;
        default: break;
    }
}
void MeshCore::tick() {
    RxPacket rx; while (radio.poll(rx)) handlePacket(rx.data, rx.len, rx.snr, rx.rssi);
    if (s_.enabled && board.status().lora && s_.advertHours && millis() - lastAdvert_ > (uint32_t)s_.advertHours * 3600000UL) sendAdvert(s_.floodAdvert);
    // resend an unacknowledged direct message once (flood) after the first attempt times out
    for (auto &m : msgs_) if (m.outgoing && !m.channel && !m.acked && m.attempt == 0 && m.sentMs && millis() - m.sentMs > 25000) {
        m.attempt = 1; McContact *c = nullptr; for (auto &k : contacts_) if (k.id() == m.peer) c = &k; if (!c) continue;
        uint8_t data[5 + MAX_TEXT + 2]; uint32_t ts = m.when; memcpy(data, &ts, 4); data[4] = 1; memcpy(data + 5, m.text.c_str(), m.text.length() + 1);
        m.expectAck2 = m.expectAck;                  // a slow reply to the first attempt still counts
        sha256((uint8_t *)&m.expectAck, 4, data, 5 + m.text.length(), pub_, 32);
        Pkt p; p.header = T_TXT << 2; p.payload[0] = c->pub[0]; p.payload[1] = pub_[0]; p.payloadLen = 2 + encryptThenMac(secretFor(*c), p.payload + 2, data, 5 + m.text.length());
        c->outPathLen = 0xFF; sendFlood(p); Log.printf("[mc] retrying message to %s by flood\n", c->name.c_str());
    }
    if (contactsDirty_ && millis() - contactsDirty_ > 20000) { saveContacts(); contactsDirty_ = 0; }
}
}
