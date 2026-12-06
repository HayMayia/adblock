/*
 * FreeFiPortal — "your own ISP in a box" on exactly ONE ESP32 board.
 *
 * WHAT THIS IS:
 *   A real WiFi network (SSID, DHCP, DNS, captive portal with sign-in page,
 *   live "NOC" dashboard) running on a single ESP32, plus optional status
 *   hardware from a typical sensor kit (I2C 1602 LCD, buzzer, RGB LED, DHT11).
 *
 * WHAT THIS IS NOT:
 *   It cannot conjure free Internet out of thin air. Nothing can — the
 *   Internet is a global network you must attach to via an "uplink"
 *   (fiber / xDSL / LTE / a link to another network). See docs/GUIDE.md.
 *
 * TWO MODES:
 *   1) STANDALONE (default): the ESP32 IS the whole network. Phones join,
 *      the captive portal pops up, they can browse your hosted pages and see
 *      each other. There is no Internet beyond this box — and that's fine,
 *      it's a complete, self-contained mini-ISP for learning and demos.
 *   2) UPLINK (put your networks in secrets.h): the ESP32 scans the air,
 *      picks the STRONGEST network YOU are authorized to use (your router,
 *      your hotspot, any network whose owner gave you the password), joins it
 *      AND runs its own network with NAPT in between. Devices on your WiFi
 *      reach the real Internet through the best available authorized uplink,
 *      with automatic fallback. Requires Arduino-ESP32 core 3.x (see
 *      docs/GUIDE.md for the esp32_nat_router alternative on core 2.x).
 *
 * WHAT IT WILL NEVER DO: guess, crack or "find" passwords of networks you
 * were not given. That is unauthorized access (hacking) — illegal under
 * India's IT Act 2000, ss. 43 & 66 — and not what this project is about.
 * Permission is the point: the owner's password given to you IS authorization.
 *
 * BOARD: any classic ESP32 DevKit (ESP32-WROOM-32 / NodeMCU-32S).
 * DEPENDENCIES: NONE — this sketch uses only the stock Arduino-ESP32 core.
 */

// ============================== USER CONFIG ==============================
#define WIFI_SSID     "JaipurFreeWiFi"   // the network YOUR "ISP" broadcasts
#define WIFI_PASS     ""                 // "" = open network (demo/portal mode).
                                        // SET A PASSWORD when sharing real internet!
#define MAX_CLIENTS   8                  // SoftAP client limit (4 default, ~10 max)
// Uplink networks: copy secrets.example.h to secrets.h and list the WiFi
// networks YOU own / have permission to use. The firmware auto-selects the
// strongest one and falls back to the next.

#define USE_LCD       1                  // 1602 LCD on I2C backpack (SDA 21, SCL 22)
#define USE_BUZZER    1                  // active buzzer on GPIO 25 ("new customer" bell)
#define USE_RGB       1                  // KY-016 RGB LED: R 32, G 33, B 27 (common cathode)
#define USE_DHT       1                  // KY-015 DHT11 on GPIO 26 ("server room temp")
// ========================================================================

#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#if USE_LCD
#include <Wire.h>
#endif

// ----------------------------- pins -------------------------------------
#define PIN_SDA    21
#define PIN_SCL    22
#define PIN_BUZZ   25
#define PIN_DHT    26
#define PIN_RGB_R  32
#define PIN_RGB_G  33
#define PIN_RGB_B  27

// ---- authorized uplink networks (optional) -------------------------------
// The auto-selector picks the strongest network YOU are allowed to use.
// It never tries to guess or crack a password — that would be illegal.
struct KnownNet { const char* ssid; const char* pass; };   // pass "" = open network

#if __has_include("secrets.h")
#include "secrets.h"     // defines KNOWN_NETS[] and KNOWN_NET_COUNT (gitignored)
#define HAVE_SECRETS 1
static const bool UPLINK_MODE = (KNOWN_NET_COUNT > 0);
#else
#define HAVE_SECRETS 0
static const bool UPLINK_MODE = false;    // no secrets.h -> standalone mode
#endif
// In uplink mode a wildcard DNS (captive portal) would hijack every domain
// name and break real Internet, so the portal is only for standalone mode.
static const bool   CAPTIVE_ON  = !UPLINK_MODE;

IPAddress apIP(192, 168, 4, 1);
WebServer  server(80);
DNSServer  dnsServer;

// ----------------------------- state ------------------------------------
uint32_t customers   = 0;      // "sign-ups" this boot (demo counter, RAM only)
int      lastClients = -1;
float    roomTempC   = NAN;
bool     uplinkUp    = false;
bool     naptOn      = false;
uint32_t lastLcdMs   = 0;
uint32_t lastDhtMs   = 0;
uint32_t lastBlinkMs = 0;
uint32_t lastRetryMs = 0;
uint32_t lastEvalMs  = 0;
bool     blinkOn     = false;

// =========================================================================
//  Tiny 16x2 LCD driver for the common PCF8574 I2C backpack (addr 0x27/0x3F)
//  Pin map: P0=RS P1=RW P2=E P3=backlight P4..P7=D4..D7  — no libraries needed.
// =========================================================================
#if USE_LCD
class MiniLcd {
 public:
  explicit MiniLcd(uint8_t addr) : _addr(addr), _bl(0x08) {}
  bool begin() {
    Wire.begin(PIN_SDA, PIN_SCL);
    Wire.beginTransmission(_addr);
    if (Wire.endTransmission() != 0) return false;
    delay(50);
    write4(0x30); delay(5);
    write4(0x30); delayMicroseconds(150);
    write4(0x30); delayMicroseconds(150);
    write4(0x20);                       // 4-bit mode
    send(0, 0x28);                      // 4-bit, 2 lines, 5x8
    send(0, 0x0C);                      // display on, cursor off
    send(0, 0x06);                      // entry mode
    clear();
    return true;
  }
  void clear() { send(0, 0x01); delay(2); }
  void setCursor(uint8_t col, uint8_t row) { send(0, 0x80 | (row ? 0x40 : 0x00) | (col & 0x0F)); }
  void print(const char* s) { while (*s) send(1, (uint8_t)*s++); }

 private:
  uint8_t _addr, _bl;
  void expander(uint8_t d) { Wire.beginTransmission(_addr); Wire.write(d | _bl); Wire.endTransmission(); }
  void pulse(uint8_t d) {
    expander(d); delayMicroseconds(1);
    expander(d | 0x04); delayMicroseconds(1);
    expander(d); delayMicroseconds(50);
  }
  void write4(uint8_t hiNibbleByte) { pulse(hiNibbleByte & 0xF0); }
  void send(uint8_t rs, uint8_t v) {
    pulse((v & 0xF0) | (rs ? 0x01 : 0x00));
    pulse(((v << 4) & 0xF0) | (rs ? 0x01 : 0x00));
  }
};
MiniLcd lcd(0x27);                      // some backpacks use 0x3F — change if Serial says "LCD not found"
#endif

// =========================================================================
//  Minimal DHT11 reader (checksum-verified) — no libraries needed.
// =========================================================================
#if USE_DHT
bool dhtRead(float &tC, float &hPct) {
  uint8_t d[5] = {0, 0, 0, 0, 0};
  pinMode(PIN_DHT, OUTPUT);
  digitalWrite(PIN_DHT, LOW);
  delay(20);                            // >18 ms start signal
  digitalWrite(PIN_DHT, HIGH);
  delayMicroseconds(30);
  pinMode(PIN_DHT, INPUT_PULLUP);
  if (pulseIn(PIN_DHT, LOW, 100) == 0) return false;    // sensor ACK: ~80 us low
  if (pulseIn(PIN_DHT, HIGH, 100) == 0) return false;   // then ~80 us high
  for (int i = 0; i < 40; i++) {
    if (pulseIn(PIN_DHT, LOW, 100) == 0) return false;  // ~50 us low before each bit
    uint32_t w = pulseIn(PIN_DHT, HIGH, 120);           // ~28 us = 0, ~70 us = 1
    if (w == 0) return false;
    d[i / 8] <<= 1;
    if (w > 45) d[i / 8] |= 1;
  }
  if (d[4] != (uint8_t)(d[0] + d[1] + d[2] + d[3])) return false;
  hPct = d[0] + d[1] * 0.1f;
  tC   = d[2] + d[3] * 0.1f;
  return true;
}
#endif

// =========================================================================
//  RGB "status beacon": green = standalone, blue = uplink online,
//  red blinking = uplink down (uplink mode only).
// =========================================================================
#if USE_RGB
void rgb(int r, int g, int b) {
  analogWrite(PIN_RGB_R, r);
  analogWrite(PIN_RGB_G, g);
  analogWrite(PIN_RGB_B, b);
}
#endif

#if USE_BUZZER
void beep(int times) {
  for (int i = 0; i < times; i++) {
    digitalWrite(PIN_BUZZ, HIGH); delay(90);
    digitalWrite(PIN_BUZZ, LOW);  delay(90);
  }
}
#endif

// =========================================================================
//  DNS: captive wildcard (standalone) or plain forwarder (uplink).
// =========================================================================
WiFiUDP dnsListen, dnsUp;
IPAddress dnsUpstream(8, 8, 8, 8);

void dnsForwarderBegin() {
  if (WiFi.status() == WL_CONNECTED && WiFi.dnsIP(0) != IPAddress(0, 0, 0, 0))
    dnsUpstream = WiFi.dnsIP(0);
  dnsUp.begin(5354);                    // local ephemeral-ish port for upstream queries
  dnsListen.begin(53);                  // answer clients at 192.168.4.1:53
  Serial.printf("[DNS] forwarding client queries to %s\n", dnsUpstream.toString().c_str());
}

void dnsForwarderLoop() {
  int n = dnsListen.parsePacket();
  if (n <= 0) return;
  static uint8_t buf[1500];
  int len = dnsListen.read(buf, n > (int)sizeof(buf) ? (int)sizeof(buf) : n);
  if (len <= 0) return;
  dnsUp.beginPacket(dnsUpstream, 53);
  dnsUp.write(buf, len);
  dnsUp.endPacket();
  uint32_t t0 = millis();
  while (millis() - t0 < 300) {
    int r = dnsUp.parsePacket();
    if (r > 0) {
      int rl = dnsUp.read(buf, r > (int)sizeof(buf) ? (int)sizeof(buf) : r);
      dnsListen.beginPacket(dnsListen.remoteIP(), dnsListen.remotePort());
      dnsListen.write(buf, rl);
      dnsListen.endPacket();
      return;
    }
    delay(1);
  }
}

// =========================================================================
//  Web pages
// =========================================================================
const char PORTAL_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>JaipurFreeWiFi — sign in</title>
<style>
  body{margin:0;font-family:system-ui,sans-serif;background:#0f172a;color:#e2e8f0}
  .wrap{max-width:720px;margin:0 auto;padding:24px}
  header{background:linear-gradient(135deg,#1e3a8a,#0ea5e9);padding:28px 24px}
  header h1{margin:0;font-size:1.7rem} header .tag{opacity:.85;font-size:.95rem}
  .badge{display:inline-block;background:#22c55e;color:#052e16;border-radius:999px;
         padding:2px 12px;font-size:.75rem;font-weight:700;margin-left:8px;vertical-align:middle}
  .card{background:#1e293b;border-radius:14px;padding:20px;margin:16px 0}
  .grid{display:grid;gap:12px;grid-template-columns:repeat(auto-fit,minmax(200px,1fr))}
  input{width:100%;box-sizing:border-box;padding:12px;border-radius:10px;border:1px solid #334155;
        background:#0f172a;color:#e2e8f0;font-size:1rem;margin:6px 0 12px}
  button{width:100%;padding:13px;border:0;border-radius:10px;background:#0ea5e9;color:#04202c;
         font-size:1.05rem;font-weight:700;cursor:pointer}
  button:hover{background:#38bdf8}
  small{color:#94a3b8;line-height:1.5;display:block;margin-top:10px}
  a{color:#38bdf8} footer{text-align:center;padding:18px;color:#64748b;font-size:.85rem}
  h2{font-size:1.05rem;margin:0 0 8px} p{margin:0;line-height:1.55;color:#cbd5e1}
</style></head>
<body>
<header><h1>JaipurFreeWiFi <span class="badge">LIVE</span></h1>
<div class="tag">A real WiFi network running on a single ESP32 — your own mini ISP.</div></header>
<div class="wrap">
  <div class="card">
    <h2>Sign in to continue</h2>
    <form method="POST" action="/join">
      <input name="name" maxlength="16" placeholder="Your name" required>
      <button>Sign in &amp; get online</button>
    </form>
    <small>No password, no email. The "sign-up" is a demo page served from the
    ESP32 itself. In standalone mode this network has no Internet on purpose —
    read <b>docs/GUIDE.md</b> to add real Internet via an uplink you already pay for.</small>
  </div>
  <div class="grid">
    <div class="card"><h2>Your own SSID</h2><p>You chose the name, the page, the rules.
    This is what a WiFi access point + DHCP + DNS actually do.</p></div>
    <div class="card"><h2>Captive portal</h2><p>Phones pop this page automatically —
    exactly like hotel / airport WiFi. That's DNS + HTTP, not magic.</p></div>
    <div class="card"><h2>NOC dashboard</h2><p>Live clients, uptime, heap and
    "server room" temperature at <a href="/dashboard">/dashboard</a>.</p></div>
  </div>
</div>
<footer>AP 192.168.4.1 · dashboard <a href="/dashboard">/dashboard</a> ·
status <a href="/api/status">/api/status</a></footer>
</body></html>)rawliteral";

const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>JaipurFreeWiFi — NOC</title>
<style>
  body{margin:0;font-family:system-ui,sans-serif;background:#0b1120;color:#e2e8f0}
  .wrap{max-width:760px;margin:0 auto;padding:22px}
  h1{font-size:1.35rem;margin:4px 0 2px} .sub{color:#7dd3fc;font-size:.9rem;margin-bottom:18px}
  .grid{display:grid;gap:12px;grid-template-columns:repeat(auto-fit,minmax(160px,1fr))}
  .tile{background:#111c33;border:1px solid #1e3a5f;border-radius:12px;padding:14px}
  .tile .k{color:#7c93b4;font-size:.75rem;text-transform:uppercase;letter-spacing:.06em}
  .tile .v{font-size:1.45rem;font-weight:700;margin-top:4px;word-break:break-all}
  .ok{color:#4ade80}.warn{color:#fbbf24}.bad{color:#f87171}
  footer{margin-top:20px;color:#5b7194;font-size:.82rem}
  a{color:#38bdf8}
</style></head>
<body><div class="wrap">
  <h1>JaipurFreeWiFi — Network Operations Center</h1>
  <div class="sub">live from the ESP32 · refreshes every 2 s</div>
  <div class="grid">
    <div class="tile"><div class="k">Mode</div><div class="v" id="s-mode">…</div></div>
    <div class="tile"><div class="k">Clients now</div><div class="v" id="s-clients">…</div></div>
    <div class="tile"><div class="k">Customers (this boot)</div><div class="v" id="s-customers">…</div></div>
    <div class="tile"><div class="k">Uptime</div><div class="v" id="s-uptime">…</div></div>
    <div class="tile"><div class="k">Our IP</div><div class="v" id="s-ip">…</div></div>
    <div class="tile"><div class="k">Free heap</div><div class="v" id="s-heap">…</div></div>
    <div class="tile"><div class="k">Uplink (WAN)</div><div class="v" id="s-uplink">…</div></div>
    <div class="tile"><div class="k">Uplink signal</div><div class="v" id="s-rssi">…</div></div>
    <div class="tile"><div class="k">Server room temp</div><div class="v" id="s-temp">…</div></div>
    <div class="tile"><div class="k">Internet for clients</div><div class="v" id="s-net">…</div></div>
  </div>
  <footer>Portal: <a href="/">/</a> · JSON: <a href="/api/status">/api/status</a> ·
  honest truth: WiFi is not Internet — see docs/GUIDE.md</footer>
</div>
<script>
function fmt(s){s=Math.floor(s);var h=Math.floor(s/3600),m=Math.floor(s%3600/60);
  return h+'h '+String(m).padStart(2,'0')+'m';}
function upd(){
  fetch('/api/status').then(r=>r.json()).then(j=>{
    document.getElementById('s-mode').textContent = j.mode;
    document.getElementById('s-clients').textContent = j.clients;
    document.getElementById('s-customers').textContent = j.customers;
    document.getElementById('s-uptime').textContent = fmt(j.uptime_s);
    document.getElementById('s-ip').textContent = j.ip;
    document.getElementById('s-heap').textContent = j.heap + ' B';
    document.getElementById('s-uplink').textContent = j.uplink_ssid || '— none —';
    document.getElementById('s-rssi').innerHTML = j.uplink_rssi ? j.uplink_rssi + ' dBm' : '—';
    document.getElementById('s-temp').innerHTML = (j.temp_c === null ? '—' : j.temp_c + ' °C');
    var n = document.getElementById('s-net');
    n.innerHTML = j.internet ? '<span class="ok">YES — via uplink</span>'
                             : '<span class="warn">no (standalone)</span>';
  }).catch(()=>{});
}
upd(); setInterval(upd, 2000);
</script></body></html>)rawliteral";

// =========================================================================
//  Helpers
// =========================================================================
String sanitizeName(String s) {
  String out;
  for (size_t i = 0; i < s.length() && out.length() < 16; i++) {
    char c = s[i];
    if (isalnum(c) || c == ' ' || c == '_' || c == '-') out += c;
  }
  out.trim();
  return out.length() ? out : "Guest";
}

void jsonStatus() {
  String j = "{";
  j += "\"mode\":\"" + String(UPLINK_MODE ? "uplink" : "standalone") + "\",";
  j += "\"internet\":" + String((UPLINK_MODE && uplinkUp && naptOn) ? "true" : "false") + ",";
  j += "\"clients\":" + String(WiFi.softAPgetStationNum()) + ",";
  j += "\"customers\":" + String(customers) + ",";
  j += "\"uptime_s\":" + String(millis() / 1000) + ",";
  j += "\"heap\":" + String(ESP.getFreeHeap()) + ",";
  j += "\"ip\":\"" + apIP.toString() + "\",";
  j += "\"uplink_ssid\":\"" + String(UPLINK_MODE && uplinkUp ? WiFi.SSID() : "") + "\",";
  j += "\"uplink_ip\":\"" + String(UPLINK_MODE && uplinkUp ? WiFi.localIP().toString() : "") + "\",";
  j += "\"uplink_rssi\":" + String(UPLINK_MODE && uplinkUp ? WiFi.RSSI() : 0) + ",";
  j += "\"temp_c\":";
  if (isnan(roomTempC)) j += "null";
  else j += String(roomTempC, 1);
  j += "}";
  server.send(200, "application/json", j);
}

void captiveRedirect() {
  server.sendHeader("Location", "http://" + apIP.toString() + "/", true);
  server.send(302, "text/plain", "");
}

// =========================================================================
//  HTTP handlers
// =========================================================================
void handleRoot() {
  if (UPLINK_MODE) { server.sendHeader("Location", "/dashboard", true); server.send(302, "text/plain", ""); return; }
  server.send(200, "text/html", PORTAL_HTML);
}

void handleJoin() {
  String name = sanitizeName(server.arg("name"));
  customers++;
  String html = F("<!DOCTYPE html><html><head><meta charset='utf-8'>"
                  "<meta name='viewport' content='width=device-width, initial-scale=1'>"
                  "<title>Welcome</title><style>body{margin:0;font-family:system-ui,sans-serif;"
                  "background:#0f172a;color:#e2e8f0;display:flex;min-height:100vh;"
                  "align-items:center;justify-content:center}.c{max-width:520px;text-align:center;"
                  "padding:32px}h1{color:#4ade80}p{line-height:1.6;color:#cbd5e1}"
                  "a{color:#38bdf8}</style></head><body><div class='c'>");
  html += "<h1>Welcome, " + name + "!</h1>";
  html += "<p>You are customer <b>#" + String(customers) + "</b> on <b>" + WIFI_SSID + "</b>.<br>";
  html += "Plan: <b>Free Unlimited 100 Mbps</b> (theoretical, local network only).</p>";
  html += "<p>Your data is served by an ESP32 with 520 KB of RAM.<br>"
          "In standalone mode there is no Internet here — that's not a bug, "
          "it's physics. Read docs/GUIDE.md for the honest explanation.</p>";
  html += "<p><a href='/dashboard'>Open the NOC dashboard &rarr;</a></p></div></body></html>";
  server.send(200, "text/html", html);
#if USE_BUZZER
  beep(2);   // the "new customer" bell
#endif
}

void handleDashboard() { server.send(200, "text/html", DASHBOARD_HTML); }

void handleNotFound() {
  if (CAPTIVE_ON) { captiveRedirect(); return; }
  server.send(404, "text/plain", "404 — try http://" + apIP.toString() + "/");
}

// =========================================================================
//  Uplink auto-selector: scan the air, rank the AUTHORIZED networks from
//  secrets.h by signal strength, connect to the best one (with fallback).
// =========================================================================
#if HAVE_SECRETS
int findBestKnownNet() {
  int n = WiFi.scanNetworks(false, true);        // blocking scan, include hidden SSIDs off
  int bestIdx = -1, bestRssi = -999;
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    int rssi = WiFi.RSSI(i);
    for (int k = 0; k < KNOWN_NET_COUNT; k++) {
      if (ssid == KNOWN_NETS[k].ssid && rssi > bestRssi) {
        bestRssi = rssi;
        bestIdx = k;
      }
    }
  }
  WiFi.scanDelete();
  return bestIdx;
}

void connectKnown(int idx) {
  Serial.printf("[UPLINK] connecting to authorized network '%s' ...\n", KNOWN_NETS[idx].ssid);
  WiFi.disconnect();
  WiFi.begin(KNOWN_NETS[idx].ssid, KNOWN_NETS[idx].pass[0] ? KNOWN_NETS[idx].pass : nullptr);
}
#endif

void enableNapt() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  WiFi.AP.enableNAPT(true);
  naptOn = true;
  Serial.println("[NAPT] enabled — AP clients can now reach the Internet via the uplink");
#else
  Serial.println("[NAPT] this Arduino core (2.x) has no NAPT API compiled in.");
  Serial.println("       For real Internet through the ESP32 either upgrade to");
  Serial.println("       Arduino-ESP32 core 3.x, or flash martin-ger/esp32_nat_router");
  Serial.println("       (prebuilt binaries, see docs/GUIDE.md 'Real Internet' section).");
#endif
}

// =========================================================================
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("=== FreeFiPortal — DIY mini ISP on 1x ESP32 ===");

#if USE_BUZZER
  pinMode(PIN_BUZZ, OUTPUT);
  digitalWrite(PIN_BUZZ, LOW);
#endif
#if USE_RGB
  pinMode(PIN_RGB_R, OUTPUT); pinMode(PIN_RGB_G, OUTPUT); pinMode(PIN_RGB_B, OUTPUT);
  rgb(UPLINK_MODE ? 160 : 0, UPLINK_MODE ? 0 : 120, UPLINK_MODE ? 0 : 40);  // red until uplink / green standalone
#endif

  // ---- WiFi ----
  WiFi.persistent(false);
#if HAVE_SECRETS
  WiFi.mode(WIFI_AP_STA);
  {
    int idx = findBestKnownNet();          // pick the strongest authorized net
    if (idx >= 0) connectKnown(idx);
    else Serial.println("[UPLINK] no authorized network in range yet — will keep scanning");
  }
#else
  WiFi.mode(WIFI_AP);
#endif
  WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));
  bool ok = (WIFI_PASS[0] != '\0')
              ? WiFi.softAP(WIFI_SSID, WIFI_PASS, 1, 0, MAX_CLIENTS)
              : WiFi.softAP(WIFI_SSID, nullptr, 1, 0, MAX_CLIENTS);
  Serial.printf("[AP] '%s' %s at %s (max %d clients)\n", WIFI_SSID,
                ok ? "started" : "FAILED", apIP.toString().c_str(), MAX_CLIENTS);

  // ---- DNS ----
  if (CAPTIVE_ON) {
    dnsServer.start(53, "*", apIP);
    Serial.println("[DNS] captive wildcard — every name resolves here (portal mode)");
  } else {
    dnsForwarderBegin();
  }

  // ---- HTTP ----
  server.on("/", HTTP_GET, handleRoot);
  server.on("/join", HTTP_POST, handleJoin);
  server.on("/dashboard", HTTP_GET, handleDashboard);
  server.on("/api/status", HTTP_GET, jsonStatus);
  // captive-portal probes used by Android / iOS / Windows / macOS / Firefox
  const char* probes[] = { "/generate_204", "/gen_204", "/hotspot-detect.html",
                           "/library/test/success.html", "/success.html", "/ncsi.txt",
                           "/connecttest.txt", "/redirect", "/fwlink", "/canonical.html",
                           "/success.txt", "/kindle-wifi/wifistub.html" };
  for (auto p : probes) server.on(p, HTTP_GET, captiveRedirect);
  server.onNotFound(handleNotFound);
  server.begin();
  Serial.println("[HTTP] server on :80 — portal / dashboard ready");

  // ---- LCD ----
#if USE_LCD
  if (lcd.begin()) {
    lcd.setCursor(0, 0); lcd.print(WIFI_SSID);
    lcd.setCursor(0, 1); lcd.print("booting...");
    Serial.println("[LCD] 1602 found");
  } else {
    Serial.println("[LCD] not found (check SDA 21 / SCL 22 / 0x27 address) — continuing headless");
  }
#endif

  Serial.println("=== ready: join the WiFi and enjoy your own ISP ===");
}

void loop() {
  if (CAPTIVE_ON) dnsServer.processNextRequest();
  else dnsForwarderLoop();
  server.handleClient();

  // ---- uplink manager: best authorized network, auto-fallback, auto-roam ----
#if HAVE_SECRETS
  {
    bool up = (WiFi.status() == WL_CONNECTED);
    if (up != uplinkUp) {
      uplinkUp = up;
      Serial.println(up ? "[UPLINK] online via '" + WiFi.SSID() + "' — WAN IP " + WiFi.localIP().toString()
                        : "[UPLINK] lost");
      if (up && !naptOn) {
        delay(2000);          // let the AP settle before enabling NAPT
        enableNapt();
      }
    }
    if (!up && millis() - lastRetryMs > 15000) {
      lastRetryMs = millis();
      int idx = findBestKnownNet();
      if (idx >= 0) connectKnown(idx);
      else Serial.println("[UPLINK] no authorized network in range (see secrets.h) — retrying in 15 s");
    }
    // if the current uplink is weak, roam to a stronger authorized network
    if (up && WiFi.RSSI() < -80 && millis() - lastEvalMs > 300000UL) {
      lastEvalMs = millis();
      int idx = findBestKnownNet();
      if (idx >= 0 && WiFi.SSID() != KNOWN_NETS[idx].ssid) {
        Serial.printf("[UPLINK] weak signal — roaming to stronger authorized net '%s'\n",
                      KNOWN_NETS[idx].ssid);
        uplinkUp = false;
        connectKnown(idx);
      }
    }
  }
#endif

  // ---- client watcher: ring the "new customer" bell when a device joins ----
  // (`customers` counts portal sign-ups only — see handleJoin())
  int c = WiFi.softAPgetStationNum();
  if (c != lastClients) {
    if (c > lastClients && lastClients >= 0) {
#if USE_BUZZER
      beep(2);
#endif
    }
    lastClients = c;
    Serial.printf("[AP] %d client(s) online\n", c);
  }

  // ---- DHT11 every 3 s ----
#if USE_DHT
  if (millis() - lastDhtMs > 3000) {
    lastDhtMs = millis();
    float t, h;
    if (dhtRead(t, h)) roomTempC = t;
  }
#endif

  // ---- LCD refresh every 2 s ----
#if USE_LCD
  if (millis() - lastLcdMs > 2000) {
    lastLcdMs = millis();
    char l0[17], l1[17];
    snprintf(l0, sizeof(l0), "%-14.14s%c ", WIFI_SSID, UPLINK_MODE ? 'U' : '*');
    unsigned long s = millis() / 1000;
    if (isnan(roomTempC))
      snprintf(l1, sizeof(l1), "C:%d Up:%lu:%02lu   ", c, s / 3600, (s % 3600) / 60);
    else
      snprintf(l1, sizeof(l1), "C:%d Up:%lu:%02lu%3dC", c, s / 3600, (s % 3600) / 60, (int)roomTempC);
    lcd.setCursor(0, 0); lcd.print(l0);
    lcd.setCursor(0, 1); lcd.print(l1);
  }
#endif

  // ---- RGB status beacon ----
#if USE_RGB
  if (UPLINK_MODE) {
    if (uplinkUp) rgb(30, 60, 160);                       // blue: online
    else if (millis() - lastBlinkMs > 700) {              // red blink: down
      lastBlinkMs = millis();
      blinkOn = !blinkOn;
      rgb(blinkOn ? 160 : 0, 0, 0);
    }
  }
#endif
}
