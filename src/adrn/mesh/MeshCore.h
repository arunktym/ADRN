// MeshCore-compatible companion node: Ed25519 identity, signed adverts, AES-128 + HMAC datagrams to
// contacts (X25519 shared secret), group channels (Public by default), flood/direct routing with
// return paths and ACKs. Does not repeat other nodes' packets (companion role), like the stock app.
#pragma once
#include <Arduino.h>
#include <vector>
#include <functional>

namespace adrn {
struct McContact {
    uint8_t pub[32]; String name; uint8_t type = 1;        // 1 chat, 2 repeater, 3 room, 4 sensor
    double lat = 0, lon = 0; uint32_t lastAdvert = 0; time_t lastHeard = 0;
    uint8_t outPathLen = 0xFF, outPath[64]; float snr = 0; uint8_t hops = 0;
    bool secretValid = false; uint8_t secret[32];
    String id() const { char b[9]; snprintf(b, sizeof b, "%02X%02X%02X%02X", pub[0], pub[1], pub[2], pub[3]); return b; }
};
struct McChannel { String name; uint8_t secret[32]; uint8_t hash; uint8_t keyLen; };
struct McMessage { time_t when = 0; String peer; /* contact id or channel name */ bool channel = false; bool outgoing = false; bool acked = false; String sender; String text; float snr = 0; uint8_t hops = 0; uint32_t expectAck = 0, expectAck2 = 0; /* first attempt and retry */ uint32_t ts = 0; /* sender time stamp, for duplicates */ uint32_t sentMs = 0; uint8_t attempt = 0; };
struct McSettings { String name; bool enabled = true, shareLocation = false; uint16_t advertHours = 0; bool floodAdvert = false; };

class MeshCore {
public:
    void begin();
    void tick();
    void handlePacket(const uint8_t *raw, size_t len, float snr, float rssi);   // also used by the serial test injector
    bool sendText(const String &text, const String &contactId);      // direct message
    bool sendChannel(const String &text, const String &channelName); // group message
    bool sendAdvert(bool flood);
    const McSettings &settings() const { return s_; }
    void saveSettings(const McSettings &s);
    const std::vector<McContact> &contacts() const { return contacts_; }
    const std::vector<McChannel> &channels() const { return channels_; }
    const std::vector<McMessage> &messages() const { return msgs_; }
    bool addChannel(const String &name, const String &pskBase64, String &err);
    void removeChannel(const String &name);
    const McContact *contact(const String &id) const;
    String myId() const { return idOf(pub_); }
    String myPubHex() const;
    static String idOf(const uint8_t *pub) { char b[9]; snprintf(b, sizeof b, "%02X%02X%02X%02X", pub[0], pub[1], pub[2], pub[3]); return b; }
    void clearMessages(); void clearContacts();
    uint32_t relays() const { return relays_; } uint32_t lastRelayMs() const { return lastRelayMs_; }
    uint32_t rxTotal() const { return rxTotal_; } uint32_t rxBad() const { return rxBad_; }
    unsigned unread() const { return unread_; } void markRead() { unread_ = 0; }
    uint32_t changes() const { return changes_; }   // rises with every stored message and delivery receipt: open pages redraw on it
    void presetChanged();                           // the radio preset was changed: take its path hash size
    void flush();                                   // write contacts that are only in memory (before sleep or restart)
    std::function<void(const McMessage &)> onMessage;
private:
    struct Pkt { uint8_t header = 0; uint8_t pathLen = 0; uint8_t path[64]; uint8_t payload[184]; uint16_t payloadLen = 0; uint16_t tc[2] = {0, 0};
        uint8_t route() const { return header & 3; } uint8_t type() const { return (header >> 2) & 15; }
        bool flood() const { return route() == 0 || route() == 1; } bool hasTc() const { return route() == 0 || route() == 3; }
        uint8_t hashSize() const { return (pathLen >> 6) + 1; } uint8_t hashCount() const { return pathLen & 63; } };
    bool parse(Pkt &p, const uint8_t *raw, size_t len);
    size_t write(const Pkt &p, uint8_t *raw);
    void hashOf(const Pkt &p, uint8_t out[8]);
    bool seen(const Pkt &p, bool mark);
    bool transmit(Pkt &p);
    bool sendFlood(Pkt &p); bool sendDirect(Pkt &p, const uint8_t *path, uint8_t pathLen); bool sendZeroHop(Pkt &p);
    int encryptThenMac(const uint8_t *secret, uint8_t *dest, const uint8_t *src, int len);
    int macThenDecrypt(const uint8_t *secret, uint8_t *dest, const uint8_t *src, int len);
    const uint8_t *secretFor(McContact &c);
    McContact *findByHash(uint8_t h, int from, int &idx);
    void onAdvert(Pkt &p, float snr);
    void onPeerData(Pkt &p, float snr);
    void onGroup(Pkt &p, float snr);
    void onAck(uint32_t crc);
    void sendPathReturn(McContact &c, const uint8_t *secret, const uint8_t *inPath, uint8_t inPathLen, uint8_t extraType, const uint8_t *extra, uint8_t extraLen, bool flood, const uint8_t *viaPath = nullptr, uint8_t viaLen = 0);
    void appendMessage(const McMessage &m); void loadMessages(); void saveContacts(); void loadContacts(); void saveChannels(); void loadChannels();
    McSettings s_;
    uint8_t pub_[32], prv_[64];
    std::vector<McContact> contacts_; std::vector<McChannel> channels_; std::vector<McMessage> msgs_;
    uint8_t seen_[160][8]; uint16_t seenPos_ = 0;
    uint8_t own_[16][8] = {}; uint8_t ownPos_ = 0; uint32_t relays_ = 0, lastRelayMs_ = 0;
    uint32_t rxTotal_ = 0, rxBad_ = 0; unsigned unread_ = 0; uint32_t lastAdvert_ = 0, contactsDirty_ = 0;
    uint8_t pathHash_ = 1;
    uint32_t changes_ = 0;
    void saveMessages();
};
extern MeshCore meshcore;
}
