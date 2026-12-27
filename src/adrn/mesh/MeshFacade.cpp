#include "MeshFacade.h"
#include "MeshCore.h"
#include "../hal/Radio.h"
#include "../hal/Board.h"
#include <time.h>

namespace adrn {
const char *meshProtoName() { return "MeshCore"; }
void meshBegin(std::function<void(const MsgView &)> cb) {
    meshcore.begin(); meshcore.onMessage = [cb](const McMessage &m) { MsgView v; v.when = m.when; v.thread = m.channel ? "#" + m.peer : m.peer; v.sender = m.sender; v.text = m.text; v.hops = m.hops; v.channel = m.channel; if (cb) cb(v); };
}
void meshTick() { meshcore.tick(); }
String meshStatusLine() {
    char b[160];
    if (!meshcore.settings().enabled) return "Mesh is off. The LoRa radio is powered down; turn Mesh on in Settings.";
    if (!board.status().lora) return "No LoRa radio found";
    { unsigned rep = 0; for (auto &c : meshcore.contacts()) if (c.type == 2) rep++;
        snprintf(b, sizeof b, "MeshCore %s  %.3f MHz  SF%u\n%u contacts (%u repeaters)  %u channels  rx %u  relayed %u", meshcore.settings().enabled ? "on" : "off", radio.params().freqMHz, radio.params().sf, (unsigned)meshcore.contacts().size(), rep, (unsigned)meshcore.channels().size(), (unsigned)meshcore.rxTotal(), (unsigned)meshcore.relays()); }
    return b;
}
String meshDefaultThread() { return "#Public"; }
std::vector<ThreadView> meshThreads() {
    std::vector<ThreadView> v;
    {
        for (auto &c : meshcore.channels()) { ThreadView t{ "#" + c.name, "#" + c.name, true, 0 }; for (auto &m : meshcore.messages()) if (m.channel && m.peer == c.name) t.count++; v.push_back(t); }
        for (auto &m : meshcore.messages()) { if (m.channel) continue; bool f = false; for (auto &x : v) if (x.key == m.peer) { x.count++; f = true; } if (!f) { const McContact *c = meshcore.contact(m.peer); v.push_back({ m.peer, c ? c->name : m.peer, false, 1 }); } }
    }
    return v;
}
std::vector<MsgView> meshMessages(const String &thread) {
    std::vector<MsgView> v;
    { for (auto &m : meshcore.messages()) { String k = m.channel ? "#" + m.peer : m.peer; if (k != thread) continue; MsgView x; x.when = m.when; x.thread = k; x.sender = m.outgoing ? "me" : m.sender; x.text = m.text; x.outgoing = m.outgoing; x.acked = m.acked; x.channel = m.channel; x.hops = m.hops; v.push_back(x); } }
    return v;
}
std::vector<NodeView> meshNodes() {
    std::vector<NodeView> v; char b[120];
    { for (auto &c : meshcore.contacts()) { NodeView x; x.key = c.id(); x.name = c.name; x.sub = c.id(); x.type = c.type; snprintf(b, sizeof b, "%s  SNR %.1f  %u hop%s%s", c.type == 2 ? "repeater" : c.type == 3 ? "room" : c.type == 4 ? "sensor" : "node", c.snr, c.hops, c.hops == 1 ? "" : "s", c.outPathLen == 0xFF ? "" : "  direct path"); x.detail = b; x.lastHeard = c.lastHeard; v.push_back(x); } }
    return v;
}
bool meshSend(const String &text, const String &thread) {
    if (thread.startsWith("#")) return meshcore.sendChannel(text, thread.substring(1));
    return meshcore.sendText(text, thread);
}
bool meshAnnounce(bool flood) { return meshcore.sendAdvert(flood); }
unsigned meshUnread() { return meshcore.unread(); }
void meshMarkRead() { meshcore.markRead(); }
void meshFlush() { meshcore.flush(); }
void meshClearMessages() { meshcore.clearMessages(); }
void meshClearNodes() { meshcore.clearContacts(); }
}
