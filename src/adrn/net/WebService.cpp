#include "../hal/Log.h"
#include "WebService.h"
#include <WebServer.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <SD.h>
#include <Preferences.h>
#include <esp_rom_crc.h>
#include "WifiManager.h"
#include "../hal/Board.h"
#include "../hal/Display.h"
#include "../mesh/MeshFacade.h"

namespace adrn {
WebService web;
const char *WebService::USER = "adrn";
// Subclass only to see whether the current request is a multipart upload: the stock server calls the
// upload callback for raw bodies too, where upload() dereferences a null pointer.
class AdrnServer : public WebServer { public: AdrnServer(uint16_t p) : WebServer(p) {} bool inUpload() const { return (bool)_currentUpload; } };
static AdrnServer *server = nullptr;
// Upload endpoints: multipart only. The stock FunctionRequestHandler also claims raw bodies, and the
// library's raw loop then blocks or crashes on clients that send a non-multipart POST (digest preflight).
static void reqReset();
class UploadHandler : public RequestHandler {
public:
    UploadHandler(const char *uri, std::function<void()> fn, std::function<void()> ufn) : uri_(uri), fn_(fn), ufn_(ufn) {}
    bool canHandle(HTTPMethod m, String uri) override { bool mine = m == HTTP_POST && uri == uri_; if (mine) reqReset(); return mine; }   // asked once per request, before its body is read: a cancelled upload leaves nothing behind for the next
    bool canUpload(String uri) override { return uri == uri_; }
    bool canRaw(String) override { return false; }
    bool handle(WebServer &, HTTPMethod, String) override { fn_(); return true; }
    void upload(WebServer &, String, HTTPUpload &) override { ufn_(); }
private:
    String uri_; std::function<void()> fn_, ufn_;
};
static void onUpload(const char *uri, std::function<void()> fn, std::function<void()> ufn) { server->addHandler(new UploadHandler(uri, fn, ufn)); }
static File uploadFile;
static bool otaOk = false;
static uint32_t uploadBytes = 0;
static bool uploadOver = false, uploadRejected = false;
static bool uploadFailed = false;
// One request can carry several files. These hold the outcome of the whole request; the per-file flags above are
// reset as each file starts, which used to let a good last file hide a failed first one.
static bool reqAnyFile = false, reqOver = false, reqFailed = false, reqRejected = false;
static void reqReset() { reqAnyFile = reqOver = reqFailed = reqRejected = false; }
static uint32_t uploadLastAt = 0;        // millis of the last chunk, releases the display hold if a client vanishes
static const char *SHARES_FILE = "/adrn/shares.txt";
static const char *TEXT_FILE = "/adrn/share.txt";

static const char PAGE[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ADRN by Pentapod</title><link rel="icon" href="data:image/svg+xml,<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 64 64'><rect width='64' height='64' rx='14' fill='%23111'/><path d='M17 47 32 18 47 47' fill='none' stroke='%23fff' stroke-width='7' stroke-linecap='round' stroke-linejoin='round'/><path d='M24 38h16' stroke='%23fff' stroke-width='7' stroke-linecap='round'/></svg>"><style>body{font-family:system-ui,sans-serif;margin:0;background:#f4f4f4;color:#111}header{background:#111;color:#fff;padding:14px 20px;font-size:20px;display:flex;justify-content:space-between}
header{align-items:center}.brand{display:flex;align-items:center;gap:10px;font-weight:600;letter-spacing:.18em}header a{color:#ccc;margin-left:14px;font-size:15px}main{max-width:900px;margin:20px auto;padding:0 12px}section{background:#fff;border-radius:10px;padding:16px;margin-bottom:16px;box-shadow:0 1px 3px #0002}
h2{margin:0 0 12px;font-size:17px}table{width:100%;border-collapse:collapse}td{padding:6px 4px;border-bottom:1px solid #eee;vertical-align:top}a{color:#06c;text-decoration:none}
button{padding:6px 12px;border:1px solid #888;border-radius:6px;background:#fff;cursor:pointer}button.d{color:#b00}#path{font-family:monospace}
.st td:first-child{color:#666;width:34%}progress{width:100%}textarea{width:100%;box-sizing:border-box;height:120px;font:15px monospace}pre{background:#111;color:#ddd;padding:10px;border-radius:6px;max-height:360px;overflow:auto;font-size:12px}
input[type=text],input[type=password]{padding:6px;border:1px solid #aaa;border-radius:6px}img#scr{max-width:100%;border:1px solid #ccc}.m{color:#666;font-size:13px}</style></head><body>
<header><span class="brand"><svg viewBox="0 0 64 64" width="28" height="28"><rect width="64" height="64" rx="14" fill="#fff"/><path d="M17 47 32 18 47 47" fill="none" stroke="#111" stroke-width="7" stroke-linecap="round" stroke-linejoin="round"/><path d="M24 38h16" stroke="#111" stroke-width="7" stroke-linecap="round"/></svg>ADRN</span><span><a href="#files">Files</a><a href="#shares">Share</a><a href="#text">Text</a><a href="#screen">Screen</a><a href="#logs">Logs</a><a href="#settings">Settings</a></span></header><main>
<section><h2>Status</h2><table class="st" id="status"></table></section>
<section id="files"><h2>Files <span id="path"></span></h2><div style="margin-bottom:10px"><button onclick="up()">&#8593; Up</button> <button onclick="mk()">New folder</button>
<input type="file" id="f" multiple style="margin-left:12px"><button onclick="upload()">Upload here</button><progress id="p" value="0" max="100" style="display:none"></progress></div><table id="filesT"></table></section>
<section id="shares"><h2>Share links</h2><p class="m">Anyone with a link can download without a password until it expires. Create one with the Share button next to a file or folder.</p><table id="sharesT"></table></section>
<section id="text"><h2>Text share</h2><p class="m">Text saved here appears in the Share app on the device, and text sent from the device appears here.</p><textarea id="txt"></textarea><div style="margin-top:8px"><button onclick="saveText()">Save to device</button> <button onclick="loadText()">Reload</button> <span id="txts" class="m"></span></div></section>
<section id="mesh"><h2>Mesh</h2><div id="meshS" class="m"></div><p><select id="mthread" onchange="meshv()"></select></p><table id="meshT"></table><p><input type="text" id="mtxt" placeholder="message" size="40" maxlength="160"> <button onclick="msend()">Send</button></p><table id="nodeT"></table></section>
<section id="screen"><h2>Screen</h2><button onclick="shot()">Capture</button> <span class="m">what the e-paper shows right now</span><br><br><img id="scr" alt=""></section>
<section id="logs"><h2>Logs</h2><button onclick="slog()">Device log</button> <button onclick="alog()">Access log</button><pre id="logp"></pre></section>
<section id="settings"><h2>Settings</h2>
<p><b>Web password</b> <input type="password" id="pw1" placeholder="new password (8+)"> <input type="password" id="pw2" placeholder="repeat"> <button onclick="pw()">Change</button> <span id="pws" class="m"></span></p>
<p><b>Backup</b> <a href="/api/settings" download="adrn-settings.txt"><button>Download settings</button></a> <input type="file" id="sf" accept=".txt"> <button onclick="restore()">Restore</button> <span id="sfs" class="m"></span><br><span class="m">Includes Wi-Fi networks and passwords, web options, calibration and keyboard pairing. Not the web password or share links.</span></p>
<p><b>Firmware update</b> <input type="file" id="fw" accept=".bin"> <button onclick="ota()">Flash</button> <span id="otas"></span></p>
<p class="m">Drop box: <span id="dropi"></span></p></section>
<p class="m" style="text-align:center">ADRN by Pentapod &middot; <a href="https://pentapod.io" rel="noopener">pentapod.io</a> &middot; free and open source</p>
</main><script>
let cur='/';
async function j(u,o){const r=await fetch(u,o);if(!r.ok)throw new Error(await r.text());return r.json()}
async function t(u,o){const r=await fetch(u,o);const x=await r.text();if(!r.ok)throw new Error(x);return x}
function esc(s){return String(s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]))}
function enc(s){return encodeURIComponent(s).replace(/['()!*]/g,c=>'%'+c.charCodeAt(0).toString(16))}
async function status(){const s=await j('/api/status');const tb=document.getElementById('status');tb.innerHTML='';for(const k in s)tb.innerHTML+=`<tr><td>${esc(k)}</td><td>${esc(s[k])}</td></tr>`;
document.getElementById('dropi').innerHTML=s.dropbox==='on'?`enabled at <a href="/drop" target="_blank">${location.origin}/drop</a>`:'disabled (enable in Web server options on the device)'}
async function list(p){cur=p;document.getElementById('path').textContent=p;const d=await j('/api/list?path='+encodeURIComponent(p));const tb=document.getElementById('filesT');tb.innerHTML='';
for(const e of d){const n=esc(e.name);const full=(p==='/'?'':p)+'/'+e.name;const q=`decodeURIComponent('${enc(full)}')`;const sh=`<button onclick="share(${q})">Share</button>`;tb.innerHTML+=e.dir?`<tr><td><a href="#" onclick="list(${q});return false">&#128193; ${n}</a></td><td></td><td>${sh} <button class="d" onclick="del(${q})">Delete</button></td></tr>`
:`<tr><td><a href="/api/download?path=${encodeURIComponent(full)}">${n}</a></td><td>${(e.size/1024).toFixed(1)} KB</td><td>${sh} <button class="d" onclick="del(${q})">Delete</button></td></tr>`}}
function up(){if(cur==='/')return;list(cur.substring(0,cur.lastIndexOf('/'))||'/')}
async function mk(){const n=prompt('Folder name');if(!n)return;await fetch('/api/mkdir?path='+encodeURIComponent((cur==='/'?'':cur)+'/'+n),{method:'POST'});list(cur)}
async function del(p){if(!confirm('Delete '+p+'?'))return;await fetch('/api/delete?path='+encodeURIComponent(p),{method:'POST'});list(cur)}
function upload(){const fs=document.getElementById('f').files;if(!fs.length)return;const fd=new FormData();for(const f of fs)fd.append('file',f,f.name);const x=new XMLHttpRequest();const p=document.getElementById('p');p.style.display='block';
x.upload.onprogress=e=>p.value=e.loaded/e.total*100;x.onload=()=>{p.style.display='none';if(x.status!==200)alert(x.responseText);list(cur)};x.open('POST','/api/upload?path='+encodeURIComponent(cur));x.send(fd)}
async function share(p){const h=prompt('Link valid for how many hours? (0 = until revoked)','24');if(h===null)return;await t('/api/share?path='+encodeURIComponent(p)+'&hours='+encodeURIComponent(h),{method:'POST'});shares();location.hash='#shares'}
async function shares(){const d=await j('/api/shares');const tb=document.getElementById('sharesT');tb.innerHTML=d.length?'':'<tr><td class="m">No share links</td></tr>';
for(const s of d){const u=location.origin+'/s/'+s.token;tb.innerHTML+=`<tr><td>${esc(s.path)}</td><td><a href="${u}" target="_blank">${u}</a></td><td>${esc(s.expires)}</td><td><button onclick="navigator.clipboard.writeText('${u}')">Copy</button> <button class="d" onclick="unshare('${s.token}')">Revoke</button></td></tr>`}}
async function unshare(k){await fetch('/api/unshare?token='+k,{method:'POST'});shares()}
async function meshv(){const sel=document.getElementById('mthread');const d=await j('/api/mesh?thread='+encodeURIComponent(sel.value||''));document.getElementById('meshS').textContent=d.proto+': '+d.status.replace('\n',' | ');
if(sel.options.length!=d.threads.length){sel.innerHTML=d.threads.map(t=>`<option value="${esc(t.key)}">${esc(t.title)} (${t.count})</option>`).join('')}sel.value=d.thread;
document.getElementById('meshT').innerHTML=d.messages.map(m=>`<tr><td class="m">${esc(m.time)}</td><td><b>${esc(m.from)}</b>${m.out&&m.acked?' &#10003;':''}</td><td>${esc(m.text)}</td></tr>`).join('')||'<tr><td class="m">No messages yet</td></tr>';
document.getElementById('nodeT').innerHTML=d.nodes.map(n=>`<tr><td><b>${esc(n.name)}</b> <span class="m">${esc(n.id)}</span></td><td class="m">${esc(n.heard)}, ${esc(n.detail)}</td></tr>`).join('')}
async function msend(){const t=document.getElementById('mtxt');if(!t.value)return;try{await t2('/api/mesh/send?thread='+encodeURIComponent(document.getElementById('mthread').value),{method:'POST',body:t.value});t.value='';setTimeout(meshv,500)}catch(e){alert(e.message)}}
async function loadText(){document.getElementById('txt').value=await t('/api/text');document.getElementById('txts').textContent='loaded'}
async function saveText(){await t('/api/text',{method:'POST',body:document.getElementById('txt').value});document.getElementById('txts').textContent='saved '+new Date().toLocaleTimeString()}
function shot(){document.getElementById('scr').src='/api/screen.png?'+Date.now()}
async function t2(u,o){const r=await fetch(u,o);const x=await r.text();if(!r.ok)throw new Error(x);return x}
async function slog(){document.getElementById('logp').textContent=await t('/api/log')}
async function alog(){const d=await j('/api/accesslog');document.getElementById('logp').textContent=d.map(e=>`${e.t}  ${e.ip.padEnd(15)}  ${e.code}  ${e.what}`).join('\n')||'(empty)'}
async function pw(){const a=document.getElementById('pw1').value,b=document.getElementById('pw2').value;const s=document.getElementById('pws');if(a.length<8){s.textContent='too short';return}if(a!==b){s.textContent='passwords differ';return}
try{s.textContent=await t('/api/password',{method:'POST',body:a});alert('Password changed. Log in again with the new one.');location.reload()}catch(e){s.textContent=e.message}}
async function restore(){const f=document.getElementById('sf').files[0];if(!f)return;if(!confirm('Restore settings from '+f.name+'? The device restarts afterwards.'))return;document.getElementById('sfs').textContent=await t('/api/settings',{method:'POST',body:await f.text()})}
function ota(){const f=document.getElementById('fw').files[0];if(!f)return;if(!confirm('Flash '+f.name+'?'))return;const fd=new FormData();fd.append('firmware',f,f.name);const s=document.getElementById('otas');s.textContent='Uploading...';
fetch('/api/ota',{method:'POST',body:fd}).then(r=>r.text()).then(x=>s.textContent=x).catch(e=>s.textContent='Failed: '+e)}
status();list(cur);shares();loadText();meshv();setInterval(status,15000);setInterval(meshv,20000);
</script></body></html>)HTML";

static const char DROP_PAGE[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Drop a file</title>
<style>body{font-family:system-ui,sans-serif;background:#f4f4f4;margin:0}main{max-width:520px;margin:40px auto;background:#fff;padding:24px;border-radius:10px;box-shadow:0 1px 3px #0002}
button{padding:10px 18px;border:1px solid #888;border-radius:6px;background:#fff;font-size:16px}progress{width:100%}</style></head><body><main>
<h2>Send a file to this device</h2><p>Pick one or more files and press Send. You cannot see what is on the device.</p>
<input type="file" id="f" multiple><br><br><button onclick="go()">Send</button><progress id="p" value="0" max="100" style="display:none"></progress><p id="s"></p>
<script>function go(){const fs=document.getElementById('f').files;if(!fs.length)return;const fd=new FormData();for(const f of fs)fd.append('file',f,f.name);const x=new XMLHttpRequest();const p=document.getElementById('p');p.style.display='block';
x.upload.onprogress=e=>p.value=e.loaded/e.total*100;x.onload=()=>{p.style.display='none';document.getElementById('s').textContent=x.status===200?'Sent, thank you.':'Failed: '+x.responseText};x.open('POST','/drop');x.send(fd)}</script><p style="color:#666;font-size:13px">ADRN by Pentapod &middot; pentapod.io</p></main></body></html>)HTML";

// ---- helpers ----
static String clientIp() { return server->client().remoteIP().toString(); }
// Is this client on a network the server is set to serve? No reply is sent here: upload parts are handled before
// the request's own handler runs, and they must refuse the data without answering.
static bool scopeAllowed() {
    uint8_t sc = web.options().scope; if (sc == 0) return true;
    bool viaAp = wifi.apActive() && server->client().localIP() == WiFi.softAPIP();
    return !((sc == 1 && viaAp) || (sc == 2 && !viaAp));
}
static bool scopeOk() {
    if (scopeAllowed()) return true;
    server->send(403, "text/plain", "not served on this network"); web.logAccess(clientIp().c_str(), server->uri(), 403); return false;
}
// A page on another site can make the browser send a POST here with the saved login attached (delete files,
// restore settings, flash firmware). Browsers put the calling site in the Origin header on such requests, so a
// POST whose Origin is not this device is refused. Programs like curl send no Origin and are not affected.
static bool sameOrigin() {
    if (server->method() == HTTP_GET) return true;
    String o = server->header("Origin"); if (o.isEmpty()) return true;
    int s = o.indexOf("://"); String host = s >= 0 ? o.substring(s + 3) : o;
    return host.equalsIgnoreCase(server->hostHeader());
}
static bool auth() {
    if (!scopeOk()) return false;
    if (!sameOrigin()) { server->send(403, "text/plain", "request from another site refused"); web.logAccess(clientIp().c_str(), server->uri(), 403); return false; }
    if (!server->authenticate(WebService::USER, web.password().c_str())) {
        if (server->hasHeader("Authorization")) web.logAccess(clientIp().c_str(), server->uri(), 401);
        server->requestAuthentication(DIGEST_AUTH, "ADRN"); return false;
    }
    web.touchActivity(); web.logAccess(clientIp().c_str(), server->uri(), 200);
    return true;
}
static bool authQuiet() { return scopeAllowed() && sameOrigin() && server->authenticate(WebService::USER, web.password().c_str()); }
static bool safePath(const String &p, String &out) {
    if (!p.startsWith("/") || p.indexOf("..") >= 0 || p.indexOf('\\') >= 0) return false;
    out = p; while (out.length() > 1 && out.endsWith("/")) out.remove(out.length() - 1);
    return web.pathAllowed(out);
}
// raw request body: WebServer exposes it as "plain" unless the content type looked like a form
static String bodyText() { if (server->hasArg("plain")) return server->arg("plain"); if (server->args() > 0 && server->arg(0).isEmpty()) return server->argName(0); return server->arg(0); }
static bool writable() { if (web.options().readOnly) { server->send(403, "text/plain", "read-only"); return false; } return true; }
// names and message text come from uploads and from the radio: every control character is escaped, or one
// crafted name makes the whole reply invalid JSON
static String jsonEsc(const String &s) {
    String o; o.reserve(s.length() + 8);
    for (size_t i = 0; i < s.length(); i++) {
        unsigned char c = s[i];
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c == '\n') o += "\\n";
        else if (c < 0x20) { char u[8]; snprintf(u, sizeof u, "\\u%04x", c); o += u; }
        else o += (char)c;
    }
    return o;
}
static String htmlEsc(String s) { s.replace("&", "&amp;"); s.replace("<", "&lt;"); s.replace(">", "&gt;"); s.replace("\"", "&quot;"); s.replace("'", "&#39;"); return s; }
static String urlEnc(const String &s) {
    String o; char h[4];
    for (size_t i = 0; i < s.length(); i++) { unsigned char c = s[i]; if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c; else { snprintf(h, sizeof h, "%%%02X", c); o += h; } }
    return o;
}
// file name from an upload (the drop box takes them from anyone): no path parts, no characters that mean
// something in HTML, script or a header
static String safeFileName(String n) {
    int s = n.lastIndexOf('/'); if (s >= 0) n = n.substring(s + 1);
    n.replace("..", "_");
    for (size_t i = 0; i < n.length(); i++) { unsigned char c = n[i]; if (c < 0x20 || c == 0x7F || strchr("\\'\"<>&`:*?|", c)) n.setCharAt(i, '_'); }
    if (n.length() > 120) n = n.substring(0, 60) + n.substring(n.length() - 60);
    if (n.isEmpty()) n = "file"; return n;
}
static String fmtTime(uint32_t t) { if (!t) return "never"; time_t tt = t; struct tm tm; localtime_r(&tt, &tm); char b[24]; strftime(b, sizeof b, "%Y-%m-%d %H:%M", &tm); return b; }
static const char *mimeFor(const String &p) {
    String l = p; l.toLowerCase();
    if (l.endsWith(".txt") || l.endsWith(".md")) return "text/plain; charset=utf-8";
    if (l.endsWith(".html") || l.endsWith(".htm") || l.endsWith(".svg") || l.endsWith(".xhtml")) return "text/plain; charset=utf-8";   // a shared page must not run script from this device's address
    if (l.endsWith(".pdf")) return "application/pdf";
    if (l.endsWith(".epub")) return "application/epub+zip";
    if (l.endsWith(".jpg") || l.endsWith(".jpeg")) return "image/jpeg";
    if (l.endsWith(".png")) return "image/png";
    if (l.endsWith(".json")) return "application/json";
    return "application/octet-stream";
}
static uint32_t nowEpoch() { time_t n = time(nullptr); return n > 1600000000 ? (uint32_t)n : 0; }

// ---- options ----
void WebService::loadOptions() {
    Preferences p; if (!p.begin("adrn", true)) return;
    opt_.name = p.isKey("web_name") ? p.getString("web_name", "adrn") : String("adrn"); if (opt_.name.isEmpty()) opt_.name = "adrn";
    opt_.shareBooks = p.getBool("web_books", true); opt_.shareNotes = p.getBool("web_notes", true); opt_.sharePictures = p.getBool("web_pics", true); opt_.shareAll = p.getBool("web_all", false);
    opt_.readOnly = p.getBool("web_ro", false); opt_.allowOta = p.getBool("web_ota", true); opt_.autoStart = p.getBool("web_auto", false);
    opt_.port = p.getUShort("web_port", 80); if (!opt_.port) opt_.port = 80;
    opt_.scope = p.getUChar("web_scope", 0); opt_.idleOffMin = p.getUShort("web_idle", 0);
    opt_.uploadDir = p.isKey("web_updir") ? p.getString("web_updir", "/books") : String("/books"); if (!opt_.uploadDir.startsWith("/")) opt_.uploadDir = "/books";
    opt_.uploadCapMB = p.getUShort("web_upcap", 0); opt_.dropBox = p.getBool("web_drop", false);
    p.end();
}
void WebService::setOptions(const Options &o) {
    bool restart = running_ && (o.name != opt_.name || o.port != opt_.port);
    opt_ = o;
    Preferences p; if (p.begin("adrn", false)) {
        p.putString("web_name", o.name); p.putBool("web_books", o.shareBooks); p.putBool("web_notes", o.shareNotes); p.putBool("web_pics", o.sharePictures); p.putBool("web_all", o.shareAll);
        p.putBool("web_ro", o.readOnly); p.putBool("web_ota", o.allowOta); p.putBool("web_auto", o.autoStart);
        p.putUShort("web_port", o.port); p.putUChar("web_scope", o.scope); p.putUShort("web_idle", o.idleOffMin);
        p.putString("web_updir", o.uploadDir); p.putUShort("web_upcap", o.uploadCapMB); p.putBool("web_drop", o.dropBox); p.end();
    }
    WiFi.setHostname(opt_.name.c_str());
    if (restart) { stop(); start(); }
}
bool WebService::pathAllowed(const String &p) const {
    if (opt_.shareAll) return true;
    if (p == "/") return true;
    if (opt_.shareBooks && (p == "/books" || p.startsWith("/books/"))) return true;
    if (opt_.shareNotes && (p == "/notes" || p.startsWith("/notes/"))) return true;
    if (opt_.sharePictures && (p == "/pictures" || p.startsWith("/pictures/"))) return true;
    return false;
}
void WebService::tick() {
    if (display.held() && millis() - uploadLastAt > 3000) display.hold(false);   // client vanished mid-upload
    static bool wasUp = false; bool up = wifi.connected();
    if (up && !wasUp && opt_.autoStart && !running_) start();
    wasUp = up;
    if (running_ && opt_.idleOffMin && millis() - lastActivity_ > (uint32_t)opt_.idleOffMin * 60000UL) { Log.println("[web] idle, stopping"); stop(); }
    static uint32_t lastPurge = 0; if (millis() - lastPurge > 60000) { lastPurge = millis(); purgeExpiredShares(); }
}

// ---- share links ----
void WebService::loadShares() {
    shares_.clear();
    File f = SD.open(SHARES_FILE); if (!f) return;
    while (f.available()) {
        String line = f.readStringUntil('\n'); line.trim(); if (line.isEmpty()) continue;
        int a = line.indexOf('\t'), b = line.lastIndexOf('\t'); if (a < 0 || b <= a) continue;
        ShareLink s; s.token = line.substring(0, a); s.path = line.substring(a + 1, b); s.expires = line.substring(b + 1).toInt();
        shares_.push_back(s);
    }
    f.close();
}
void WebService::saveShares() {
    if (!SD.exists("/adrn")) SD.mkdir("/adrn");
    File f = SD.open(SHARES_FILE, FILE_WRITE); if (!f) return;
    for (auto &s : shares_) f.printf("%s\t%s\t%lu\n", s.token.c_str(), s.path.c_str(), (unsigned long)s.expires);
    f.close();
}
String WebService::addShare(const String &path, uint32_t hours) {
    ShareLink s; const char *a = "abcdefghijkmnopqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    for (int i = 0; i < 14; i++) s.token += a[esp_random() % 57];
    s.path = path; s.expires = hours ? nowEpoch() + hours * 3600UL : 0;
    if (hours && !s.expires) s.expires = 1;          // clock not set: expires as soon as the clock syncs (safe default)
    shares_.push_back(s); saveShares();
    Log.printf("[web] share %s -> %s\n", s.token.c_str(), path.c_str());
    return s.token;
}
void WebService::removeShare(const String &token) {
    for (size_t i = 0; i < shares_.size(); i++) if (shares_[i].token == token) { shares_.erase(shares_.begin() + i); saveShares(); return; }
}
void WebService::purgeExpiredShares() {
    uint32_t now = nowEpoch(); if (!now) return; bool ch = false;
    for (size_t i = 0; i < shares_.size();) { if (shares_[i].expires && shares_[i].expires < now) { shares_.erase(shares_.begin() + i); ch = true; } else i++; }
    if (ch) saveShares();
}
String WebService::shareUrl(const String &token) const { return url() + "s/" + token; }

// ---- text share ----
String WebService::sharedText() const { File f = SD.open(TEXT_FILE); if (!f) return String(); String s; while (f.available()) { char b[256]; int n = f.readBytes(b, sizeof b - 1); b[n] = 0; s += b; if (s.length() > 16000) break; } f.close(); return s; }
void WebService::setSharedText(const String &t) { if (!SD.exists("/adrn")) SD.mkdir("/adrn"); File f = SD.open(TEXT_FILE, FILE_WRITE); if (f) { f.print(t); f.close(); } }

// ---- access log ----
void WebService::logAccess(const char *ip, const String &what, uint16_t code) {
    AccessEntry e; e.t = nowEpoch() ? nowEpoch() : millis() / 1000; strncpy(e.ip, ip, 15); e.ip[15] = 0; strncpy(e.what, what.c_str(), 47); e.what[47] = 0; e.code = code;
    if (access_.size() >= 60) access_.erase(access_.begin());
    access_.push_back(e);
}

// ---- settings backup ----
static const char *BACKUP_STR[] = { "web_name", "web_updir", "ble_kb", "ble_kbname", "ap_pass", "id_name", "id_title", "id_org", "id_phone", "id_email", "id_note", "id_photo", "sign", "tz", "upd_url" };
static const char *BACKUP_BOOL[] = { "web_books", "web_notes", "web_pics", "web_all", "web_ro", "web_ota", "web_auto", "web_drop", "cal_ok", "wifi_auto", "landscape", "wake_touch" };
static const char *BACKUP_INT[] = { "cal_t", "cal_b", "cal_l", "cal_r" };
static const char *BACKUP_U16[] = { "web_port", "web_idle", "web_upcap", "idle_sleep" };
static const char *BACKUP_U8[] = { "web_scope", "light" };
static String escLine(String s) { s.replace("\\", "\\\\"); s.replace("\n", "\\n"); s.replace("\t", "\\t"); return s; }
static String unescLine(const String &s) { String o; for (size_t i = 0; i < s.length(); i++) { if (s[i] == '\\' && i + 1 < s.length()) { char c = s[++i]; o += c == 'n' ? '\n' : c == 't' ? '\t' : c; } else o += s[i]; } return o; }
String WebService::exportSettings() const {
    Preferences p; if (!p.begin("adrn", true)) return String();
    String out = "adrn-settings v1\n";
    for (auto k : BACKUP_STR) if (p.isKey(k)) out += String("S\t") + k + "\t" + escLine(p.getString(k)) + "\n";
    for (auto k : BACKUP_BOOL) if (p.isKey(k)) out += String("B\t") + k + "\t" + (p.getBool(k) ? "1" : "0") + "\n";
    for (auto k : BACKUP_INT) if (p.isKey(k)) out += String("I\t") + k + "\t" + String(p.getInt(k)) + "\n";
    for (auto k : BACKUP_U16) if (p.isKey(k)) out += String("W\t") + k + "\t" + String(p.getUShort(k)) + "\n";
    for (auto k : BACKUP_U8) if (p.isKey(k)) out += String("C\t") + k + "\t" + String(p.getUChar(k)) + "\n";
    if (p.isKey("wifi_known")) { size_t n = p.getBytesLength("wifi_known"); if (n && n < 4096) { char *b = (char *)malloc(n + 1); p.getBytes("wifi_known", b, n); b[n] = 0; out += "K\twifi_known\t" + escLine(String(b)) + "\n"; free(b); } }
    p.end(); return out;
}
bool WebService::importSettings(const String &text) {
    if (!text.startsWith("adrn-settings v1\n")) return false;
    Preferences p; if (!p.begin("adrn", false)) return false;
    int pos = text.indexOf('\n') + 1; int n = 0;
    while (pos < (int)text.length()) {
        int e = text.indexOf('\n', pos); if (e < 0) e = text.length();
        String line = text.substring(pos, e); pos = e + 1;
        int a = line.indexOf('\t'), b = line.indexOf('\t', a + 1); if (a != 1 || b < 0) continue;
        String key = line.substring(2, b), val = unescLine(line.substring(b + 1)); char t = line[0];
        if (key.length() > 15) continue;
        // only what a backup holds: a restore must not be a way to set the web password or any other key
        auto in = [&](const char *const *list, size_t n) { for (size_t i = 0; i < n; i++) if (key == list[i]) return true; return false; };
        #define LIST(a) a, sizeof a / sizeof a[0]
        bool known = t == 'S' ? in(LIST(BACKUP_STR)) : t == 'B' ? in(LIST(BACKUP_BOOL)) : t == 'I' ? in(LIST(BACKUP_INT)) : t == 'W' ? in(LIST(BACKUP_U16)) : t == 'C' ? in(LIST(BACKUP_U8)) : (t == 'K' && key == "wifi_known");
        #undef LIST
        if (!known) { Log.printf("[web] restore: key %s skipped\n", key.c_str()); continue; }
        if (t == 'S' && key == "upd_url" && val.length() && !val.startsWith("https://")) continue;
        if (t == 'S') p.putString(key.c_str(), val); else if (t == 'B') p.putBool(key.c_str(), val == "1"); else if (t == 'I') p.putInt(key.c_str(), val.toInt());
        else if (t == 'W') p.putUShort(key.c_str(), val.toInt()); else if (t == 'C') p.putUChar(key.c_str(), val.toInt());
        else if (t == 'K' && key == "wifi_known") p.putBytes("wifi_known", val.c_str(), val.length()); else continue;
        n++;
    }
    p.end(); Log.printf("[web] imported %d settings\n", n); return n > 0;
}

// ---- screenshot: 4-bit greyscale PNG with stored (uncompressed) deflate blocks, streamed ----
struct PngOut { WiFiClient *c; uint32_t crc; uint32_t a, b; };
static void pngRaw(PngOut &o, const uint8_t *d, size_t n) { o.c->write(d, n); }
static void pngChunkData(PngOut &o, const uint8_t *d, size_t n) { o.crc = esp_rom_crc32_le(o.crc, d, n); o.c->write(d, n); }
static void be32(uint8_t *b, uint32_t v) { b[0] = v >> 24; b[1] = v >> 16; b[2] = v >> 8; b[3] = v; }
static void sendScreenPng() {
    const int W = display.width(), H = display.height();            // rotated (portrait) size
    const int nW = epd_width(), nH = epd_height();                   // native
    const uint8_t *fb = display.framebuffer();
    const int rowBytes = 1 + (W + 1) / 2;
    const uint32_t raw = (uint32_t)rowBytes * H;
    const uint32_t nblocks = (raw + 65534) / 65535;
    const uint32_t zlen = 2 + nblocks * 5 + raw + 4;
    const uint32_t total = 8 + 25 + (12 + zlen) + 12;
    uint8_t *row = (uint8_t *)malloc(rowBytes);
    if (!row) { server->send(503, "text/plain", "out of memory"); return; }   // before the image header goes out
    server->setContentLength(total); server->send(200, "image/png", "");
    WiFiClient cl = server->client(); PngOut o{ &cl, 0, 1, 0 };
    static const uint8_t SIG[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 }; pngRaw(o, SIG, 8);
    uint8_t h[25]; be32(h, 13); memcpy(h + 4, "IHDR", 4); be32(h + 8, W); be32(h + 12, H); h[16] = 4; h[17] = 0; h[18] = 0; h[19] = 0; h[20] = 0;
    be32(h + 21, esp_rom_crc32_le(0, h + 4, 17)); pngRaw(o, h, 25);
    uint8_t ih[8]; be32(ih, zlen); memcpy(ih + 4, "IDAT", 4); pngRaw(o, ih, 8);
    o.crc = esp_rom_crc32_le(0, (const uint8_t *)"IDAT", 4);
    uint8_t zh[2] = { 0x78, 0x01 }; pngChunkData(o, zh, 2);
    uint32_t left = raw, blockLeft = 0;
    for (int ry = 0; ry < H; ry++) {
        row[0] = 0;
        for (int rx = 0; rx < W; rx++) {
            int nx = ry, ny = nH - 1 - rx;                           // INVERTED_PORTRAIT mapping
            if (display.landscape()) { nx = rx; ny = ry; }          // landscape: rotated == native
            uint8_t px = fb[(size_t)ny * (nW / 2) + nx / 2]; px = (nx & 1) ? (px >> 4) : (px & 0xF);
            if (rx & 1) row[1 + rx / 2] |= px; else row[1 + rx / 2] = px << 4;
        }
        size_t off = 0;
        while (off < (size_t)rowBytes) {
            if (!blockLeft) {
                blockLeft = left > 65535 ? 65535 : left; left -= blockLeft;
                uint8_t bh[5] = { (uint8_t)(left == 0 ? 1 : 0), (uint8_t)blockLeft, (uint8_t)(blockLeft >> 8), (uint8_t)~blockLeft, (uint8_t)(~blockLeft >> 8) };
                pngChunkData(o, bh, 5);
            }
            size_t n = rowBytes - off; if (n > blockLeft) n = blockLeft;
            for (size_t i = 0; i < n; i++) { o.a = (o.a + row[off + i]) % 65521; o.b = (o.b + o.a) % 65521; }
            pngChunkData(o, row + off, n); off += n; blockLeft -= n;
        }
        if ((ry & 63) == 63) yield();
    }
    free(row);
    uint8_t ad[4]; be32(ad, (o.b << 16) | o.a); pngChunkData(o, ad, 4);
    uint8_t cr[4]; be32(cr, o.crc); pngRaw(o, cr, 4);
    static const uint8_t END[12] = { 0, 0, 0, 0, 'I', 'E', 'N', 'D', 0xAE, 0x42, 0x60, 0x82 }; pngRaw(o, END, 12);
}

// ---- lifecycle ----
void WebService::begin() {
    loadOptions(); loadShares();
    Preferences p; if (p.begin("adrn", false)) {
        pass_ = p.getString("web_pass", "");
        if (pass_.length() < 8) { const char *a = "abcdefghjkmnpqrstuvwxyz23456789"; pass_ = ""; for (int i = 0; i < 10; i++) pass_ += a[esp_random() % 31]; p.putString("web_pass", pass_); }
        p.end();
    }
}
void WebService::setPassword(const String &np) { if (np.length() < 8) return; pass_ = np; Preferences p; if (p.begin("adrn", false)) { p.putString("web_pass", pass_); p.end(); } }
String WebService::url() const {
    String ip = wifi.connected() ? wifi.ip() : wifi.apActive() ? WiFi.softAPIP().toString() : String();
    if (ip.isEmpty()) return String();
    return "http://" + ip + (opt_.port == 80 ? "" : ":" + String(opt_.port)) + "/";
}

static void handleShareLink() {
    // /s/<token>[/sub/path]
    String u = server->urlDecode(server->uri()); String rest = u.substring(3); int sl = rest.indexOf('/');
    String token = sl < 0 ? rest : rest.substring(0, sl); String sub = sl < 0 ? "" : rest.substring(sl);
    while (sub.endsWith("/")) sub.remove(sub.length() - 1);   // "/s/token/" is the shared folder itself
    const ShareLink *link = nullptr; for (auto &s : web.shares()) if (s.token == token) link = &s;
    uint32_t now = nowEpoch();
    if (!link || (link->expires && now && link->expires < now) || sub.indexOf("..") >= 0 || sub.indexOf('\\') >= 0) { server->send(404, "text/plain", "link not found or expired"); web.logAccess(clientIp().c_str(), u, 404); return; }
    web.touchActivity(); web.logAccess(clientIp().c_str(), u, 200);
    String path = link->path + sub; while (path.length() > 1 && path.endsWith("/")) path.remove(path.length() - 1);
    File f = SD.open(path); if (!f) { Log.printf("[web] share path not found: \"%s\" uri \"%s\"\n", path.c_str(), u.c_str()); server->send(404, "text/plain", "not found"); return; }
    if (f.isDirectory()) {
        String base = "/s/" + token + sub; if (base.endsWith("/")) base.remove(base.length() - 1);
        String html = "<!doctype html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'><title>Shared folder</title><style>body{font-family:system-ui,sans-serif;max-width:700px;margin:30px auto;padding:0 12px}li{padding:6px 0;border-bottom:1px solid #eee;list-style:none}a{color:#06c;text-decoration:none}</style></head><body><h2>" + htmlEsc(path.substring(path.lastIndexOf('/') + 1)) + "</h2>";
        String baseHref; { int st = 0; while (st < (int)base.length()) { int e = base.indexOf('/', st); if (e < 0) e = base.length(); baseHref += urlEnc(base.substring(st, e)); if (e < (int)base.length()) baseHref += '/'; st = e + 1; } }
        if (!sub.isEmpty()) html += "<p><a href='" + baseHref.substring(0, baseHref.lastIndexOf('/')) + "'>&#8593; up</a></p>";
        html += "<ul>";
        for (File e = f.openNextFile(); e; e = f.openNextFile()) {
            String n = e.name(); int s2 = n.lastIndexOf('/'); if (s2 >= 0) n = n.substring(s2 + 1);
            if (n == "System Volume Information") continue;
            html += "<li><a href='" + baseHref + "/" + urlEnc(n) + "'>" + (e.isDirectory() ? "&#128193; " : "") + htmlEsc(n) + "</a>" + (e.isDirectory() ? "" : "  <small>" + String(e.size() / 1024) + " KB</small>") + "</li>";
            e.close();
        }
        html += "</ul><p><small>Shared from ADRN by Pentapod" + String(link->expires ? ", link expires " + fmtTime(link->expires) : "") + "</small></p></body></html>";
        f.close(); server->sendHeader("X-Content-Type-Options", "nosniff"); server->send(200, "text/html", html); return;
    }
    server->sendHeader("X-Content-Type-Options", "nosniff");
    server->sendHeader("Content-Disposition", "inline; filename=\"" + safeFileName(path.substring(path.lastIndexOf('/') + 1)) + "\"");
    server->streamFile(f, mimeFor(path)); f.close();
}

static uint8_t *uploadBuf = nullptr;            // 32 KB PSRAM staging buffer: fewer, larger card writes
static size_t uploadBufLen = 0;
static const size_t UPLOAD_BUF = 32768;
static uint32_t uploadFlushed = 0;              // bytes known to be on the card (file is synced after each flush)

// Write the staged bytes; on a card error reopen for append and try once more.
static bool uploadFlush() {
    if (!uploadBufLen) return true;
    if (!uploadFile) return false;
    bool ok = uploadFile.write(uploadBuf, uploadBufLen) == uploadBufLen && (uploadFile.flush(), true);
    if (!ok) {
        String n = uploadFile.path(); uploadFile.close(); delay(50);
        uploadFile = SD.open(n, FILE_APPEND);
        uint32_t sz = uploadFile ? (uint32_t)uploadFile.size() : 0;
        if (uploadFile && sz == uploadFlushed) { ok = uploadFile.write(uploadBuf, uploadBufLen) == uploadBufLen; uploadFile.flush(); }
        Log.printf("[web] write retry at %u bytes (file %u): %s\n", (unsigned)uploadFlushed, (unsigned)sz, ok ? "ok" : "failed");
    }
    if (ok) uploadFlushed += uploadBufLen;
    uploadBufLen = 0;
    return ok;
}
static void uploadDrop(const char *why) {
    if (uploadFile) { String n = uploadFile.path(); uploadFile.close(); SD.remove(n); }
    uploadBufLen = 0; uploadFailed = true; reqFailed = true; Log.printf("[web] %s, upload dropped\n", why);
}

// defaultCapMB applies when no size cap is set (the drop box takes files from anyone: never unlimited)
static void uploadChunk(const String &dir, bool allowed, uint16_t defaultCapMB = 0) {
    if (!server->inUpload()) return;
    HTTPUpload &u = server->upload();
    if (u.status == UPLOAD_FILE_START) {
        uploadBytes = 0; uploadFlushed = 0; uploadBufLen = 0; uploadOver = false; uploadFailed = false; uploadRejected = !allowed;
        reqAnyFile = true; if (!allowed) { reqRejected = true; return; }
        if (!uploadBuf) uploadBuf = (uint8_t *)ps_malloc(UPLOAD_BUF);
        if (!uploadBuf) { uploadDrop("no memory for the upload buffer"); return; }
        display.hold(true); uploadLastAt = millis();
        if (!SD.exists(dir)) SD.mkdir(dir);
        uploadFile = SD.open((dir == "/" ? "" : dir) + "/" + safeFileName(u.filename), FILE_WRITE);
        if (!uploadFile) uploadDrop("could not create file");
    } else if (u.status == UPLOAD_FILE_WRITE) {
        if (!uploadFile || uploadFailed) return;
        uploadBytes += u.currentSize; uploadLastAt = millis();
        uint32_t cap = (uint32_t)(web.options().uploadCapMB ? web.options().uploadCapMB : defaultCapMB) * 1024UL * 1024UL;
        if (cap && uploadBytes > cap) { if (!uploadOver) { uploadOver = true; reqOver = true; String n = uploadFile.path(); uploadFile.close(); SD.remove(n); Log.println("[web] upload over cap, dropped"); } return; }
        size_t off = 0;
        while (off < u.currentSize) {
            size_t n = min(UPLOAD_BUF - uploadBufLen, (size_t)u.currentSize - off);
            memcpy(uploadBuf + uploadBufLen, u.buf + off, n); uploadBufLen += n; off += n;
            if (uploadBufLen == UPLOAD_BUF && !uploadFlush()) { uploadDrop("write failed"); return; }
        }
    } else if (u.status == UPLOAD_FILE_END) {
        if (uploadFile && !uploadFailed) { if (!uploadFlush()) uploadDrop("write failed"); else { uploadFile.close(); Log.printf("[web] upload done %u bytes\n", (unsigned)uploadBytes); } }
        display.hold(false);
    } else if (u.status == UPLOAD_FILE_ABORTED) {
        if (uploadFile) { String n = uploadFile.path(); uploadFile.close(); SD.remove(n); }
        uploadBufLen = 0; uploadOver = true; display.hold(false); Log.println("[web] upload aborted, partial file removed");
    }
}

void WebService::start() {
    if (running_) return;
    if (WiFi.getMode() == WIFI_MODE_NULL) WiFi.mode(WIFI_STA);   // sockets need the network stack, even before a link exists
    if (!server) server = new AdrnServer(opt_.port);
    { static const char *keep[] = { "Origin" }; server->collectHeaders(keep, 1); }
    server->on("/", HTTP_GET, []() { if (!auth()) return; server->sendHeader("X-Frame-Options", "DENY"); server->sendHeader("X-Content-Type-Options", "nosniff"); server->send_P(200, "text/html", PAGE); });
    server->on("/api/status", HTTP_GET, []() {
        if (!auth()) return;
        BatteryInfo b = power.last(); GpsFix f = gps.fix();
        time_t now = time(nullptr); struct tm t; localtime_r(&now, &t); char ts[32]; strftime(ts, sizeof ts, "%Y-%m-%d %H:%M", &t);
        uint32_t up = millis() / 1000;
        String s = "{";
        s += "\"device\":\"" + jsonEsc(web.options().name) + " (ADRN on T5 E-Paper S3 Pro)" + (web.options().readOnly ? ", read-only" : "") + "\",";
        s += "\"time\":\"" + String(ts) + "\",";
        s += "\"battery\":\"" + String(b.soc) + "%  " + String(b.mv) + " mV  " + String(b.ma) + " mA  " + (b.chargeDone ? "full" : b.charging ? "charging" : "discharging") + (b.usb ? "  USB " + String(b.vbusMv) + " mV" : "") + "\",";
        s += "\"temperature\":\"battery " + String(b.tempC, 1) + " C, panel " + String(display.temperature(), 1) + " C\",";
        s += "\"wifi\":\"" + jsonEsc(wifi.ssid()) + "  " + String(wifi.rssi()) + " dBm  " + wifi.ip() + (wifi.apActive() ? "  hotspot " + wifi.apSsid() : "") + "\",";
        s += "\"sd\":\"" + String((unsigned long)storage.usedMB()) + " / " + String((unsigned long)storage.totalMB()) + " MB used\",";
        s += "\"lora\":\"" + String(radio.params().freqMHz, 3) + " MHz, rx " + String(radio.rxCount()) + " tx " + String(radio.txCount()) + "\",";
        s += "\"gps\":\"" + String(f.valid ? String(f.lat, 5) + ", " + String(f.lng, 5) + "  alt " + String(f.altM, 0) + " m" : "no fix") + ", " + String(f.sats) + " sats\",";
        s += "\"memory\":\"heap " + String(ESP.getFreeHeap() / 1024) + " KB free, PSRAM " + String(ESP.getFreePsram() / 1024) + " KB free\",";
        s += "\"uptime\":\"" + String(up / 3600) + " h " + String((up / 60) % 60) + " min\",";
        s += "\"shares\":\"" + String(web.shares().size()) + " active link(s)\",";
        s += "\"dropbox\":\"" + String(web.options().dropBox ? "on" : "off") + "\"}";
        server->send(200, "application/json", s);
    });
    server->on("/api/list", HTTP_GET, []() {
        if (!auth()) return; String p;
        if (!safePath(server->arg("path"), p)) { server->send(400, "text/plain", "bad path"); return; }
        File d = SD.open(p); if (!d || !d.isDirectory()) { server->send(404, "text/plain", "not a directory"); return; }
        String s = "["; bool first = true;
        for (File f = d.openNextFile(); f; f = d.openNextFile()) {
            String n = f.name(); int slash = n.lastIndexOf('/'); if (slash >= 0) n = n.substring(slash + 1);
            if (n == "System Volume Information") continue;
            if (p == "/" && !web.pathAllowed("/" + n)) continue;
            if (!first) s += ","; first = false;
            s += "{\"name\":\"" + jsonEsc(n) + "\",\"dir\":" + (f.isDirectory() ? "true" : "false") + ",\"size\":" + String((unsigned long)f.size()) + "}";
            f.close();
        }
        s += "]"; server->send(200, "application/json", s);
    });
    server->on("/api/download", HTTP_GET, []() {
        if (!auth()) return; String p;
        if (!safePath(server->arg("path"), p)) { server->send(400, "text/plain", "bad path"); return; }
        File f = SD.open(p); if (!f || f.isDirectory()) { server->send(404, "text/plain", "not found"); return; }
        server->sendHeader("Content-Disposition", "attachment"); server->streamFile(f, "application/octet-stream"); f.close();
    });
    server->on("/api/mkdir", HTTP_POST, []() { if (!auth() || !writable()) return; String p; if (!safePath(server->arg("path"), p)) { server->send(400, "text/plain", "bad path"); return; } server->send(SD.mkdir(p) ? 200 : 500, "text/plain", "ok"); });
    server->on("/api/delete", HTTP_POST, []() {
        if (!auth() || !writable()) return; String p; if (!safePath(server->arg("path"), p) || p == "/") { server->send(400, "text/plain", "bad path"); return; }
        File f = SD.open(p); bool dir = f && f.isDirectory(); if (f) f.close();
        server->send((dir ? SD.rmdir(p) : SD.remove(p)) ? 200 : 500, "text/plain", "ok");
    });
    onUpload("/api/upload", []() {
        bool any = reqAnyFile, over = reqOver, failed = reqFailed, rejected = reqRejected; reqReset();
        if (!auth() || !writable()) return;
        if (!any) { server->send(400, "text/plain", "multipart upload expected"); return; }
        if (rejected) { server->send(400, "text/plain", "folder not shared"); return; }
        if (failed) { server->send(500, "text/plain", "could not write to the memory card"); return; }
        server->send(over ? 413 : 200, "text/plain", over ? "file larger than the upload cap" : "ok");
    }, []() {
        bool ok = authQuiet() && !web.options().readOnly; String dir;
        if (ok && !safePath(server->arg("path"), dir)) ok = false;
        if (ok && dir == "/" && !web.options().shareAll) ok = false;   // the top level is only a list of the shared folders: a file put there could not be seen or removed again
        uploadChunk(dir, ok);
    });
    // share links
    server->on("/api/shares", HTTP_GET, []() {
        if (!auth()) return; String s = "["; bool first = true;
        for (auto &l : web.shares()) { if (!first) s += ","; first = false; s += "{\"token\":\"" + l.token + "\",\"path\":\"" + jsonEsc(l.path) + "\",\"expires\":\"" + fmtTime(l.expires) + "\"}"; }
        server->send(200, "application/json", s + "]");
    });
    server->on("/api/share", HTTP_POST, []() {
        if (!auth()) return; String p; if (!safePath(server->arg("path"), p) || p == "/") { server->send(400, "text/plain", "bad path"); return; }
        if (!SD.exists(p)) { server->send(404, "text/plain", "not found"); return; }
        server->send(200, "text/plain", web.shareUrl(web.addShare(p, server->arg("hours").toInt())));
    });
    server->on("/api/unshare", HTTP_POST, []() { if (!auth()) return; web.removeShare(server->arg("token")); server->send(200, "text/plain", "ok"); });
    // text share
    server->on("/api/text", HTTP_GET, []() { if (!auth()) return; server->send(200, "text/plain; charset=utf-8", web.sharedText()); });
    server->on("/api/text", HTTP_POST, []() { if (!auth()) return; String body = bodyText(); if (body.length() > 16000) { server->send(413, "text/plain", "too long"); return; } web.setSharedText(body); web.textDirty_ = true; server->send(200, "text/plain", "ok"); });
    // mesh
    server->on("/api/mesh", HTTP_GET, []() {
        if (!auth()) return;
        String s = "{\"proto\":\"" + String(meshProtoName()) + "\",\"status\":\"" + jsonEsc(meshStatusLine()) + "\",\"threads\":[";
        bool first = true;
        for (auto &t : meshThreads()) { if (!first) s += ","; first = false; s += "{\"key\":\"" + jsonEsc(t.key) + "\",\"title\":\"" + jsonEsc(t.title) + "\",\"count\":" + String(t.count) + "}"; }
        s += "],\"messages\":["; first = true;
        String th = server->arg("thread"); if (th.isEmpty()) th = meshDefaultThread();
        auto ms = meshMessages(th); size_t start = ms.size() > 100 ? ms.size() - 100 : 0;
        for (size_t i = start; i < ms.size(); i++) { auto &m = ms[i]; if (!first) s += ","; first = false; char tm[24] = "--:--"; if (m.when > 1600000000) { struct tm t; localtime_r(&m.when, &t); strftime(tm, sizeof tm, "%d/%m %H:%M", &t); }
            s += "{\"time\":\"" + String(tm) + "\",\"from\":\"" + jsonEsc(m.sender) + "\",\"text\":\"" + jsonEsc(m.text) + "\",\"out\":" + (m.outgoing ? "true" : "false") + ",\"acked\":" + (m.acked ? "true" : "false") + "}"; }
        s += "],\"thread\":\"" + jsonEsc(th) + "\",\"nodes\":["; first = true;
        for (auto &n : meshNodes()) { if (!first) s += ","; first = false; long d = time(nullptr) - n.lastHeard; char heard[24]; if (n.lastHeard < 1600000000) strcpy(heard, "unknown"); else if (d < 3600) snprintf(heard, sizeof heard, "%ld min ago", d / 60); else if (d < 86400) snprintf(heard, sizeof heard, "%ld h ago", d / 3600); else snprintf(heard, sizeof heard, "%ld d ago", d / 86400);
            s += "{\"key\":\"" + jsonEsc(n.key) + "\",\"name\":\"" + jsonEsc(n.name) + "\",\"id\":\"" + jsonEsc(n.sub) + "\",\"heard\":\"" + heard + "\",\"detail\":\"" + jsonEsc(n.detail) + "\"}"; }
        server->send(200, "application/json", s + "]}");
    });
    server->on("/api/mesh/send", HTTP_POST, []() { if (!auth()) return; String body = bodyText(); body.trim(); if (body.isEmpty() || body.length() > 160) { server->send(400, "text/plain", "1 to 160 characters"); return; } String th = server->arg("thread"); if (th.isEmpty()) th = meshDefaultThread(); bool ok = meshSend(body, th); server->send(ok ? 200 : 503, "text/plain", ok ? "ok" : "radio not ready, mesh disabled or unknown contact"); });
    // screenshot, logs, password, settings
    server->on("/api/screen.png", HTTP_GET, []() { if (!auth()) return; sendScreenPng(); });
    server->on("/api/log", HTTP_GET, []() { if (!auth()) return; server->send(200, "text/plain; charset=utf-8", Log.tail(12000)); });
    server->on("/api/accesslog", HTTP_GET, []() {
        if (!auth()) return; String s = "["; bool first = true;
        for (auto &e : web.accessLog()) { if (!first) s += ","; first = false; s += "{\"t\":\"" + (e.t > 1600000000 ? fmtTime(e.t) : "+" + String(e.t) + "s") + "\",\"ip\":\"" + String(e.ip) + "\",\"code\":" + String(e.code) + ",\"what\":\"" + jsonEsc(String(e.what)) + "\"}"; }
        server->send(200, "application/json", s + "]");
    });
    server->on("/api/password", HTTP_POST, []() { if (!auth()) return; String np = bodyText(); np.trim(); if (np.length() < 8 || np.length() > 64) { server->send(400, "text/plain", "8 to 64 characters"); return; } web.setPassword(np); Log.println("[web] password changed from the web UI"); server->send(200, "text/plain", "changed"); });
    server->on("/api/settings", HTTP_GET, []() { if (!auth()) return; server->sendHeader("Content-Disposition", "attachment; filename=\"adrn-settings.txt\""); server->send(200, "text/plain; charset=utf-8", web.exportSettings()); });
    server->on("/api/settings", HTTP_POST, []() { if (!auth()) return; bool ok = web.importSettings(bodyText()); server->send(ok ? 200 : 400, "text/plain", ok ? "Restored. Restarting..." : "not a settings file"); if (ok) { delay(500); ESP.restart(); } });
    onUpload("/api/ota", []() {
        if (!auth()) return;
        if (!web.options().allowOta) { server->send(403, "text/plain", "firmware update disabled on device"); return; }
        server->send(200, "text/plain", otaOk ? "Flashed. Rebooting." : String("Failed: ") + Update.errorString());
        if (otaOk) { delay(500); ESP.restart(); }
    }, []() {
        if (!server->inUpload()) return;
        if (!authQuiet() || !web.options().allowOta) return;
        HTTPUpload &u = server->upload();
        if (u.status == UPLOAD_FILE_START) { otaOk = false; Log.printf("[ota] start %s\n", u.filename.c_str()); Update.begin(UPDATE_SIZE_UNKNOWN); }
        else if (u.status == UPLOAD_FILE_WRITE) { Update.write(u.buf, u.currentSize); }
        else if (u.status == UPLOAD_FILE_END) { otaOk = Update.end(true); Log.printf("[ota] end ok=%d\n", otaOk); }
        else if (u.status == UPLOAD_FILE_ABORTED) { Update.abort(); }
    });
    // public: drop box
    server->on("/drop", HTTP_GET, []() { if (!scopeOk()) return; if (!web.options().dropBox) { server->send(404, "text/plain", "not found"); return; } web.logAccess(clientIp().c_str(), "/drop", 200); server->send_P(200, "text/html", DROP_PAGE); });
    onUpload("/drop", []() {
        bool any = reqAnyFile, over = reqOver, failed = reqFailed, rejected = reqRejected; reqReset();
        if (!scopeOk()) return; if (!web.options().dropBox) { server->send(404, "text/plain", "not found"); return; }
        int code = rejected ? 403 : failed ? 500 : over ? 413 : any ? 200 : 400;
        web.touchActivity(); web.logAccess(clientIp().c_str(), "/drop upload", code);
        server->send(code, "text/plain", code == 200 ? "ok" : code == 413 ? "file too large" : code == 500 ? "the file could not be stored" : code == 403 ? "not accepted" : "no file received");
    }, []() { uploadChunk(web.options().uploadDir + "/drop", web.options().dropBox && scopeAllowed(), 100); });
    server->onNotFound([]() {
        if (server->uri().startsWith("/s/") && server->method() == HTTP_GET) { if (scopeOk()) handleShareLink(); return; }
        server->send(404, "text/plain", "not found");
    });
    server->begin();
    MDNS.begin(opt_.name.c_str()); MDNS.addService("http", "tcp", opt_.port);
    running_ = true; lastActivity_ = millis();
    Log.printf("[web] started at %s  user %s\n", url().c_str(), USER);   // the password is on the device screen, never in the log
}
void WebService::stop() { if (!running_) return; server->stop(); MDNS.end(); running_ = false; delete server; server = nullptr; Log.println("[web] stopped"); }
void WebService::handle() { if (running_ && server) server->handleClient(); }
}
