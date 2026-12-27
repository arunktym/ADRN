// Thin view over the MeshCore node for the app and the web interface.
#pragma once
#include <Arduino.h>
#include <vector>
#include <functional>
namespace adrn {
struct NodeView { String key, name, sub, detail; time_t lastHeard = 0; uint8_t type = 1; };   // type: 1 chat, 2 repeater, 3 room, 4 sensor
struct MsgView { time_t when = 0; String thread, sender, text; bool outgoing = false, acked = false, channel = false; uint8_t hops = 0; };
struct ThreadView { String key, title; bool channel; unsigned count; };
const char *meshProtoName();
void meshBegin(std::function<void(const MsgView &)> onMessage);
void meshTick();
String meshStatusLine();                           // one-line summary for the menu page
std::vector<ThreadView> meshThreads();             // channels first, then direct-message threads
std::vector<MsgView> meshMessages(const String &thread);
std::vector<NodeView> meshNodes();
bool meshSend(const String &text, const String &thread);   // thread: "#<channel>" or node key
bool meshAnnounce(bool flood);
unsigned meshUnread(); void meshMarkRead();
void meshFlush();                                  // contacts still only in memory go to the card (before sleep)
String meshDefaultThread();
void meshClearMessages(); void meshClearNodes();
}
