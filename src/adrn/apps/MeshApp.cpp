// Mesh app: MeshCore companion. Pages: menu, threads, chat, contacts, settings.
#include "Apps.h"
#include "../ui/Shell.h"
#include "../ui/LvglPort.h"
#include "../mesh/MeshFacade.h"
#include "../mesh/MeshCore.h"
#include "../hal/Board.h"
#include "../hal/Radio.h"
#include <algorithm>
#include <time.h>

namespace adrn {
enum MeshPage { MP_MENU, MP_THREADS, MP_CHAT, MP_NODES, MP_SETTINGS, MP_SCAN };
static MeshPage page = MP_MENU;
static String thread;
static lv_obj_t *buildMesh(lv_obj_t *parent);
static void scanStop();
static void goPage(MeshPage p) { if (page == MP_SCAN && p != MP_SCAN) scanStop(); page = p; lv_obj_clean(shell.content()); buildMesh(shell.content()); lvport.setRefresh(Refresh::Clean); }
static void ago(time_t t, char *b, size_t n) {
    time_t now = time(nullptr); if (!t || now < 1600000000) { snprintf(b, n, "unknown"); return; }
    long d = now - t; if (d < 60) snprintf(b, n, "%lds ago", d); else if (d < 3600) snprintf(b, n, "%ldm ago", d / 60); else if (d < 86400) snprintf(b, n, "%ldh ago", d / 3600); else snprintf(b, n, "%ldd ago", d / 86400);
}
static void hhmm(time_t t, char *b, size_t n) { if (t < 1600000000) { snprintf(b, n, "--:--"); return; } struct tm tm; localtime_r(&t, &tm); strftime(b, n, "%H:%M", &tm); }
static String threadTitle(const String &k) { for (auto &t : meshThreads()) if (t.key == k) return t.title; if (k.startsWith("#")) return k; for (auto &n : meshNodes()) if (n.key == k) return n.name; return k; }
static char *dupKey(const String &s) { return strdup(s.c_str()); }
static void freeOnDelete(lv_obj_t *o) { lv_obj_add_event_cb(o, [](lv_event_t *e) { free(lv_obj_get_user_data(lv_event_get_target(e))); }, LV_EVENT_DELETE, nullptr); }

static void compose() {
    char t[80]; snprintf(t, sizeof t, "Message to %s", threadTitle(thread).c_str());
    promptText(shell.content(), t, "", false, [](const String &txt) {
        if (txt.length()) { if (meshSend(txt, thread)) shell.toast("Sent"); else shell.toast("Send failed: radio not ready or unknown contact"); }
        goPage(MP_CHAT);
    });
}
static void buildThreads(lv_obj_t *parent) {
    Shell::makeHeader(parent, "Messages", [](lv_event_t *) { goPage(MP_MENU); });
    lv_obj_t *col = uiColumn(parent); lv_obj_set_style_pad_row(col, 6, 0); char b[120];
    for (auto &t : meshThreads()) {
        snprintf(b, sizeof b, "%s  %s\n%u message%s", t.channel ? LV_SYMBOL_LIST : LV_SYMBOL_ENVELOPE, t.title.c_str(), t.count, t.count == 1 ? "" : "s");
        lv_obj_t *bt = uiButton(col, b, [](lv_event_t *e) { thread = (const char *)lv_obj_get_user_data(lv_event_get_target(e)); goPage(MP_CHAT); });
        lv_obj_set_height(bt, 84); lv_obj_t *l = lv_obj_get_child(bt, 0); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_LEFT, 0); lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_set_user_data(bt, dupKey(t.key)); freeOnDelete(bt);
    }
    uiButton(col, LV_SYMBOL_PLUS "  Add a channel", [](lv_event_t *) {
        promptText(shell.content(), "Channel name", "", false, [](const String &name) {
            if (name.isEmpty()) { goPage(MP_THREADS); return; }
            static String n; n = name;
            promptText(shell.content(), "Channel key (base64, 16 or 32 bytes)", "", true, [](const String &key) { String err; if (key.length() && !meshcore.addChannel(n, key, err)) shell.toast(err.c_str()); goPage(MP_THREADS); });
        });
    });
    uiText(col, "Direct-message threads appear once a contact writes to you, or from Contacts > Direct message.");
}
static void buildChat(lv_obj_t *parent) {
    Shell::makeHeader(parent, threadTitle(thread).c_str(), [](lv_event_t *) { goPage(MP_THREADS); });
    meshMarkRead();
    lv_obj_t *col = uiColumn(parent); lv_obj_set_style_pad_row(col, 6, 0); lv_obj_set_height(col, shell.frameHeight() - 56 - 70);
    int n = 0; char b[300], tm[8];
    // the newest 50: a long channel history made the list taller than the UI library's coordinates reach, and it no
    // longer opened at the newest message
    auto all = meshMessages(thread); size_t first = all.size() > 50 ? all.size() - 50 : 0;
    for (size_t mi = first; mi < all.size(); mi++) { auto &m = all[mi];
        hhmm(m.when, tm, sizeof tm);
        lv_obj_t *box = lv_obj_create(col); lv_obj_set_width(box, lv_pct(92)); lv_obj_set_height(box, LV_SIZE_CONTENT); lv_obj_set_style_pad_all(box, 8, 0); lv_obj_set_style_radius(box, 8, 0);
        if (m.outgoing) { lv_obj_set_style_bg_color(box, lv_color_black(), 0); lv_obj_set_style_text_color(box, lv_color_white(), 0); lv_obj_set_style_align(box, LV_ALIGN_TOP_RIGHT, 0); }
        else lv_obj_set_style_align(box, LV_ALIGN_TOP_LEFT, 0);
        String tail; if (m.outgoing && !m.channel) tail = m.acked ? "  " LV_SYMBOL_OK " delivered" : "  sending"; else if (!m.outgoing && m.hops) tail = String("  ") + m.hops + " hop" + (m.hops == 1 ? "" : "s");
        snprintf(b, sizeof b, "%s  %s%s\n%s", m.sender.c_str(), tm, tail.c_str(), m.text.c_str());
        lv_obj_t *l = lv_label_create(box); lv_label_set_text(l, b); lv_obj_set_width(l, lv_pct(100)); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        n++;
    }
    if (!n) uiText(col, thread.startsWith("#") ? "No messages on this channel yet. Messages from nearby nodes appear here." : "No messages with this node yet.");
    else lv_obj_scroll_to_y(col, LV_COORD_MAX, LV_ANIM_OFF);
    // an open chat redraws when a message or a delivery receipt arrives (it used to stay as it was until reopened)
    static uint32_t shownAt; shownAt = meshcore.changes();
    lv_timer_t *watch = lv_timer_create([](lv_timer_t *) { if (meshcore.changes() != shownAt && page == MP_CHAT && !Shell::popupOpen()) goPage(MP_CHAT); }, 1500, nullptr);
    lv_obj_add_event_cb(col, [](lv_event_t *e) { lv_timer_del((lv_timer_t *)lv_event_get_user_data(e)); }, LV_EVENT_DELETE, watch);
    lv_obj_t *bar = lv_obj_create(parent); lv_obj_remove_style_all(bar); lv_obj_set_size(bar, lv_pct(100), 62); lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_t *w = lv_btn_create(bar); lv_obj_set_size(w, lv_pct(100), 56); lv_obj_center(w);
    lv_obj_add_event_cb(w, [](lv_event_t *) { compose(); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *wl = lv_label_create(w); lv_label_set_text(wl, LV_SYMBOL_EDIT "  Write a message"); lv_obj_center(wl);
}
static void nodePopup(const String &key) {
    NodeView nv; bool f = false; for (auto &n : meshNodes()) if (n.key == key) { nv = n; f = true; } if (!f) return;
    lv_obj_t *body = Shell::popup(nv.name.c_str(), 760); lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(body, 8, 0);
    char b[300], a[24]; ago(nv.lastHeard, a, sizeof a);
    snprintf(b, sizeof b, "ID: %s\nLast heard: %s\n%s", nv.sub.c_str(), a, nv.detail.c_str()); uiText(body, b);
    { const McContact *c = meshcore.contact(key); if (c && (c->lat != 0 || c->lon != 0)) { snprintf(b, sizeof b, "Position: %.5f, %.5f", c->lat, c->lon); uiText(body, b); } }
    if (nv.type == 1) { lv_obj_t *bt = uiButton(body, LV_SYMBOL_EDIT "  Direct message", [](lv_event_t *e) { thread = (const char *)lv_obj_get_user_data(lv_event_get_target(e)); Shell::closePopup(); goPage(MP_CHAT); }); lv_obj_set_user_data(bt, dupKey(key)); freeOnDelete(bt); }
    else uiText(body, nv.type == 2 ? "Repeaters relay traffic; they do not chat." : "Rooms and sensors are not supported for chat yet.");
}
static void buildNodes(lv_obj_t *parent) {
    Shell::makeHeader(parent, "Contacts", [](lv_event_t *) { goPage(MP_MENU); });
    lv_obj_t *col = uiColumn(parent); lv_obj_set_style_pad_row(col, 6, 0); char b[220], a[24];
    snprintf(b, sizeof b, "This node: %s  %s", meshcore.settings().name.c_str(), meshcore.myId().c_str());
    uiText(col, b);
    auto list = meshNodes(); std::sort(list.begin(), list.end(), [](const NodeView &x, const NodeView &y) { return x.lastHeard > y.lastHeard; });
    for (auto &n : list) {
        ago(n.lastHeard, a, sizeof a);
        snprintf(b, sizeof b, "%s  %s\n%s   %s", n.type == 2 ? LV_SYMBOL_LOOP : n.type == 3 ? LV_SYMBOL_HOME : LV_SYMBOL_ENVELOPE, n.name.c_str(), a, n.detail.c_str());
        lv_obj_t *bt = uiButton(col, b, [](lv_event_t *e) { nodePopup((const char *)lv_obj_get_user_data(lv_event_get_target(e))); });
        lv_obj_set_height(bt, LV_SIZE_CONTENT); lv_obj_t *l = lv_obj_get_child(bt, 0); lv_obj_set_width(l, lv_pct(100)); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_LEFT, 0); lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_set_user_data(bt, dupKey(n.key)); freeOnDelete(bt);
    }
    if (list.empty()) uiText(col, "Nothing heard yet. Nodes appear as soon as an advert or message is received on this preset.");
    else uiButton(col, LV_SYMBOL_TRASH "  Forget all", [](lv_event_t *) { meshClearNodes(); goPage(MP_NODES); });
}
// Scan: announce on the air, then list every node heard while the page is open.
static time_t scanStart = 0; static lv_timer_t *scanTimer = nullptr; static lv_obj_t *scanList = nullptr, *scanHead = nullptr; static unsigned scanSeen = 0;
static void scanFill() {
    if (!scanList) return;
    lv_obj_clean(scanList);
    auto list = meshNodes(); std::sort(list.begin(), list.end(), [](const NodeView &x, const NodeView &y) { return x.lastHeard > y.lastHeard; });
    unsigned n = 0; char b[220], a[24];
    for (auto &nd : list) {
        if (nd.lastHeard < scanStart) continue;
        n++; ago(nd.lastHeard, a, sizeof a);
        snprintf(b, sizeof b, "%s  %s\n%s   %s", nd.type == 2 ? LV_SYMBOL_LOOP : nd.type == 3 ? LV_SYMBOL_HOME : LV_SYMBOL_ENVELOPE, nd.name.c_str(), a, nd.detail.c_str());
        lv_obj_t *bt = uiButton(scanList, b, [](lv_event_t *e) { nodePopup((const char *)lv_obj_get_user_data(lv_event_get_target(e))); });
        lv_obj_set_height(bt, LV_SIZE_CONTENT); lv_obj_t *l = lv_obj_get_child(bt, 0); lv_obj_set_width(l, lv_pct(100)); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_user_data(bt, dupKey(nd.key)); freeOnDelete(bt);
    }
    long el = time(nullptr) - scanStart;
    snprintf(b, sizeof b, "%s  %lds   %u node%s heard   rx %u packets", n ? LV_SYMBOL_OK : LV_SYMBOL_REFRESH, el < 0 ? 0 : el, n, n == 1 ? "" : "s", (unsigned)meshcore.rxTotal());
    if (scanHead) lv_label_set_text(scanHead, b);
    if (!n) uiText(scanList, "Listening. Nearby MeshCore nodes answer an advert within a few seconds; repeaters further away take longer. Nothing heard means no node is in range on this preset.");
    scanSeen = n;
}
static void scanStop() { if (scanTimer) { lv_timer_del(scanTimer); scanTimer = nullptr; } scanList = nullptr; scanHead = nullptr; }
static void buildScan(lv_obj_t *parent) {
    Shell::makeHeader(parent, "Scan for nodes", [](lv_event_t *) { scanStop(); goPage(MP_MENU); });
    lv_obj_t *col = uiColumn(parent); lv_obj_set_style_pad_row(col, 8, 0);
    scanHead = lv_label_create(col); lv_label_set_text(scanHead, LV_SYMBOL_REFRESH "  Announcing..."); lv_obj_set_width(scanHead, lv_pct(100)); lv_label_set_long_mode(scanHead, LV_LABEL_LONG_WRAP);
    uiButton(col, LV_SYMBOL_UPLOAD "  Announce again (flood)", [](lv_event_t *) { shell.toast(meshcore.sendAdvert(true) ? "Flood advert sent" : "Radio not ready"); });
    scanList = lv_obj_create(col); lv_obj_remove_style_all(scanList); lv_obj_set_width(scanList, lv_pct(100)); lv_obj_set_height(scanList, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(scanList, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(scanList, 6, 0);
    lv_obj_add_event_cb(scanList, [](lv_event_t *) { scanStop(); }, LV_EVENT_DELETE, nullptr);   // leaving by any route stops the timer
    scanStart = time(nullptr) - 1; scanSeen = 0;
    bool ok = meshcore.sendAdvert(true);   // flood only: a zero-hop copy first is the same packet, and repeaters that heard it would not pass the flood on
    if (!ok) shell.toast("Radio not ready");
    scanFill();
    if (scanTimer) lv_timer_del(scanTimer);
    scanTimer = lv_timer_create([](lv_timer_t *) {
        static unsigned lastRx = 0; static unsigned ticks = 0; ticks++;
        unsigned rx = meshcore.rxTotal();
        if (rx != lastRx) { lastRx = rx; scanFill(); return; }                 // new packet: rebuild the list
        if (scanHead && scanSeen == 0) { char b[120]; long el = time(nullptr) - scanStart; snprintf(b, sizeof b, LV_SYMBOL_REFRESH "  %lds   0 nodes heard   rx %u packets", el < 0 ? 0 : el, rx); lv_label_set_text(scanHead, b); }
    }, 5000, nullptr);
}
static void buildSettings(lv_obj_t *parent) {
    Shell::makeHeader(parent, "Mesh settings", [](lv_event_t *) { goPage(MP_MENU); });
    lv_obj_t *col = uiColumn(parent); lv_obj_set_style_pad_row(col, 8, 0); char b[200];
    uiText(col, "Region preset");
    lv_obj_t *dd = lv_dropdown_create(col); { String opts; for (uint8_t i = 0; i < LORA_PRESET_COUNT; i++) { if (i) opts += "\n"; opts += LORA_PRESETS[i].name; } lv_dropdown_set_options(dd, opts.c_str()); }
    lv_dropdown_set_selected(dd, loraPresetIndex()); lv_obj_set_width(dd, lv_pct(100));
    lv_obj_add_event_cb(dd, [](lv_event_t *e) { applyLoraPreset(lv_dropdown_get_selected(lv_event_get_target(e))); goPage(MP_SETTINGS); }, LV_EVENT_VALUE_CHANGED, nullptr);
    {
        const McSettings &s = meshcore.settings();
        uiToggle(col, "Mesh enabled", s.enabled, [](lv_event_t *e) { McSettings s = meshcore.settings(); s.enabled = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); meshcore.saveSettings(s); board.setLoRa(s.enabled); shell.toast(s.enabled ? (board.status().lora ? "LoRa radio on" : "LoRa radio not found") : "LoRa radio off"); });
        snprintf(b, sizeof b, LV_SYMBOL_EDIT "  Name: %s", s.name.c_str());
        uiButton(col, b, [](lv_event_t *) { promptText(shell.content(), "Node name (shown in adverts, up to 30 characters)", meshcore.settings().name.c_str(), false, [](const String &t) { if (t.length()) { McSettings s = meshcore.settings(); s.name = t.substring(0, 30); meshcore.saveSettings(s); } goPage(MP_SETTINGS); }); });
        uiToggle(col, "GPS position in adverts", s.shareLocation, [](lv_event_t *e) { McSettings s = meshcore.settings(); s.shareLocation = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); meshcore.saveSettings(s); });
        snprintf(b, sizeof b, LV_SYMBOL_REFRESH "  Auto advert: %s", s.advertHours ? (String("every ") + s.advertHours + " h").c_str() : "off");
        uiButton(col, b, [](lv_event_t *e) { static const uint16_t v[] = { 0, 1, 3, 6, 12, 24 }; McSettings s = meshcore.settings(); int i = 0; for (int k = 0; k < 6; k++) if (v[k] == s.advertHours) i = k; s.advertHours = v[(i + 1) % 6]; meshcore.saveSettings(s); char t[80]; snprintf(t, sizeof t, LV_SYMBOL_REFRESH "  Auto advert: %s", s.advertHours ? (String("every ") + s.advertHours + " h").c_str() : "off"); lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), t); });
        uiToggle(col, "Flood auto adverts", s.floodAdvert, [](lv_event_t *e) { McSettings s = meshcore.settings(); s.floodAdvert = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED); meshcore.saveSettings(s); });
        uiButton(col, LV_SYMBOL_UPLOAD "  Advert now: zero hop (neighbours)", [](lv_event_t *) { shell.toast(meshcore.sendAdvert(false) ? "Advert sent" : "Radio not ready"); });
        uiButton(col, LV_SYMBOL_UPLOAD "  Advert now: flood (whole mesh)", [](lv_event_t *) { shell.toast(meshcore.sendAdvert(true) ? "Flood advert sent" : "Radio not ready"); });
        snprintf(b, sizeof b, "Identity: %s\nPublic key %s...", meshcore.myId().c_str(), meshcore.myPubHex().substring(0, 24).c_str()); uiText(col, b);
        for (auto &c : meshcore.channels()) if (c.name != "Public") { lv_obj_t *bt = uiButton(col, (String(LV_SYMBOL_TRASH "  Remove channel #") + c.name).c_str(), [](lv_event_t *e) { meshcore.removeChannel((const char *)lv_obj_get_user_data(lv_event_get_target(e))); goPage(MP_SETTINGS); }); lv_obj_set_user_data(bt, dupKey(c.name)); freeOnDelete(bt); }
        uiButton(col, LV_SYMBOL_TRASH "  Delete all messages", [](lv_event_t *) { meshClearMessages(); shell.toast("Messages deleted"); });
        uiText(col, "Companion node: it does not repeat other nodes' packets. Compatible with MeshCore repeaters, companions and the MeshCore app on the same preset.");
    }
}
static lv_obj_t *buildMesh(lv_obj_t *parent) {
    if (page == MP_THREADS) { buildThreads(parent); return parent; }
    if (page == MP_CHAT) { buildChat(parent); return parent; }
    if (page == MP_NODES) { buildNodes(parent); return parent; }
    if (page == MP_SETTINGS) { buildSettings(parent); return parent; }
    if (page == MP_SCAN) { buildScan(parent); return parent; }
    Shell::makeHeader(parent, "Mesh");
    lv_obj_t *col = uiColumn(parent); lv_obj_set_style_pad_row(col, 10, 0); char b[120];
    uiText(col, meshStatusLine().c_str());
    snprintf(b, sizeof b, LV_SYMBOL_ENVELOPE "  Messages%s", meshUnread() ? (String("  (") + meshUnread() + " new)").c_str() : "");
    uiButton(col, b, [](lv_event_t *) { goPage(MP_THREADS); });
    uiButton(col, LV_SYMBOL_WIFI "  Scan for nodes", [](lv_event_t *) { goPage(MP_SCAN); });
    uiButton(col, LV_SYMBOL_LIST "  Contacts", [](lv_event_t *) { goPage(MP_NODES); });
    uiButton(col, LV_SYMBOL_SETTINGS "  Settings", [](lv_event_t *) { goPage(MP_SETTINGS); });
    uiButton(col, LV_SYMBOL_UPLOAD "  Announce myself now", [](lv_event_t *) { shell.toast(meshAnnounce(false) ? "Advert sent" : "Radio not ready"); });
    return col;
}
void registerMeshApp() { page = MP_MENU; thread = meshDefaultThread(); shell.registerApp({ "Mesh", LV_SYMBOL_SHUFFLE, [](lv_obj_t *p) { scanStop(); page = MP_MENU; return buildMesh(p); } }); }
}
