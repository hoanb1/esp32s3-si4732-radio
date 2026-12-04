#include "Common.h"
#include "About.h"
#include "Storage.h"
#include "Themes.h"
#include "Utils.h"
#include "Menu.h"
#include "Presets.h"
#include "MemList.h"
#include <memory>
#include "Draw.h"
#include "Layout-FT8.h"
#include "DigitalFreqs.h"
#include "SstvRx.h"
#include "WefaxRx.h"
#include "DecodeRx.h"
#include "Json.h"
#include "Ft8Tx.h"
#include "Si5351Ctl.h"
#include "PskReporter.h"
#include "Options.h"
#include "RigCtl.h"
#include "WebUI.h"
#include "WorldMap.h"
#include "AutoCal.h"
#include "PerfMon.h"
#include "Ota.h"
#include "OnlineUpdate.h"
#include "FreqUnit.h"
#include "BandScan.h"
#include "MenuScreen.h"
#include "PowerSave.h"
#include "WifiNet.h"

#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <ping/ping_sock.h>
extern "C" {
#include <lwip/tcp.h>
#include <lwip/priv/tcp_priv.h>
#include <lwip/tcpip.h>
}
#include <ESPmDNS.h>
#include <esp_sntp.h>
#include "Ft8Sync.h"
#include <esp_system.h>
#include <sys/time.h>

#define CONNECT_TIME    1500  // Delay before connecting WiFi after request
#define MAX_WIFI_SLOTS  WIFI_SLOTS

//
// Access Point (AP) mode settings
//
static const char *apSSID    = "Amberwave-Radio";
static const int   apChannel = 6;       // WiFi channel number (1..13)
static const bool  apHideMe  = false;   // TRUE: disable SSID broadcast
static const int   apClients = 4;       // Maximum simultaneous connected clients

static uint16_t ajaxInterval = 1500;

static bool itIsTimeToWiFi = false;
static uint32_t connectTime = millis();
static bool webServerStarted = false;
static bool roamScanning = false;
static void wifiTick();

static WifiAp lastScannedAPs[WIFI_SCAN_MAX];
static int lastScannedCount = 0;

// Settings
String loginUsername = "";
String loginPassword = "";

//
// Load shedding. Only ~19 KB of byte-addressable heap is left after boot (~12 KB with one page
// open, largest block ~5 KB), and a few browsers pulling the page, /map.svg and /ws at once
// drain it to a few hundred bytes; the next `new` in the AsyncTCP task then aborts, or
// lwIP/WiFi starves and the radio drops off the network.
// Moderate lows get a 503 the page retries (HTTP_MIN_BLOCK middleware); only below the floor
// here are new connections reset at accept (no request object, no TIME_WAIT).
//
#define NET_ACCEPT_MIN_FREE    6000    // free 8-bit heap needed to take a new connection
#define NET_ACCEPT_MIN_BLOCK   2048    // and largest free block (below HTTP_MIN_BLOCK)
static volatile uint32_t netRefused = 0, netBusy = 0;   // since the last [NET] line
static volatile int flashRespActive = 0;                // FlashResponse (page, map) sends running

// lwIP TCP state for the [NET] line: connections by state and the bytes they still hold in
// unsent/unacked segments (heap that only a peer's ACK or a reset gives back)
static void netTcpStats(char *out, size_t cap)
{
  unsigned act = 0, est = 0, fin = 0, tw = 0, unsent = 0, unacked = 0;
  LOCK_TCPIP_CORE();
  for (tcp_pcb *p = tcp_active_pcbs; p; p = p->next) {
    act++;
    if (p->state == ESTABLISHED) est++; else fin++;
    if (p->unsent) unsent += p->unsent->p->tot_len;
    for (tcp_seg *g = p->unacked; g; g = g->next) unacked += g->len;
  }
  for (tcp_pcb *p = tcp_tw_pcbs; p; p = p->next) tw++;
  UNLOCK_TCPIP_CORE();
  snprintf(out, cap, "tcp act %u (est %u, closing %u) tw %u, unsent %u B, unacked %u B", act, est, fin, tw, unsent, unacked);
}

static bool netHeapLow(size_t freeMin, size_t blockMin)
{
  return heap_caps_get_free_size(MALLOC_CAP_8BIT) < freeMin ||
         heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < blockMin;
}

class GuardedWebServer : public AsyncWebServer
{
  public:
    explicit GuardedWebServer(uint16_t port) : AsyncWebServer(port)
    {
      // Same as the library's accept callback, with the heap check in front
      _server.onClient([] (void *s, AsyncClient *c) {
        if (!c) return;
        c->setRxTimeout(3);
        if (netHeapLow(NET_ACCEPT_MIN_FREE, NET_ACCEPT_MIN_BLOCK) ||
            !AsyncWebServerRequest::create((AsyncWebServer *)s, c)) {   // the request owns itself
          netRefused++;
          // Reset, not close: no FIN/TIME_WAIT state left behind. The abort queues an error
          // event for this client, so it is deleted from that event, not here.
          c->onDisconnect([] (void *, AsyncClient *c) { delete c; });
          c->abort();
          return;
        }
        // The library answers an ACK timeout with a graceful close; with the peer gone that FIN is
        // never acked either, and the connection keeps its request and unsent segments in heap for
        // minutes of retransmits. Reset it instead (the error event deletes the request).
        c->onTimeout([] (void *, AsyncClient *c, uint32_t) { c->abort(); }, nullptr);
      }, this);
    }
};

//
// The public address reaches this web server through a cloudflared tunnel on a LAN host, and there
// is no login by default: a remote visitor may only watch and listen, with what is listed below
//
#define TUNNEL_HOST IPAddress(192, 168, 3, 24)

bool webIsRemote(AsyncWebServerRequest *request)
{
  return request->hasHeader("Cf-Connecting-IP") || request->hasHeader("Cf-Ray") ||
         request->hasHeader("X-Forwarded-For") ||
         (request->client() && request->client()->remoteIP() == TUNNEL_HOST);
}

// Everything a remote visitor may request; anything not listed gets 403. A row without an action is
// a page or data that can only be read (GET); the others are the listening controls of /api/control
#define REMOTE_CONTROL "/api/control"
static const struct { const char *path; const char *action; } REMOTE_ALLOWED[] =
{
  { "/", NULL },
  { "/map.svg", NULL },
  { "/ws", NULL },
  { "/api/status", NULL },
  { "/api/about", NULL },
  { "/api/bookmarks", NULL },
  { "/api/presets", NULL },
  { "/api/waterfall", NULL },
  { "/api/ft8/traffic", NULL },
  { "/api/audio.wav", NULL },
  { "/api/sstv", NULL },
  { "/api/sstv/image", NULL },
  { "/api/wefax", NULL },
  { "/api/wefax/rows", NULL },
  { "/api/decoder", NULL },
  { "/api/scan", NULL },
  { REMOTE_CONTROL, "tune" },
  { REMOTE_CONTROL, "freq" },
  { REMOTE_CONTROL, "band" },
  { REMOTE_CONTROL, "mode" },
  { REMOTE_CONTROL, "dig_mode" },
  { REMOTE_CONTROL, "preset_tune" },
  { REMOTE_CONTROL, "bookmark_tune" },
  { REMOTE_CONTROL, "bfo_step" },
  { REMOTE_CONTROL, "bfo_reset" },
  { REMOTE_CONTROL, "bw" },
  { REMOTE_CONTROL, "bw_set" },
  { REMOTE_CONTROL, "agc" },
  { REMOTE_CONTROL, "agc_set" },
  { REMOTE_CONTROL, "avc" },
  { REMOTE_CONTROL, "avc_set" },
  { REMOTE_CONTROL, "softmute" },
  { REMOTE_CONTROL, "squelch" },
  { REMOTE_CONTROL, "volume" },
  { REMOTE_CONTROL, "mute" },
  { REMOTE_CONTROL, "view" },
  { REMOTE_CONTROL, "freq_unit" },
  { REMOTE_CONTROL, "seek" },
  { REMOTE_CONTROL, "scan" },
  { REMOTE_CONTROL, "scan_stop" },
};

// action: the "action" parameter of a /api/control request, "" for every other path
static bool remoteAllowed(const String &path, const String &action)
{
  for (const auto &r : REMOTE_ALLOWED)
    if (path == r.path && action == (r.action ? r.action : "")) return true;
  return false;
}

static bool remoteRequestAllowed(AsyncWebServerRequest *request)
{
  if (request->url() != REMOTE_CONTROL)
    return request->method() == HTTP_GET && remoteAllowed(request->url(), "");
  for (size_t i = 0; i < request->params(); i++)
    if (request->getParam(i)->name() == "action")
      return remoteAllowed(request->url(), request->getParam(i)->value());
  return false;
}

//
// Wi-Fi and login changes need the login when one is set. Without one they are open, also on the
// open hotspot: that is how a new radio gets its network and its first password
//
static bool webLoginSet()
{
  return loginUsername != "" && loginPassword != "";
}

static bool webLoginOk(AsyncWebServerRequest *request)
{
  return !webLoginSet() || request->authenticate(loginUsername.c_str(), loginPassword.c_str());
}

// Firmware updates are also refused without a login while the open hotspot is up, where anybody
// in radio range could send one
bool webAdminAllowed(AsyncWebServerRequest *request)
{
  return webLoginOk(request) && (webLoginSet() || !(WiFi.getMode() & WIFI_MODE_AP));
}

// The reply to a request webAdminAllowed() turned down
void webAdminRefuse(AsyncWebServerRequest *request)
{
  if (webLoginSet()) return request->requestAuthentication();
  request->send(403, "application/json", "{\"ok\":false,\"error\":\"set a login password first (not on the open hotspot)\"}");
}

static void loginLoad()
{
  prefs.begin("network", true, STORAGE_PARTITION);
  loginUsername = prefs.getString("loginusername", "");
  loginPassword = prefs.getString("loginpassword", "");
  prefs.end();
}

// AsyncWebServer object on port 80
GuardedWebServer server(80);

//
// /ws: one WebSocket per open page carries everything the page watches, so it does not
// open a new HTTP connection several times a second (that ran this board out of heap):
//   text  '{...}'   status JSON (same as /api/status), every 500 ms
//   text  other     a radio log line (WebLog.h)
//   binary 'W' n    the n newest waterfall rows (120 bytes each, newest first)
//   binary 'H' bins(u16 LE) n   n full-resolution rows, oldest first, each: block index in the FT8 slot
//                   (255 = not slot aligned), slot of the hour (0..239), bins/2 bytes (4 bits per 6.25 Hz bin)
//   binary 'A' seq  web audio: uint32 LE start sample number + 6 kHz mu-law samples,
//                   only to pages that asked with "audio=1"
//
#define WS_MAX_PAGES 3
static AsyncWebSocket ws("/ws");
struct WsPage { uint32_t id; AsyncWebSocketClient *client; bool audio; bool remote; uint32_t logSeq; uint32_t wfSeq; };
static WsPage wsPages[WS_MAX_PAGES];
static portMUX_TYPE wsMux = portMUX_INITIALIZER_UNLOCKED;
// The AsyncTCP task may destroy a client at any moment. The loop task uses a page's client pointer only
// while holding this (recursive) lock, and the disconnect event, fired from the client's destructor, waits
// for it. The wait is bounded: the event runs under the library's client list lock, which a send or abort
// from the loop task may need to close its own client.
#define WS_LOCK_WAIT_MS 200
static SemaphoreHandle_t wsObjLock = NULL;
struct WsGuard {
  WsGuard()  { xSemaphoreTakeRecursive(wsObjLock, portMAX_DELAY); }
  ~WsGuard() { xSemaphoreGiveRecursive(wsObjLock); }
};
static uint32_t wsAudSeq = 0;
static uint32_t wsAudGapMaxMs = 0, wsAudSkipped = 0;  // longest wait between audio frames, samples never sent
static void wsTick();

// Frames are allocated on the heap; a failed allocation aborts (no exceptions), so only
// build one when it leaves this much byte-addressable heap for WiFi/lwIP. Skipped frames come later.
// (ESP.getFreeHeap() also counts ~30 KB of 32-bit-only IRAM that new/malloc cannot use.)
#define WS_HEAP_RESERVE 9000
// A request that arrives with less than this in one free block gets a bare 503: building a JSON or
// streaming a page then could fail inside operator new, and a failed new aborts the radio
#define HTTP_MIN_BLOCK  3072
#define WS_STALL_MS     8000   // a page whose send queue is stuck this long is dropped
#ifdef BOARD_V3S
#define WS_AUDIO_MAX    12000  // 2 s: after a stalled main loop send the backlog instead of dropping it (PSRAM heap)
#else
#define WS_AUDIO_MAX    2400   // 400 ms per frame at most; a page further behind skips ahead
#endif
#define WS_WF_ROWS_MAX  6      // 120-column waterfall rows per frame (0.7 KB): a new page catches up over a few ticks; bigger frames starved WiFi of heap
#ifdef BOARD_V3S
#define WS_HR_ROWS_MAX  50     // hi-res rows per frame (11 KB, PSRAM heap): a new page has its whole history in 2 s
#else
#define WS_HR_ROWS_MAX  6      // 1.3 KB per frame
#endif
static bool wsHeapOk(size_t bytes, size_t reserve = WS_HEAP_RESERVE, size_t slack = 1024)
{
  return heap_caps_get_free_size(MALLOC_CAP_8BIT) > reserve + bytes &&
         heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) > bytes + slack;
}
// Status and 120-column waterfall frames are what a page is for: they get a slightly lower reserve
// than the rest and shrink to the block that is there. Not much lower: WiFi itself allocates from
// this heap, and at ~1 KB left the link dies (seen with a 4 KB reserve). The big hi-res frame keeps
// the full reserve.
#define WS_HEAP_RESERVE_LIVE 7000
#define WS_SLACK_LIVE        512
#define WS_HEAP_RESERVE_STATUS 2500   // status frame = heartbeat: nearly always sent
#define WS_SLACK_STATUS        256

static bool wifiInitAP();
static bool wifiConnect();
static void webInit();
static void processControlQueue();
static void performWifiScan();

static void webSetConfig(AsyncWebServerRequest *request);
static const String webInputField(const String &name, const String &value);
static const String webPasswordField(const String &name, bool saved);
static const String webStyleSheet();
static const String webPage(const String &body);
static const String webUtcOffsetSelector();
static const String webThemeSelector();
static const String webConfigPage();

// Copies the driver's scan result: one entry per SSID (the strongest), strongest first
static void collectScan(int n)
{
  lastScannedCount = 0;
  Serial.printf("[WiFi] Scanned %d 2.4GHz networks:\r\n", n);
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (s.length() == 0) continue;
    int32_t rssi = WiFi.RSSI(i);
    int j = 0;
    while (j < lastScannedCount && strcmp(lastScannedAPs[j].ssid, s.c_str())) j++;
    if (j < lastScannedCount) {
      if (rssi <= lastScannedAPs[j].rssi) continue;
    } else if (lastScannedCount < WIFI_SCAN_MAX) {
      lastScannedCount++;
    } else {
      j = WIFI_SCAN_MAX - 1;   // full: replace the weakest
      if (rssi <= lastScannedAPs[j].rssi) continue;
    }
    // Keep the list sorted: stronger entries move up
    while (j > 0 && lastScannedAPs[j - 1].rssi < rssi) { lastScannedAPs[j] = lastScannedAPs[j - 1]; j--; }
    strlcpy(lastScannedAPs[j].ssid, s.c_str(), sizeof(lastScannedAPs[j].ssid));
    lastScannedAPs[j].rssi = rssi;
    lastScannedAPs[j].ch = WiFi.channel(i);
    lastScannedAPs[j].enc = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
  }
  for (int i = 0; i < lastScannedCount; i++)
    Serial.printf("  - '%s' (%d dBm, CH%d)\r\n", lastScannedAPs[i].ssid, (int)lastScannedAPs[i].rssi, (int)lastScannedAPs[i].ch);
  WiFi.scanDelete();
}

// Blocking scan, only for the connect at start-up
static void performWifiScan()
{
  bool wasApActive = (WiFi.getMode() & WIFI_AP) != 0;
  collectScan(WiFi.scanNetworks(false, false, false, 120));
  if (wasApActive && WiFi.status() != WL_CONNECTED) {
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, true);
  }
}

//
// Delayed WiFi connection & scan handling
//
void netRequestConnect()
{
  connectTime = millis();
  itIsTimeToWiFi = true;
}

//
// Gateway ping watchdog. With a weak signal the STA sometimes stops receiving while the
// driver still reports WL_CONNECTED (no ping, no HTTP, RSSI still updates), and nothing
// recovers it. Ping the gateway every 20 s; after 65 s without a reply, drop the
// association so the reconnect logic below starts over.
//
#define GW_PING_INTERVAL_MS 20000
#define GW_DEAD_MS          65000
#define GW_DEAD_RESTARTS    3      // dead periods in a row before restarting
static void netRestart(const char *why);
static esp_ping_handle_t gwPing = NULL;
static uint32_t gwPingTarget = 0;
static volatile uint32_t gwLastReplyMs = 0;

static void gwPingOk(esp_ping_handle_t hdl, void *args) { gwLastReplyMs = millis(); }

//
// Weak-link roam. On a mesh the node this radio joined can be far weaker than another node of the
// same SSID. While connected below ROAM_RSSI for ROAM_LOW_S, scan for the SSID in the background
// (async: FT8 and the web keep running) and move to a BSSID that is ROAM_GAIN_DB stronger.
//
#define ROAM_RSSI      (-72)
#define ROAM_LOW_S     60
#define ROAM_GAP_S     180      // between scans
#define ROAM_GAIN_DB   8
static void roamTick()
{
  static uint32_t lowSince = 0, lastScanMs = 0;
  if (roamScanning) {
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) return;
    roamScanning = false;
    if (n > 0 && WiFi.status() == WL_CONNECTED) {
      int cur = WiFi.RSSI(), best = -1000, bi = -1;
      String curB = WiFi.BSSIDstr();
      for (int i = 0; i < n; i++)
        if (WiFi.RSSI(i) > best && WiFi.BSSIDstr(i) != curB) { best = WiFi.RSSI(i); bi = i; }
      if (bi >= 0 && best >= cur + ROAM_GAIN_DB) {
        Serial.printf("[WiFi] Roam %s %d -> %s %d\r\n", curB.c_str(), cur, WiFi.BSSIDstr(bi).c_str(), best);
        String ssid = WiFi.SSID(), psk = WiFi.psk();
        uint8_t bssid[6];
        memcpy(bssid, WiFi.BSSID(bi), 6);
        int ch = WiFi.channel(bi);
        WiFi.scanDelete();
        WiFi.begin(ssid.c_str(), psk.c_str(), ch, bssid);
        lowSince = 0;
        return;
      }
    }
    WiFi.scanDelete();
    return;
  }
  if (WiFi.status() != WL_CONNECTED || !(WiFi.getMode() & WIFI_STA) || WiFi.RSSI() >= ROAM_RSSI) { lowSince = 0; return; }
  if (!lowSince) lowSince = millis();
  if (millis() - lowSince < ROAM_LOW_S * 1000UL || (lastScanMs && millis() - lastScanMs < ROAM_GAP_S * 1000UL)) return;
  if (ft8TxBusy() || WiFi.scanComplete() == WIFI_SCAN_RUNNING) return;
  lastScanMs = millis();
  roamScanning = WiFi.scanNetworks(true, false, false, 300, 0, WiFi.SSID().c_str()) == WIFI_SCAN_RUNNING;
}

static void gatewayWatchdog()
{
  if (WiFi.status() != WL_CONNECTED || !(WiFi.getMode() & WIFI_STA)) return;
  uint32_t gw = (uint32_t)WiFi.gatewayIP();
  if (!gw) return;

  if (!gwPing || gw != gwPingTarget) {
    if (gwPing) { esp_ping_stop(gwPing); esp_ping_delete_session(gwPing); gwPing = NULL; }
    esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
    cfg.count = ESP_PING_COUNT_INFINITE;
    cfg.interval_ms = GW_PING_INTERVAL_MS;
    cfg.timeout_ms = 2000;
    cfg.data_size = 8;
    cfg.target_addr.type = IPADDR_TYPE_V4;
    cfg.target_addr.u_addr.ip4.addr = gw;
    esp_ping_callbacks_t cbs = {};
    cbs.on_ping_success = gwPingOk;
    if (esp_ping_new_session(&cfg, &cbs, &gwPing) != ESP_OK) { gwPing = NULL; return; }
    gwPingTarget = gw;
    gwLastReplyMs = millis();   // grace period for the first reply
    esp_ping_start(gwPing);
    return;
  }

  static uint8_t gwDeadCount = 0;
  if (millis() - gwLastReplyMs < GW_PING_INTERVAL_MS * 2) gwDeadCount = 0;
  if (millis() - gwLastReplyMs > GW_DEAD_MS) {
    Serial.printf("[WiFi] Gateway %s silent for %lu s while 'connected': reconnecting\r\n",
                  WiFi.gatewayIP().toString().c_str(), (unsigned long)((millis() - gwLastReplyMs) / 1000));
    gwLastReplyMs = millis();
    // Reconnecting did not bring it back (seen once with the heap drained): start over
    if (++gwDeadCount >= GW_DEAD_RESTARTS) netRestart("gateway unreachable after 3 reconnects");
    WiFi.disconnect(false, false);   // keep the config; the watchdog below reconnects
  }
}

//
// Last resort: restart, keeping the reason across the reset for the boot log
//
#define NET_WHY_MAGIC 0x4E455457
RTC_NOINIT_ATTR static uint32_t netWhyMagic;
RTC_NOINIT_ATTR static char netWhy[64];

static void netRestart(const char *why)
{
  Serial.printf("[NET] Restarting: %s (8-bit heap %u, largest %u)\r\n", why,
                heap_caps_get_free_size(MALLOC_CAP_8BIT), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  snprintf(netWhy, sizeof(netWhy), "%s", why);
  netWhyMagic = NET_WHY_MAGIC;
  Serial.flush();
  delay(100);
  esp_restart();
}

//
// Heap watchdog: the load shedding above should keep the heap off the floor; if something
// still pins it there, drop the web clients, then restart.
//
#define HEAP_WD_LOW         2500   // free 8-bit heap counted as "near zero"
#define HEAP_WD_LOW_BLOCK   1024   // or largest free block
#define HEAP_WD_CLOSE_S     15     // seconds that low before closing every web connection
#define HEAP_WD_RESTART_S   60     // and before restarting
static void heapWatchdog()
{
  static uint32_t lastMs = 0;
  static uint16_t lowSecs = 0;
  if (millis() - lastMs < 1000) return;
  lastMs = millis();
  if (!netHeapLow(HEAP_WD_LOW, HEAP_WD_LOW_BLOCK)) { lowSecs = 0; return; }
  if (++lowSecs == HEAP_WD_CLOSE_S) {
    Serial.printf("[NET] Heap near zero for %u s (%u free): closing web clients\r\n", lowSecs,
                  heap_caps_get_free_size(MALLOC_CAP_8BIT));
    ws.closeAll(1013, "radio low on memory");
  } else if (lowSecs >= HEAP_WD_RESTART_S) {
    netRestart("heap near zero for 60 s");
  }
}

void netUpdateMode()
{
  rigCtlStop();
  ws.closeAll(1012, "updating");
}

void netTickTime()
{
  otaTickTime();
  if(updInstalling()) { wsTick(); return; }   // no roaming, scans or controls during an install
  optionsApply();
  wsTick();
  processControlQueue();
  rigCtlTick();

  wifiTick();

  // Connect to WiFi if requested
  if(itIsTimeToWiFi && ((millis() - connectTime) > CONNECT_TIME))
  {
    netInit(wifiModeIdx, false);
    connectTime = millis();
    itIsTimeToWiFi = false;
    return;
  }

  heapWatchdog();
  // A join or a scan owns the radio: no reconnect, roam or hotspot fallback meanwhile
  if (netJoinState() == WIFI_JOIN_BUSY || netScanBusy()) return;

  // Auto-reconnect watchdog if STA drops connection, with automatic fallback to Open Hotspot AP
  gatewayWatchdog();
  roamTick();
  static uint32_t lastWifiCheckMs = 0;
  static uint8_t disconnectTicks = 0;
  if (millis() - lastWifiCheckMs >= 6000) {
    lastWifiCheckMs = millis();
    static uint8_t netLogTicks = 0;
    if (++netLogTicks >= 10) {   // once a minute, for the web log card
      netLogTicks = 0;
      char tcpStats[96];
      netTcpStats(tcpStats, sizeof(tcpStats));
      Serial.printf("[NET] %s\r\n", tcpStats);
      Serial.printf("[NET] RSSI %d dBm, 8-bit heap %u (min %u, largest %u), web clients %u, refused %lu, busy %lu\r\n",
                    (int)WiFi.RSSI(), heap_caps_get_free_size(MALLOC_CAP_8BIT),
                    heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                    (unsigned)ws.count(), (unsigned long)netRefused, (unsigned long)netBusy);
      netRefused = netBusy = 0;
    }
    if (powerWifiOn && wifiModeIdx > NET_AP_ONLY) {
#if defined(BOARD_V3S)
      static uint8_t apRetries = 0, apIdleTicks = 0;
      if (WiFi.status() == WL_CONNECTED) apRetries = apIdleTicks = 0;
#endif
      if (WiFi.status() != WL_CONNECTED) {
        // If already broadcasting fallback Hotspot AP, keep AP locked on channel without STA channel-hopping
        if ((WiFi.getMode() & WIFI_AP) != 0) {
#if defined(BOARD_V3S)
          // Fallback hotspot with nobody on it: try the saved networks a few more times (1, 3 and
          // 10 minutes apart), or one failed join keeps the radio off the LAN until a power cycle
          static const uint8_t retryTicks[] = {10, 30, 100};   // of 6 s
          if (wifiModeIdx != NET_SYNC && apRetries < ITEM_COUNT(retryTicks)) {
            if (WiFi.softAPgetStationNum()) apIdleTicks = 0;
            else if (++apIdleTicks >= retryTicks[apRetries]) {
              apRetries++;
              apIdleTicks = 0;
              netRequestConnect();
            }
          }
#endif
          return;
        }
        disconnectTicks++;
        if (disconnectTicks >= 3) {
          Serial.printf("[WiFi] STA lost for %u ticks, switching to Open Hotspot '%s' (no password)\r\n",
                        disconnectTicks, apSSID);
          ft8AddLog("[WARN] Wi-Fi lost, broadcasting Open Hotspot: %s (10.1.1.1)", apSSID);
          wifiInitAP();
          disconnectTicks = 0;
          return;
        }
        Serial.printf("[WiFi] STA disconnected (tick %u), non-blocking reconnect...\r\n", disconnectTicks);
        if ((WiFi.getMode() & WIFI_STA) == 0) {
          WiFi.mode(WIFI_STA);
        }
        WiFi.setSleep(false);
        WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
        WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
        WiFi.reconnect();
      } else {
        if (disconnectTicks > 0) {
          Serial.printf("[WiFi] Reconnected! IP: %s | RSSI: %d dBm\r\n",
                        WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
          WiFi.setSleep(false);
          disconnectTicks = 0;
        }
      }
    }
  }
}

//
// Get current connection status
// (-1 - not connected, 0 - disabled, 1 - connected to AP, 2 - connected to WiFi network)
//
int8_t getWiFiStatus()
{
  wifi_mode_t mode = WiFi.getMode();

  switch(mode)
  {
    case WIFI_MODE_NULL:
      return(0);
    case WIFI_AP:
      return(WiFi.softAPgetStationNum()? 1 : -1);
    case WIFI_STA:
      return(WiFi.status()==WL_CONNECTED? 2 : -1);
    case WIFI_AP_STA:
      return((WiFi.status()==WL_CONNECTED)? 2 : WiFi.softAPgetStationNum()? 1 : -1);
    default:
      return(-1);
  }
}

char *getWiFiIPAddress()
{
  static char ip[16];
  if (WiFi.status() == WL_CONNECTED)
    return strcpy(ip, WiFi.localIP().toString().c_str());
  if (WiFi.getMode() & WIFI_AP)
    return strcpy(ip, WiFi.softAPIP().toString().c_str());
  return strcpy(ip, "");
}

//
// Stop WiFi hardware
//
void netStop()
{
  wifi_mode_t mode = WiFi.getMode();

  if((mode==WIFI_STA) || (mode==WIFI_AP_STA))
    WiFi.disconnect(true);

  if((mode==WIFI_AP) || (mode==WIFI_AP_STA))
    WiFi.softAPdisconnect(true);

  WiFi.mode(WIFI_MODE_NULL);
}

//
// Initialize WiFi network and services
//
void netInit(uint8_t netMode, bool showStatus)
{
  netStop();
  loginLoad();   // the hotspot-only mode serves the web pages too
  if(!powerWifiOn) netMode = NET_OFF;   // Power > Wi-Fi; the saved Wi-Fi mode stays

  switch(netMode)
  {
    case NET_OFF:
      return;
    case NET_AP_ONLY:
      if(wifiInitAP() && showStatus) delay(800);
      break;
    case NET_AP_CONNECT:
    default:
      // Connect in pure WIFI_STA first (saves ~16KB RAM and avoids AP/STA channel conflict);
      // if STA fails, wifiConnect() automatically falls back to Open Hotspot AP (no password)!
      WiFi.mode(WIFI_STA);
      break;
  }

  if(netMode != NET_SYNC)
  {
    webInit();
  }

  // Initialize WiFi and try connecting to saved networks
  if(netMode > NET_AP_ONLY && wifiConnect())
  {
    if(netMode != NET_SYNC && showStatus) delay(200);
  }

  if(netMode == NET_SYNC)
  {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_MODE_NULL);
  }
}

static volatile bool sntpSynced = false;
static volatile uint32_t sntpSyncs = 0;

static void sntpSyncCallback(struct timeval *tv)
{
  sntpSynced = true;
  sntpSyncs = sntpSyncs + 1;
}

// Start background SNTP (lwIP task, non-blocking); keeps the system clock UTC-accurate to ~10 ms
static void sntpStart()
{
  static bool started = false;
  if(started) return;
  started = true;
  sntp_set_time_sync_notification_cb(sntpSyncCallback);
  configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
}

uint32_t ntpSyncCount()
{
  return(sntpSyncs);
}

bool ntpIsAvailable()
{
  return(sntpSynced);
}

bool ntpSyncArrived()
{
  static uint32_t seen = 0;
  uint32_t syncs = sntpSyncs;
  if(syncs == seen) return(false);
  seen = syncs;
  return(true);
}

bool ntpSyncTime()
{
  // Mirror the SNTP system clock into the display clock (HH:MM); FT8 timing reads the system clock directly
  if(!sntpSynced) return(false);
  struct timeval tv;
  gettimeofday(&tv, NULL);
  time_t t = tv.tv_sec;
  return(clockSet((t % 86400) / 3600, (t % 3600) / 60, t % 60));
}

static bool wifiInitAP()
{
  // Stop STA auto-reconnect and channel scanning so the single ESP32 radio stays locked on AP channel
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, true);
  WiFi.mode(WIFI_AP);

  IPAddress ip(10, 1, 1, 1);
  IPAddress gateway(10, 1, 1, 1);
  IPAddress subnet(255, 255, 255, 0);

  WiFi.softAPConfig(ip, gateway, subnet);
  WiFi.softAP(apSSID, NULL, apChannel, apHideMe, apClients);
  WiFi.setSleep(false);
  WiFi.setTxPower(WIFI_POWER_19_5dBm);

  drawScreen(
    ("Hotspot: " + String(apSSID)).c_str(),
    ("Open (No Pass) | " + WiFi.softAPIP().toString()).c_str()
  );

  ajaxInterval = 1500;
  return(true);
}

// Read the saved networks (p must be open on the "network" preferences). Web handlers run in the
// network task and pass their own object: the global prefs belongs to loop().
static void readWifiSlots(Preferences &p, String *ssids, String *passes)
{
  for (int i = 0; i < MAX_WIFI_SLOTS; i++) {
    char kS[16], kP[16];
    snprintf(kS, sizeof(kS), "wifissid%d", i + 1);
    snprintf(kP, sizeof(kP), "wifipass%d", i + 1);
    ssids[i] = p.getString(kS, "");
    passes[i] = p.getString(kP, "");
  }
}

// Passwords are never sent to a browser, so a blank one keeps what is stored for the same SSID
// (in any slot). A new SSID never inherits a password.
static String wifiPassToSave(const String *ssids, const String *passes, int slot,
                             const String &ssid, const String &given)
{
  if (given != "" || ssid == "") return given;
  if (ssids[slot] == ssid) return passes[slot];
  for (int i = 0; i < MAX_WIFI_SLOTS; i++)
    if (ssids[i] == ssid) return passes[i];
  return given;
}

//
// Background scan and join (WifiNet.h). Requests may come from the web task: they only set
// flags, the work happens in wifiTick() on the loop task.
//
#define SCAN_TIMEOUT_MS 20000
#define JOIN_TIMEOUT_MS 15000
#define JOIN_SETTLE_MS    800   // the old association may still read as connected

enum { SCAN_IDLE, SCAN_PENDING, SCAN_RUNNING };
static volatile uint8_t scanState = SCAN_IDLE;
static bool scanBad = false;
static uint32_t scanDoneMs = 0, scanStartMs = 0;
static wifi_mode_t scanPrevMode = WIFI_MODE_NULL;

static uint8_t joinState = WIFI_JOIN_IDLE;
static bool joinPending = false;
static char joinSsid[33], joinPass[65];
static String joinPrevSsid, joinPrevPass;
static uint32_t joinStartMs = 0, joinRetryMs = 0;
static volatile uint8_t joinReason = 0;       // pending retry
static volatile uint8_t joinFailReason = 0;   // the last one, kept across retries

void netScanStart()
{
  if (scanState == SCAN_IDLE) scanState = SCAN_PENDING;
}

bool netScanBusy() { return scanState != SCAN_IDLE; }
bool netScanFailed() { return scanBad; }
uint32_t netScanDoneAt() { return scanDoneMs; }
int netScanCount() { return lastScannedCount; }
const WifiAp &netScanAp(int i) { return lastScannedAPs[constrain(i, 0, WIFI_SCAN_MAX - 1)]; }

static void scanEnd(bool ok)
{
  scanState = SCAN_IDLE;
  scanBad = !ok;
  scanDoneMs = millis() | 1;
  // A scan on the hotspot switches the station on: back to the hotspot alone
  if (scanPrevMode == WIFI_MODE_AP && WiFi.status() != WL_CONNECTED) WiFi.mode(WIFI_AP);
}

static void scanTick()
{
  if (scanState == SCAN_PENDING) {
    if (joinPending || joinState == WIFI_JOIN_BUSY) return;
    if (WiFi.getMode() == WIFI_MODE_NULL) { scanPrevMode = WIFI_MODE_NULL; scanEnd(false); return; }
    // A roam scan or a transmission finishes first
    if (roamScanning) roamTick();
    if (roamScanning || ft8TxBusy() || WiFi.scanComplete() == WIFI_SCAN_RUNNING) return;
    scanPrevMode = WiFi.getMode();
    // Asynchronous: the driver returns to the home channel between channels, the link stays up
    if (WiFi.scanNetworks(true, false, false, 120) == WIFI_SCAN_FAILED) { scanEnd(false); return; }
    scanState = SCAN_RUNNING;
    scanStartMs = millis();
  } else if (scanState == SCAN_RUNNING) {
    int n = WiFi.scanComplete();
    if (n >= 0) { collectScan(n); scanEnd(true); }
    else if (n == WIFI_SCAN_FAILED || millis() - scanStartMs > SCAN_TIMEOUT_MS) { WiFi.scanDelete(); scanEnd(false); }
  }
}

int netSavedList(char names[WIFI_SLOTS][33])
{
  Preferences p;
  String ssids[MAX_WIFI_SLOTS], passes[MAX_WIFI_SLOTS];
  p.begin("network", true, STORAGE_PARTITION);
  readWifiSlots(p, ssids, passes);
  p.end();
  int n = 0;
  for (int i = 0; i < MAX_WIFI_SLOTS; i++) {
    if (ssids[i] == "") continue;
    int j = 0;
    while (j < n && ssids[i] != names[j]) j++;
    if (j == n) strlcpy(names[n++], ssids[i].c_str(), 33);
  }
  return n;
}

bool netSavedPassword(const char *ssid, char *pass, size_t size)
{
  Preferences p;
  String ssids[MAX_WIFI_SLOTS], passes[MAX_WIFI_SLOTS];
  p.begin("network", true, STORAGE_PARTITION);
  readWifiSlots(p, ssids, passes);
  p.end();
  for (int i = 0; i < MAX_WIFI_SLOTS; i++)
    if (ssids[i] != "" && ssids[i] == ssid) { strlcpy(pass, passes[i].c_str(), size); return true; }
  return false;
}

// Updates the slot of this SSID, else takes the first empty one (else the last)
static void netSaveNetwork(const char *ssid, const char *pass)
{
  Preferences p;
  String ssids[MAX_WIFI_SLOTS], passes[MAX_WIFI_SLOTS];
  p.begin("network", false, STORAGE_PARTITION);
  readWifiSlots(p, ssids, passes);
  int slot = -1;
  for (int i = 0; i < MAX_WIFI_SLOTS && slot < 0; i++)
    if (ssids[i] == ssid) slot = i;
  for (int i = 0; i < MAX_WIFI_SLOTS && slot < 0; i++)
    if (ssids[i] == "") slot = i;
  if (slot < 0) slot = MAX_WIFI_SLOTS - 1;
  if (ssids[slot] != ssid || passes[slot] != pass) {
    char kS[16], kP[16];
    snprintf(kS, sizeof(kS), "wifissid%d", slot + 1);
    snprintf(kP, sizeof(kP), "wifipass%d", slot + 1);
    p.putString(kS, ssid);
    p.putString(kP, pass);
  }
  p.end();
}

void netForget(const char *ssid)
{
  Preferences p;
  String ssids[MAX_WIFI_SLOTS], passes[MAX_WIFI_SLOTS];
  p.begin("network", false, STORAGE_PARTITION);
  readWifiSlots(p, ssids, passes);
  for (int i = 0; i < MAX_WIFI_SLOTS; i++) {
    if (ssids[i] != ssid) continue;
    char kS[16], kP[16];
    snprintf(kS, sizeof(kS), "wifissid%d", i + 1);
    snprintf(kP, sizeof(kP), "wifipass%d", i + 1);
    p.remove(kS);
    p.remove(kP);
  }
  p.end();
}

void netJoinStart(const char *ssid, const char *password)
{
  if (joinState == WIFI_JOIN_BUSY) return;
  strlcpy(joinSsid, ssid, sizeof(joinSsid));
  strlcpy(joinPass, password, sizeof(joinPass));
  joinPending = true;
  joinState = WIFI_JOIN_BUSY;
}

uint8_t netJoinState() { return joinState; }

static void joinEvent(arduino_event_id_t event, arduino_event_info_t info)
{
  // Leaving the previous network is our own doing, not a failure
  if (info.wifi_sta_disconnected.reason != WIFI_REASON_ASSOC_LEAVE)
    joinReason = joinFailReason = info.wifi_sta_disconnected.reason;
}

static void joinFail(uint8_t state)
{
  Serial.printf("[WiFi] Join '%s' failed (state %u, reason %u)\r\n", joinSsid, state, joinFailReason);
  joinState = state;
  WiFi.disconnect(false, false);
  if (joinPrevSsid != "") {
    WiFi.setAutoReconnect(true);
    WiFi.begin(joinPrevSsid.c_str(), joinPrevPass.c_str());
  } else {
    wifiInitAP();
  }
}

static void joinTick()
{
  if (joinPending) {
    // A running scan would make the driver refuse the connect
    if (scanState == SCAN_RUNNING || roamScanning) { if (roamScanning) roamTick(); return; }
    joinPending = false;
    static bool hooked = false;
    if (!hooked) { WiFi.onEvent(joinEvent, ARDUINO_EVENT_WIFI_STA_DISCONNECTED); hooked = true; }
    bool connected = WiFi.status() == WL_CONNECTED;
    joinPrevSsid = connected ? WiFi.SSID() : String("");
    joinPrevPass = connected ? WiFi.psk() : String("");
    if (wifiModeIdx <= NET_AP_ONLY) { wifiModeIdx = NET_AP_CONNECT; prefsRequestSave(SAVE_ALL); }
    itIsTimeToWiFi = false;
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, false);
    delay(100);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    loginLoad();
    webInit();
    joinReason = joinFailReason = 0;
    Serial.printf("[WiFi] Joining '%s'\r\n", joinSsid);
    WiFi.begin(joinSsid, joinPass);
    joinStartMs = joinRetryMs = millis();
    return;
  }
  if (joinState != WIFI_JOIN_BUSY) return;
  uint32_t t = millis() - joinStartMs;
  if (t < JOIN_SETTLE_MS) return;
  if (WiFi.status() == WL_CONNECTED && WiFi.SSID() == joinSsid) {
    joinState = WIFI_JOIN_OK;
    netSaveNetwork(joinSsid, joinPass);
    WiFi.setAutoReconnect(true);
    WiFi.setTxPower(WIFI_POWER_19_5dBm);
    sntpStart();
    ajaxInterval = 1000;
    ft8AddLog("[INFO] Connected to Wi-Fi '%s' - IP: %s", joinSsid, WiFi.localIP().toString().c_str());
    return;
  }
  // Give a wrong password a few seconds: one handshake time-out also happens on a weak link
  uint8_t why = joinFailReason;
  bool badPass = why == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || why == WIFI_REASON_AUTH_FAIL ||
                 why == WIFI_REASON_HANDSHAKE_TIMEOUT;
  if (badPass && t > 6000) joinFail(WIFI_JOIN_PASSWORD);
  else if (t > JOIN_TIMEOUT_MS)
    joinFail(badPass ? WIFI_JOIN_PASSWORD : why == WIFI_REASON_NO_AP_FOUND ? WIFI_JOIN_NOT_FOUND : WIFI_JOIN_TIMEOUT);
  else if (joinReason && WiFi.status() != WL_CONNECTED) {
    if (millis() - joinRetryMs > 5000) { joinRetryMs = millis(); joinReason = 0; WiFi.reconnect(); }
  }
}

static void wifiTick()
{
  joinTick();
  scanTick();
}

//
// Connect to saved WiFi networks (up to 8 slots)
//
static bool wifiConnect()
{

  prefs.begin("network", true, STORAGE_PARTITION);

  String savedSsid[MAX_WIFI_SLOTS];
  String savedPass[MAX_WIFI_SLOTS];
  readWifiSlots(prefs, savedSsid, savedPass);
  prefs.end();

  // The default FAST_SCAN joins the first matching AP it hears, which on a mesh is often not the
  // strongest node (seen at -81 dBm with a -50 dBm node next to it): scan every channel and take the
  // strongest. The same stored config serves WiFi.reconnect() and the auto-reconnect.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);

  // First try Slot #1 directly for fast boot without scan delay
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.setTxPower(WIFI_POWER_19_5dBm);
  if (savedSsid[0] != "") {
    Serial.printf("[WiFi] Fast-connecting to primary Slot #1: '%s'...\r\n", savedSsid[0].c_str());
    ft8AddLog("[INFO] Connecting to primary Wi-Fi '%s'...", savedSsid[0].c_str());
    drawScreen(("Connecting: " + savedSsid[0]).c_str(), "Press encoder to skip");
    WiFi.begin(savedSsid[0].c_str(), savedPass[0].c_str());
    for (int t = 0; t < 10 && WiFi.status() != WL_CONNECTED; t++) {
      delay(500);
      if (digitalRead(ENCODER_PUSH_BUTTON) == LOW) {
        WiFi.disconnect();
        break;
      }
    }
  }

  // If primary Slot #1 did not connect, scan 2.4GHz and try remaining visible saved networks
  if (WiFi.status() != WL_CONNECTED) {
    drawScreen("Scanning 2.4GHz Wi-Fi...", "Looking for saved networks...");
    performWifiScan();

    for (int s = 0; s < lastScannedCount && WiFi.status() != WL_CONNECTED; s++) {
      for (int i = 0; i < MAX_WIFI_SLOTS; i++) {
        if (savedSsid[i] != "" && savedSsid[i] == lastScannedAPs[s].ssid) {
          Serial.printf("[WiFi] Trying slot #%d: SSID='%s' (%d dBm)...\r\n",
                        i + 1, savedSsid[i].c_str(), (int)lastScannedAPs[s].rssi);
          ft8AddLog("[INFO] Connecting to Wi-Fi '%s'...", savedSsid[i].c_str());
          drawScreen(("Connecting: " + savedSsid[i]).c_str(), "Press encoder to skip");

          WiFi.disconnect(false);
          delay(50);
          WiFi.setSleep(false);
          WiFi.begin(savedSsid[i].c_str(), savedPass[i].c_str());

          for (int t = 0; t < 12 && WiFi.status() != WL_CONNECTED; t++) {
            delay(500);
            if (digitalRead(ENCODER_PUSH_BUTTON) == LOW) {
              WiFi.disconnect();
              break;
            }
          }
          break;
        }
      }
    }
  }

  if(WiFi.status() != WL_CONNECTED)
  {
    wifiInitAP();
    Serial.printf("[WiFi] No WiFi available. Broadcasting Open Hotspot AP '%s' (no password) at %s\r\n",
                  apSSID, WiFi.softAPIP().toString().c_str());
    ft8AddLog("[WARN] No Wi-Fi found, Open Hotspot AP: %s (%s)",
              apSSID, WiFi.softAPIP().toString().c_str());
    return(false);
  }
  else
  {
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    WiFi.setTxPower(WIFI_POWER_19_5dBm);
    sntpStart();
    Serial.printf("[WiFi] CONNECTED to '%s' | IP: %s | RSSI: %d dBm | BSSID %s ch %d\r\n",
                  WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), (int)WiFi.RSSI(),
                  WiFi.BSSIDstr().c_str(), (int)WiFi.channel());
    ft8AddLog("[INFO] Connected to Wi-Fi '%s' - IP: %s (%d dBm)",
              WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
    drawScreen(
      ("WiFi: " + WiFi.SSID()).c_str(),
      ("IP: " + WiFi.localIP().toString()).c_str()
    );
    ajaxInterval = 1000;
    return(true);
  }
}

//
// Web control actions are queued by the AsyncTCP task and executed from loop(),
// so that only one task ever talks to the SI4732 over I2C
//
#define CONTROL_PARAMS 8   // bookmark_save from an import sends the most

struct ControlRequest {
  bool remote;   // came through the public address
  uint8_t count;
  String keys[CONTROL_PARAMS];
  String values[CONTROL_PARAMS];
};

#define CONTROL_QUEUE_SIZE 6
static ControlRequest controlQueue[CONTROL_QUEUE_SIZE];
static uint8_t controlHead = 0;
static uint8_t controlTail = 0;
static SemaphoreHandle_t controlMutex = NULL;
// The page waits for an action to be carried out: queued actions are numbered, the status
// reports the number of the last one done (both start again at 0 after a restart)
static uint32_t controlQueued = 0;
static volatile uint32_t controlDone = 0;

// Returns the number of the queued action, 0 when it could not be queued
static uint32_t queueControlRequest(AsyncWebServerRequest *request)
{
  if (!controlMutex) return 0;
  xSemaphoreTake(controlMutex, portMAX_DELAY);
  uint8_t next = (controlHead + 1) % CONTROL_QUEUE_SIZE;
  bool ok = next != controlTail;
  if (ok) {
    ControlRequest &cr = controlQueue[controlHead];
    cr.remote = webIsRemote(request);
    cr.count = 0;
    for (size_t i = 0; i < request->params() && cr.count < CONTROL_PARAMS; i++) {
      const AsyncWebParameter *p = request->getParam(i);
      cr.keys[cr.count] = p->name();
      cr.values[cr.count] = p->value();
      cr.count++;
    }
    controlHead = next;
  }
  uint32_t seq = ok ? ++controlQueued : 0;
  xSemaphoreGive(controlMutex);
  return seq;
}

#if defined(BOARD_V3S)
static void sendScanJson(AsyncWebServerRequest *request)
{
  const BandScanInfo &s = bandScanInfo();
  bool running = bandScanRunning();
  bool fm = s.mode == FM;
  bool ssb = s.mode == LSB || s.mode == USB;
  const char *blocked = bandScanBlocked();

  AsyncResponseStream *r = request->beginResponseStream("application/json");
  r->printf("{\"running\":%s,\"blocked\":\"%s\",\"rev\":%lu,\"current\":%s,\"cancelled\":%s,"
            "\"from_khz\":%.1f,\"step_khz\":%.1f,\"count\":%u,\"done\":%u,\"ms\":%lu,\"fm\":%s,\"ssb\":%s,\"rssi\":[",
            running ? "true" : "false", blocked ? blocked : "", (unsigned long)s.rev,
            bandScanCurrent() ? "true" : "false", s.cancelled ? "true" : "false",
            s.from / 1000.0, s.step / 1000.0, s.count, s.done,
            (unsigned long)s.ms, fm ? "true" : "false", ssb ? "true" : "false");
  for (int i = 0; i < s.done; i++) r->printf(i ? ",%u" : "%u", bandScanRssi(i));
  r->print("],\"peaks\":[");
  // The list is built when the sweep ends
  for (int i = 0; !running && i < bandScanPeakCount(); i++) {
    int p = bandScanPeak(i);
    r->printf("%s{\"khz\":%.1f,\"rssi\":%u,\"snr\":%u}", i ? "," : "",
              bandScanFreq(p) / 1000.0, bandScanRssi(p), bandScanSnr(p));
  }
  r->print("]}");
  request->send(r);
}

// "scan" (optional from and to in kHz) and "scan_stop": true if the request was one of them
static bool handleScanControl(AsyncWebServerRequest *request)
{
  if (!request->hasParam("action") && !request->hasParam("action", true)) return false;
  auto param = [request](const char *name) -> String {
    if (request->hasParam(name)) return request->getParam(name)->value();
    if (request->hasParam(name, true)) return request->getParam(name, true)->value();
    return "";
  };
  String action = param("action");
  if (action == "scan_stop") {
    bandScanStop();
  } else if (action == "scan") {
    long from = param("from").toInt(), to = param("to").toInt();   // kHz
    if (from < 0 || to < 0 || from > 200000 || to > 200000) from = to = 0;
    if (!bandScanRunning() && !bandScanRequest(from * 1000UL, to * 1000UL, true)) {
      const char *why = bandScanBlocked();
      char json[80];
      snprintf(json, sizeof(json), "{\"ok\":false,\"error\":\"%s\"}", why ? why : "busy");
      request->send(409, "application/json", json);
      return true;
    }
  } else {
    return false;
  }
  request->send(200, "application/json", "{\"ok\":true}");
  return true;
}
#endif

// Web tuning keeps FT8/FT4 following the dial frequencies while it is on, but never turns it on:
// that would change the mode and mute the speaker without being asked
static void webKeepDigital(bool wasDigital)
{
  // FT8/FT4 follow each other's dials; off USB the decoder ends
  if (wasDigital && currentMode == USB) ft8CheckFrequencyDigitalMode(currentFrequency, currentMode);
  else ft8SetDigitalMode(FT8_DIG_OFF);
}

// Tune to a frequency in Hz (web and PC control). The mode leads: a frequency outside the band
// switches to one that fits and takes the mode along. The caller checks the HF / FM limits.
void netTuneHz(uint32_t hz)
{
  if (hz >= FM_MIN_KHZ * 1000UL) {
    uint16_t fmFreq = (uint16_t)((hz + 5000UL) / 10000UL);
    ft8SetDigitalMode(FT8_DIG_OFF);
    if (uiLayoutIdx == UI_FT8) uiLayoutIdx = UI_DEFAULT;
    if (bandIdx != 0 || currentMode != FM) {
      bandIdx = 0;
      bands[0].bandMode = FM;
      bands[0].currentFreq = fmFreq;
      selectBand(0, false);
    }
    updateFrequency(fmFreq, false);
    clearStationInfo();
  } else {
    bool wasDigital = ft8GetDigitalMode() != FT8_DIG_OFF;
    uint16_t khz = (uint16_t)(hz / 1000UL);
    int16_t remBfo = (int16_t)(hz % 1000UL);
    if (bandIdx == 0 || !isFreqInBand(getCurrentBand(), khz)) {
      uint8_t mode = currentMode;
      bool cw = mode == USB && getCurrentBand()->bandwidthIdx == 0;
      bandIdx = findBandForKhz(khz);
      bands[bandIdx].currentFreq = khz;
      if (mode != FM) carryMode(bandIdx, mode, cw);
      selectBand(bandIdx, false);
    }
    updateFrequency(khz, false);
    if (isSSB()) updateBFO(remBfo, false);
    clearStationInfo();
    identifyFrequency(currentFrequency + currentBFO / 1000);
    webKeepDigital(wasDigital);
  }
  prefsRequestSave(SAVE_ALL);
}

// Save a memory. Without hz it is the current station; with it, an imported entry.
// The same frequency and mode is never stored twice, and a full list is never overwritten.
// "over" is the web editor rewriting the slot it names (the page asks first)
static void saveWebMemory(String name, const String &slotStr, const String &hzStr,
                          const String &modeStr, const String &bandStr, const String &bwStr, bool over)
{
  bool imported = hzStr.length() > 0;
  Memory m = {};
  int bwIdx;
  if (imported) {
    m.freq = strtoul(hzStr.c_str(), NULL, 10);
    m.mode = constrain(modeStr.toInt(), 0, 255);
    m.band = constrain(bandStr.toInt(), 0, 255);
    if (!m.freq || m.mode >= getTotalModes()) return;
    if (over) {                            // an edit keeps the band while the frequency stays in it
      int old = slotStr.toInt();
      if (!slotStr.length() || old < 0 || old >= getTotalMemories() || !memories[old].freq) return;
      m.band = memories[old].band;
      if (m.band >= getTotalBands() || !isMemoryInBand(&bands[m.band], &m))
        m.band = presetBand(m.freq, m.mode, PRESET_MEMORY);
    }
    if (m.band >= getTotalBands() || !isMemoryInBand(&bands[m.band], &m)) return;
    bwIdx = bwStr.length() ? constrain(bwStr.toInt(), -1, 127) : -1;   // -1: none
  } else {
    m.freq = freqToHz(currentFrequency, currentMode) + currentBFO;
    m.band = bandIdx;
    m.mode = currentMode;
    bwIdx = bands[bandIdx].bandwidthIdx;
  }

  int slots = getTotalMemories();
  int slot = slotStr.length() ? slotStr.toInt() : -1;   // toInt() would read "" as slot 0
  if (slot < 0 || slot >= slots || (imported && !over && memories[slot].freq)) slot = -1;
  for (int i = 0; !over && i < getTotalMemories(); i++) {
    if (memories[i].freq != m.freq || memories[i].mode != m.mode) continue;
    if (imported) return;                  // already there
    if (slot < 0) slot = i;                // rename it instead of adding a copy
  }
  for (int i = 0; slot < 0 && i < slots; i++)
    if (!memories[i].freq) slot = i;
  if (slot < 0) return;

  name.trim();
  if (name.length() == 0 && memories[slot].freq &&
      (over || (memories[slot].freq == m.freq && memories[slot].mode == m.mode))) {
    char kept[PRESET_NAME_LEN];            // no new name: keep the one it has
    memoryName(slot, kept, sizeof(kept));
    name = kept;
  }
  if (name.length() == 0) {
    char generated[PRESET_NAME_LEN];
    presetFormatName(generated, sizeof(generated), m.freq, m.mode, m.band,
                     imported ? FT8_DIG_OFF : ft8GetDigitalMode());
    name = generated;
  }
  // The current station stores its mode; an edit keeps it while frequency and mode stay
  int dig = imported ? -1 : ft8GetDigitalMode();
  const MemoryExtra *x = memoryExtra(slot);
  if (imported && x && memories[slot].freq == m.freq && memories[slot].mode == m.mode) dig = (int)x->dig - 1;
  memoryPut(slot, m, name.c_str(), bwIdx, dig);
}

// Overwrite a built-in preset, with the current station when no hz is given. An empty name
// keeps the one it has
static void savePreset(int idx, String name, const String &hzStr, const String &modeStr, const String &bwStr)
{
  uint32_t hz = strtoul(hzStr.c_str(), NULL, 10);
  if (hzStr.length() && !hz) return;
  name.trim();
  presetSave(idx, name.c_str(), hz, constrain(modeStr.toInt(), 0, 255),
             bwStr.length() ? constrain(bwStr.toInt(), -1, 127) : -1);   // -1: keep the band's
}

static void runControlAction(const ControlRequest &cr)
{
  auto getParamStr = [&](const char *name) -> String {
    for (uint8_t i = 0; i < cr.count; i++)
      if (cr.keys[i] == name) return cr.values[i];
    return "";
  };
  String action = getParamStr("action");
  // Checked again on what was queued (only the first parameters are kept)
  if (cr.remote && !remoteAllowed(REMOTE_CONTROL, action)) return;

    // Any web control wakes a sleeping display; "enc" goes through the same handling as the knob
    if (sleepOn() && action != "enc") sleepOn(false);

#if defined(BOARD_V3S)
    // "enc" is not listed: it is the knob
    for (const char *a : {"mode", "dig_mode", "band", "freq", "tune", "bookmark_tune", "preset_tune"})
      if (action == a) v3sEditExternal();
#endif

    if (action == "volume") {
      int v = getParamStr("val").toInt();
      if (v < 0) v = 0;
      if (v > 63) v = 63;
      if (ft8GetDigitalMode() != FT8_DIG_OFF) {
        // FT8/FT4: the slider is the decoder level on GPIO34 (manual, auto level off)
        ft8SetAdcManual((uint8_t)v);
      } else {
        volume = (uint8_t)v;
        ft8ApplyAudio();
        prefsRequestSave(SAVE_SETTINGS);
      }
    } else if (action == "autocal") {
      // op=start&ref=<kHz>|current, op=save, op=cancel; progress and result at /api/autocal
      String op = getParamStr("op");
      if (op == "save") autoCalSave();
      else if (op == "cancel") autoCalCancel();
      else if (op == "start") {
        String ref = getParamStr("ref");
        long khz = ref.toInt();
        if (ref == "current") autoCalStart(0);
        else if (khz > 0 && khz <= HF_MAX_KHZ) autoCalStart((uint16_t)khz);
      }
    } else if (action == "rx_ppm") {
      // Same as serial J: SI4732 crystal correction in 0.1 ppm, saved to NVS, then the tune is recomputed
      float ppm = getParamStr("val").toFloat();
      if (ppm < -SSB_PPM_MAX) ppm = -SSB_PPM_MAX;   // the board's own SI4732 error is ~+893 ppm
      if (ppm > SSB_PPM_MAX) ppm = SSB_PPM_MAX;
      ssbPpmCal10 = (int16_t)lroundf(ppm * 10.0f);
      ssbPpmSave();
      rxSetFrequency(currentFrequency);
      if (isSSB()) applySSBBfo();
#if HAS_TX
    } else if (action == "si5351") {
      // Bench test: si5351&clk=2&hz=32768 (hz=0 = off); no clk = only scan the bus and init
      if (getParamStr("clk").length()) si5351Set((uint8_t)getParamStr("clk").toInt(), (uint32_t)getParamStr("hz").toInt());
      else si5351Probe();
    } else if (action == "ext_ref") {
      // Si5351 CLK0 as the SI4732 reference clock (crystal removed): saved, applied by a restart
      extRefEnable(getParamStr("val").toInt() != 0);
      Serial.println("[SI5351] external RCLK setting saved, restarting");
      delay(300);
      ESP.restart();
#endif
#if HAS_FT8_ADC && !defined(BOARD_V3S)
    } else if (action == "pin34") {
      // Probe GPIO34 (Si4732 pin 16 / DOUT): average voltage and the share of high samples over 4000 reads
      int hi = 0; uint32_t mv = 0;
      for (int i = 0; i < 4000; i++) hi += gpio_get_level((gpio_num_t)34);
      for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(34);
      int lo = 4095, hi2 = 0;
      for (int i = 0; i < 2000; i++) { int v = analogRead(34); if (v < lo) lo = v; if (v > hi2) hi2 = v; }
      ft8AddLog("[PIN34] high %d of 4000 reads, average %u mV, ADC min %d max %d", hi, (unsigned)(mv / 16), lo, hi2);
#endif
#if DIG_PIN_BCK >= 0
    } else if (action == "audio_in") {
      // Audio input: val=1 Si4732 digital I2S (needs the Si5351 reference + wires DCLK/DFS/DOUT), val=0 analog ADC; saved, restart
      audioDigitalSet(getParamStr("val").toInt() != 0);
      Serial.println("[AUDIO] input setting saved, restarting");
      delay(300);
      ESP.restart();
#endif
    } else if (action == "adc_auto") {
      ft8SetAdcAuto(getParamStr("val").toInt() != 0);
    } else if (action == "mode") {
      int m = getParamStr("mode").toInt();   // 0=FM 1=LSB 2=USB 3=AM 4=CW
      if (m >= 0 && m <= 4) {
        changeMode(m == 4 ? USB : (uint8_t)m, m == 4, false);
        prefsRequestSave(SAVE_ALL);
      }
    } else if (action == "dig_mode") {
      String v = getParamStr("val");
      int dm = v.length() == 1 && isDigit(v[0]) ? v[0] - '0' : -1;   // toInt() would read "" as FT8
#ifdef BOARD_V3S
      const int maxMode = FT8_DIG_WEFAX;
#else
      const int maxMode = FT8_DIG_OFF;
#endif
      if (dm >= 0 && dm <= maxMode) {
        changeDigitalMode((uint8_t)dm);
        prefsRequestSave(dm == FT8_DIG_OFF ? SAVE_SETTINGS : SAVE_ALL);
      }
#ifdef BOARD_V3S
    } else if (action == "wefax") {
      String v = getParamStr("val");
      if (v == "start") wefaxStart();
      else if (v == "stop") wefaxStop();
      else if (v == "clear") wefaxClear();
    } else if (action == "wefax_ppm") {
      String v = getParamStr("val");
      if (v.length()) wefaxSetPpm(v.toInt());
#endif
    } else if (action == "freq_unit") {
      String v = getParamStr("val");   // Display unit of the current band
      if (v == "auto") freqUnitSet(bandIdx, FREQ_UNIT_AUTO);
      else if (v == "khz") freqUnitSet(bandIdx, FREQ_UNIT_KHZ);
      else if (v == "mhz") freqUnitSet(bandIdx, FREQ_UNIT_MHZ);
      else if (v == "toggle") freqUnitToggle();
    } else if (action == "freq") {
      double f = getParamStr("freq").toDouble();
      String u = getParamStr("unit");
      u.toLowerCase();
      if (f > 0) {
        // Normalize frequency according to unit or smart range detection
        double khzVal = 0.0;
        if (u == "mhz") {
          khzVal = f * 1000.0;
        } else if (u == "khz") {
          khzVal = f;
        } else if (u == "hz") {
          khzVal = f / 1000.0;
        } else {
          // Auto-detect MHz vs kHz vs 0.01kHz dial digits (e.g. 2155000 -> 21550.00 kHz)
          if (f >= 64.0 && f <= 108.0) {
            khzVal = f * 1000.0; // FM MHz (64..108 MHz)
          } else if (f >= 0.15 && f <= 30.0) {
            khzVal = f * 1000.0; // HF/MW MHz (0.15..30.0 MHz)
          } else if (f >= HF_MIN_KHZ && f <= HF_MAX_KHZ) {
            khzVal = f;          // HF/MW kHz (150..30000 kHz)
          } else if (f >= FM_MIN_KHZ && f <= FM_MAX_KHZ) {
            khzVal = f;          // FM kHz (64000..108000 kHz)
          } else if (f > 30000.0 && f <= 300000.0) {
            khzVal = f / 10.0;
          } else if (f > 300000.0 && f <= 3000000.0) {
            khzVal = f / 100.0;  // e.g. 2155000 -> 21550.00 kHz
          } else if (f > 3000000.0 && f <= 30000000.0) {
            khzVal = f / 1000.0; // Hz -> kHz
          }
        }

        if ((khzVal >= FM_MIN_KHZ && khzVal <= FM_MAX_KHZ) || (khzVal >= HF_MIN_KHZ && khzVal <= HF_MAX_KHZ))
          netTuneHz((uint32_t)round(khzVal * 1000.0));
      }
    } else if (action == "tune") {
      int delta = getParamStr("delta").toInt();   // kHz
      if (currentMode == FM) {
        // FM is tuned in 10 kHz units; steps below 10 kHz move one unit. Clamp instead of wrapping.
        int units = delta / 10;
        if (!units && delta) units = delta > 0 ? 1 : -1;
        int f = (int)currentFrequency + units;
        const Band *band = getCurrentBand();
        if (f < band->minimumFreq) f = band->minimumFreq;
        if (f > band->maximumFreq) f = band->maximumFreq;
        updateFrequency(f, false);
        clearStationInfo();
      } else {
        int32_t newKhz = (int32_t)currentFrequency + delta;
        if (newKhz < HF_MIN_KHZ) newKhz = HF_MIN_KHZ;
        if (newKhz > HF_MAX_KHZ) newKhz = HF_MAX_KHZ;
        int16_t savedBfo = currentBFO;
        uint8_t keepMode = currentMode;
        bool wasDigital = ft8GetDigitalMode() != FT8_DIG_OFF;
        if (!isFreqInBand(getCurrentBand(), (uint16_t)newKhz)) {
          bool cw = keepMode == USB && getCurrentBand()->bandwidthIdx == 0;
          bandIdx = findBandForKhz((uint16_t)newKhz);
          bands[bandIdx].currentFreq = (uint16_t)newKhz;
          carryMode(bandIdx, keepMode, cw);
          selectBand(bandIdx, false);
        }
        updateFrequency((uint16_t)newKhz, false);
        if (isSSB() && savedBfo != 0) updateBFO(savedBfo, false);
        clearStationInfo();
        identifyFrequency(currentFrequency + currentBFO / 1000);
        // FT8/FT4 only on their dial frequencies: leaving one turns the decoder off
        if (isSSB()) webKeepDigital(wasDigital);
      }
      prefsRequestSave(SAVE_CUR_BAND);
    } else if (action == "bfo_step") {
      int delta = getParamStr("delta").toInt();
      if (isSSB()) {
        updateBFO(currentBFO + delta, true);
        prefsRequestSave(SAVE_CUR_BAND);
      }
    } else if (action == "bfo_reset") {
      if (isSSB()) {
        updateBFO(0, true);
        prefsRequestSave(SAVE_CUR_BAND);
      }
    } else if (action == "cal_offset") {
      // sb=usb|lsb, val=Hz: global SSB offset
      String sb = getParamStr("sb");
      String val = getParamStr("val");
      if ((sb == "usb" || sb == "lsb") && val.length()) {
        setSsbOffset(sb == "lsb", val.toInt());
        prefsRequestSave(SAVE_SETTINGS, true);
      }
    } else if (action == "bw") {
      int d = getParamStr("val").toInt();
      doBandwidth(d ? d : 1);
      prefsRequestSave(SAVE_CUR_BAND);
    } else if (action == "bw_set") {
      int idx = getParamStr("idx").toInt();
      if (idx >= 0 && idx <= 6) {
        bands[bandIdx].bandwidthIdx = (int8_t)idx;
        doBandwidth(0);
        prefsRequestSave(SAVE_CUR_BAND);
      }
    } else if (action == "agc") {
      int d = getParamStr("val").toInt();
      doAgc(d ? d : 1);
      prefsRequestSave(SAVE_SETTINGS);
    } else if (action == "agc_set") {
      int v = getParamStr("val").toInt();
      if (v < 0) v = 0;
      if (currentMode == FM) FmAgcIdx = (v > FM_AGC_MAX) ? FM_AGC_MAX : v;
      else if (isSSB()) SsbAgcIdx = (v > SSB_AGC_MAX) ? SSB_AGC_MAX : v;
      else AmAgcIdx = (v > AM_AGC_MAX) ? AM_AGC_MAX : v;
      doAgc(0);
      prefsRequestSave(SAVE_SETTINGS);
    } else if (action == "avc") {
      int d = getParamStr("val").toInt();
      doAvc(d ? d : 1);
      prefsRequestSave(SAVE_SETTINGS);
    } else if (action == "avc_set") {
      int v = (getParamStr("val").toInt() / 2) * 2;
      if (v < AVC_MIN) v = AVC_MIN;
      if (v > AVC_MAX) v = AVC_MAX;
      if (isSSB()) SsbAvcIdx = v;
      else AmAvcIdx = v;
      doAvc(0);
      prefsRequestSave(SAVE_SETTINGS);
    } else if (action == "softmute") {
      int v = getParamStr("val").toInt();
      if (v < 0) v = 0;
      if (v > SOFTMUTE_MAX) v = SOFTMUTE_MAX;
      if (isSSB()) SsbSoftMuteIdx = v;
      else AmSoftMuteIdx = v;
      doSoftMute(0);
      prefsRequestSave(SAVE_SETTINGS);
    } else if (action == "squelch") {
      int v = getParamStr("val").toInt();
      if (v < 0) v = 0;
      if (v > SQUELCH_MAX) v = SQUELCH_MAX;
      currentSquelch = (uint8_t)v;
      prefsRequestSave(SAVE_SETTINGS);
    } else if (action == "brt") {
      int v = getParamStr("val").toInt();
      if (v < BRT_MIN) v = BRT_MIN;
      if (v > BRT_MAX) v = BRT_MAX;
      currentBrt = (uint16_t)v;
      if (!screenDark()) ledcWrite(PIN_LCD_BL, currentBrt);
      prefsRequestSave(SAVE_SETTINGS);
    } else if (action == "power") {
      // One Power setting: val = on (or 1), off (or 0), or the idle seconds before it turns off.
      // Sleep has no "off now" here, the web could not wake the radio again
      String sw = getParamStr("sw"), val = getParamStr("val");
      int i = sw == "screen" ? POWER_SCREEN : sw == "wifi" ? POWER_WIFI : sw == "speaker" ? POWER_SPEAKER :
              sw == "sleep" ? POWER_SLEEP : -1;
      if (i >= 0) {
        int choice = val == "on" || val == "1" ? POWER_ON : val == "off" || val == "0" ? POWER_OFF_NOW : -1;
        for (int c = POWER_AFTER; choice < 0 && c < powerChoices(i); c++)
          if (val.toInt() == (long)powerDelay(i, c)) choice = c;
        if (choice >= 0 && !(i == POWER_SLEEP && choice == POWER_OFF_NOW)) powerSet(i, choice);
      }
    } else if (action == "sleeptimer") {
      // Minutes until the radio fades out and sleeps; 0 cancels
      String val = getParamStr("val");
      int v = val.toInt();
      if (val.length() && v >= 0 && v <= SLEEP_TIMER_MAX) sleepTimerSet(v);
    } else if (action == "lcdreset") {
      if (!screenDark()) displayOn();
    } else if (action == "utc_off") {
      // Minutes east of UTC; unknown values are ignored
      int v = getParamStr("val").toInt();
      if (v % 15 == 0 && setUTCOffset(v / 15)) prefsRequestSave(SAVE_SETTINGS);
    } else if (action == "theme") {
      int v = getParamStr("val").toInt();
      if (v >= 0 && v < getTotalThemes()) {
        themeIdx = (uint8_t)v;
        prefsRequestSave(SAVE_SETTINGS);
      } else {
        themeIdx = (themeIdx + 1) % getTotalThemes();
        prefsRequestSave(SAVE_SETTINGS);
      }
    } else if (action == "seek") {
      int dir = getParamStr("dir").toInt();
      webBtnEvent = (dir < 0) ? 5 : 4;
    } else if (action == "enc") {
      String type = getParamStr("type");
      perfInput();
      if (type == "rot") {
        int d = getParamStr("dir").toInt();
        webEncDelta = (int16_t)(d ? d : 1);
      } else if (type == "click") {
        webBtnEvent = 1;
      } else if (type == "short") {
        webBtnEvent = 2;
      } else if (type == "long") {
        webBtnEvent = 3;
      }
    } else if (action == "bookmark_tune") {
      int slot = getParamStr("slot").toInt();
      if (slot >= 0 && slot < getTotalMemories() && memories[slot].freq) {
        tuneToMemory(&memories[slot]);
        prefsRequestSave(SAVE_ALL);
      }
    } else if (action == "bookmark_save") {
      saveWebMemory(getParamStr("name"), getParamStr("slot"), getParamStr("hz"),
                    getParamStr("mode"), getParamStr("band"), getParamStr("bw_idx"), getParamStr("over") == "1");
    } else if (action == "bookmark_del") {
      int slot = getParamStr("slot").toInt();
      if (slot >= 0 && slot < getTotalMemories()) {
        memoryDelete(slot);
      }
    } else if (action == "preset_reset_all") {
      presetOverrideResetAll();
    } else if (action.startsWith("preset_")) {
      int id = getParamStr("id").toInt();
      int idx = id > 0 && id <= UINT16_MAX ? builtinPresetFind(id) : -1;
      if (idx < 0) return;
      if (action == "preset_tune") {
        if (presetTune(idx)) prefsRequestSave(SAVE_ALL);
      }
      else if (action == "preset_save")
        savePreset(idx, getParamStr("name"), getParamStr("hz"), getParamStr("mode"), getParamStr("bw_idx"));
      else if (action == "preset_del") presetDelete(idx);
      else if (action == "preset_reset") presetOverrideReset(id);
#if !defined(BOARD_V3S)
    } else if (action == "lcd_layout") {
      int lay = getParamStr("val").toInt();
      if (lay >= 0 && lay <= UI_FT8) {
        uiLayoutIdx = (uint8_t)lay;
        prefsRequestSave(SAVE_SETTINGS);
      }
#endif
    } else if (action == "view") {
      uiLayoutIdx = UI_FT8;
      ft8SetViewMode((uint8_t)getParamStr("mode").toInt());
      prefsRequestSave(SAVE_SETTINGS);
#if !defined(BOARD_V3S)
    } else if (action == "view_toggle") {
      uiLayoutIdx = (uiLayoutIdx + 1) % (UI_FT8 + 1);
      prefsRequestSave(SAVE_SETTINGS);
#endif
    } else if (action == "clear_traffic") {
      ft8ClearTraffic();
    } else if (action == "mute") {
#if defined(BOARD_V3S)
      // A mute set with the knob is released first
      if (muteOn(MUTE_MAIN)) muteOn(MUTE_MAIN, false);
      else
#endif
      ft8ToggleSpeakerMute();
    } else if (action == "decode") {
      ft8RequestTestDecode();
    } else if (action == "sync") {
      ft8SyncSlotManual();
    } else if (action == "band") {
      int bId = getParamStr("id").toInt();
      if (bId >= 0 && bId < getTotalBands()) {
        changeBand(bId, false);
        prefsRequestSave(SAVE_ALL);
      }
    }
}

// Execute queued web control actions (called from loop())
static void processControlQueue()
{
  while (controlMutex) {
    ControlRequest cr;
    xSemaphoreTake(controlMutex, portMAX_DELAY);
    bool have = controlTail != controlHead;
    if (have) {
      cr = controlQueue[controlTail];
      controlTail = (controlTail + 1) % CONTROL_QUEUE_SIZE;
    }
    xSemaphoreGive(controlMutex);
    if (!have) break;
    runControlAction(cr);
    controlDone++;
    ft8RequestRedraw();
  }
}

//
// Response for a fixed in-memory buffer that only advances by the bytes the
// TCP stack accepted. ESPAsyncWebServer's own byte-buffer response ignores a
// failed tcp_write (ERR_MEM under low heap) and silently drops a whole 2920
// byte chunk, which corrupts the gzipped page and larger API payloads.
// A stalled send is retried from the next ACK or the ~500 ms client poll.
// The body is queued by reference (it lives in flash for good), so lwIP keeps no heap copy of
// the unacknowledged bytes; only the headers are copied.
//
#define FLASH_RESP_MAX_IN_FLIGHT 2920
#define FLASH_RESP_MAX_ACTIVE    1      // more at once gets a 503: each holds a request and a TCP send window

// The records of /api/presets: the memories in slot order, then the
// built-in presets that are not saved as a memory
class PresetList
{
  public:
    // The next bytes of the JSON array, 0 at its end
    size_t read(uint8_t *buf, size_t maxLen)
    {
      size_t done = 0;
      while (done < maxLen)
      {
        if (sent == len && !fill()) break;
        size_t n = min(maxLen - done, (size_t)(len - sent));
        memcpy(buf + done, text + sent, n);
        done += n;
        sent += n;
      }
      return done;
    }

  private:
    char text[768];   // A long note fits
    int next = 0, len = 0, sent = 0;
    bool opened = false, closed = false, first = true;

    void print(const Preset &p, int slot)
    {
      char name[PRESET_NAME_LEN];
      presetCopyName(name, sizeof(name), p.name);
      jsonBlank(name);
      uint8_t m = p.mode < getTotalModes() ? p.mode : USB;
      uint8_t b = p.band < getTotalBands() ? p.band : 1;
      char freq[16];   // As the LCD shows it
      memListFreq(freq, sizeof(freq), p.freqHz, m, b);
      len = snprintf(text, sizeof(text),
        "%s{\"name\":\"%s\",\"freq\":\"%s\",\"unit\":\"%s\",\"freq_hz\":%lu,\"band_id\":%u,\"band\":\"%s\",\"mode_id\":%u,\"mode\":\"%s\","
        "\"dig\":\"%s\",\"bw\":%d,\"cat\":\"%s\",\"builtin\":%s,\"slot\":%d,"
        "\"id\":%u,\"edited\":%s,\"deleted\":%s,\"note\":\"%s\"}",
        first ? "" : ",", name, freq, memListUnit(p.freqHz, b), (unsigned long)p.freqHz, b, bands[b].bandName, m, bandModeDesc[m],
        p.dig == FT8_DIG_FT8 ? "FT8" : p.dig == FT8_DIG_FT4 ? "FT4" :
#if defined(BOARD_V3S)
        p.dig == FT8_DIG_NAVTEX ? "NAVTEX" : p.dig == FT8_DIG_RTTY ? "RTTY" : p.dig == FT8_DIG_SSTV ? "SSTV" : p.dig == FT8_DIG_CW ? "CWD" :
        p.dig == FT8_DIG_WEFAX ? "WEFAX" :
#endif
        "", p.bwIdx,
        presetCategoryName[p.category], slot < 0 ? "true" : "false", slot,
        slot < 0 ? p.id : 0, p.flags & PRESET_EDITED ? "true" : "false",
        p.flags & PRESET_DELETED ? "true" : "false", p.note ? p.note : "");
      len = min(len, (int)sizeof(text) - 1);
      first = false;
    }

    // Puts the next piece in text[], false when there is none left
    bool fill()
    {
      sent = len = 0;
      if (!opened) { opened = true; text[0] = '['; len = 1; return true; }
      Preset p;
      int slots = getTotalMemories();
      while (next < slots)
      {
        int i = next++;
        if (!memories[i].freq) continue;
        memoryName(i, p.name, sizeof(p.name));
        const MemoryExtra *x = memoryExtra(i);
        p.freqHz = memories[i].freq;
        p.band = memories[i].band;
        p.mode = memories[i].mode;
        p.dig = x && x->dig ? x->dig - 1 : FT8_DIG_OFF;
        p.bwIdx = x ? x->bwIdx : -1;
        p.category = PRESET_MEMORY;
        p.id = 0;
        p.flags = 0;
        p.note = NULL;
        print(p, i);
        return true;
      }
      while (next - slots < builtinPresetCount())
      {
        builtinPreset(next++ - slots, &p);
        if (presetShadowed(p)) continue;
        print(p, -1);
        return true;
      }
      if (closed) return false;
      closed = true;
      text[0] = ']';
      len = 1;
      return true;
    }
};

class FlashResponse : public AsyncWebServerResponse
{
  public:
    // owned: data is a malloc'd per-request copy, freed with the response
    FlashResponse(int code, const char *type, const uint8_t *data, size_t len, bool owned = false)
      : _data(data), _owned(owned)
    {
      _code = code;
      _contentType = type;
      _contentLength = len;
      addHeader("Connection", "close", false);
      flashRespActive++;
    }
    ~FlashResponse()
    {
      if (_owned) free((void *)_data);
      flashRespActive--;
    }

    bool _sourceValid() const override { return true; }

    void _respond(AsyncWebServerRequest *request) override
    {
      _assembleHead(_head, request->version());
      _state = RESPONSE_HEADERS;
      _ack(request, 0, 0);
    }

    size_t _ack(AsyncWebServerRequest *request, size_t len, uint32_t time) override
    {
      (void)time;
      _ackedLength += len;
      AsyncClient *client = request->client();
      size_t queued = 0;

      while (_state == RESPONSE_HEADERS || _state == RESPONSE_CONTENT) {
        const char *src;
        size_t left;
        if (_state == RESPONSE_HEADERS) {
          src = _head.c_str() + _headSent;
          left = _head.length() - _headSent;
        } else {
          src = (const char *)_data + _sentLength;
          left = _contentLength - _sentLength;
        }
        if (!left) {
          if (_state == RESPONSE_HEADERS) { _head = String(); _state = RESPONSE_CONTENT; }
          else _state = RESPONSE_WAIT_ACK;
          continue;
        }
        // Keep at most 2 segments in flight: lwIP copies queued data into heap
        // pbufs and this board has no PSRAM, so a full send window starves Wi-Fi
        size_t inFlight = _writtenLength - _ackedLength;
        if (inFlight >= FLASH_RESP_MAX_IN_FLIGHT) break;
        if (left > FLASH_RESP_MAX_IN_FLIGHT - inFlight) left = FLASH_RESP_MAX_IN_FLIGHT - inFlight;
        // Heap data is copied as well: lwIP may still hold it when a dropped request frees it
        size_t n = client->add(src, left, _state == RESPONSE_HEADERS || _owned ? ASYNC_WRITE_FLAG_COPY : 0);
        if (!n) break;
        if (_state == RESPONSE_HEADERS) _headSent += n; else _sentLength += n;
        _writtenLength += n;
        queued += n;
      }
      if (queued) client->send();

      if (_state == RESPONSE_WAIT_ACK && _ackedLength >= _writtenLength) _state = RESPONSE_END;
      return queued;
    }

  private:
    const uint8_t *_data;
    bool _owned;
    String _head;
    size_t _headSent = 0;
};


// 503 that a page reloads by itself (meta refresh) and a fetch() retries (Retry-After)
static void sendBusy(AsyncWebServerRequest *request)
{
  netBusy++;
  AsyncWebServerResponse *response = request->beginResponse(503, "text/html",
    "<meta http-equiv=refresh content=2>Radio busy, retrying...");
  response->addHeader("Retry-After", "2");
  request->send(response);
}

static void sendFlashGz(AsyncWebServerRequest *request, const char *type, const uint8_t *data, size_t len,
                        const char *etag)
{
  AsyncWebServerResponse *response;
  if (request->hasHeader("If-None-Match") && request->header("If-None-Match") == etag) {
    response = request->beginResponse(304);
  } else if (flashRespActive >= FLASH_RESP_MAX_ACTIVE) {
    // Busy: a page reloads itself, a fetch() retries
    sendBusy(request);
    return;
  } else {
    response = new FlashResponse(200, type, data, len);
    response->addHeader("Content-Encoding", "gzip");
  }
  response->addHeader("ETag", etag);
  response->addHeader("Cache-Control", "no-cache");
  request->send(response);
}

// A Power setting for the web: 0 = on, -1 = off now, else the idle seconds
static int powerWebValue(uint8_t item)
{
  uint8_t c = powerCfg[item];
  return c == POWER_ON ? 0 : c == POWER_OFF_NOW ? -1 : (int)powerDelay(item, c);
}

//
// Radio status JSON for /api/status and the /ws push (callers own the buffer: two tasks build it)
//
static int buildStatusJson(char *json, size_t cap)
{
  char freqStr[24];
  const char *unit = "kHz";
  if (currentMode == FM) {
    snprintf(freqStr, sizeof(freqStr), "%.2f", currentFrequency / 100.0f);
    unit = "MHz";
  } else {
    double fKhz = (double)currentFrequency + (double)currentBFO / 1000.0;
    snprintf(freqStr, sizeof(freqStr), "%.2f", fKhz);
  }

  int cal = ssbOffsetHz();
  bool isAp = (WiFi.status() != WL_CONNECTED);
  String ip = isAp ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
  String ssid = isAp ? String(apSSID) : WiFi.SSID();
  int8_t curAvc = isSSB() ? SsbAvcIdx : AmAvcIdx;
  int8_t curSm = isSSB() ? SsbSoftMuteIdx : AmSoftMuteIdx;
  bool isStereo = (currentMode == FM) && rx.getCurrentPilot();
  const char *tStr = clockGet();
  if (!tStr) tStr = "--:--";

  char stName[40], rdsTxt[64], cleanSsid[40];
  jsonCopyClean(stName, getStationName(), sizeof(stName));
  jsonCopyClean(rdsTxt, getRadioText(), sizeof(rdsTxt));
  jsonCopyClean(cleanSsid, ssid.c_str(), sizeof(cleanSsid));

  uint32_t adcSlot, adcSlotRaw;
  uint16_t adcSlotTail;
  ft8GetAdcClock(&adcSlot, &adcSlotRaw, &adcSlotTail);
  uint32_t adcSamples, adcBad, adcSpikes;
  ft8GetAdcCounters(&adcSamples, &adcBad, &adcSpikes);
  int adcMean, adcMin, adcMax;
  ft8GetAdcLevels(&adcMean, &adcMin, &adcMax);

  char unitMap[33];   // Unit choice per band: 0 default, 1 kHz, 2 MHz
  int bandCount = min(getTotalBands(), (int)sizeof(unitMap) - 1);
  for (int i = 0; i < bandCount; i++) unitMap[i] = '0' + freqUnitChoice(i);
  unitMap[bandCount] = '\0';

  char scanRev[24] = "";
#if defined(BOARD_V3S)
  snprintf(scanRev, sizeof(scanRev), ",\"scan_rev\":%lu", (unsigned long)bandScanInfo().rev);
#endif

  int len = snprintf(json, cap,
    "{\"freq_khz\":\"%s\",\"raw_freq\":%u,\"unit\":\"%s\",\"band\":\"%s\",\"band_id\":%d,"
    "\"band_min\":%u,\"band_max\":%u,"
    "\"mode\":\"%s\",\"mode_id\":%u,\"dig_mode\":%u,\"bfo\":%d,\"cal\":%d,\"usb_offset\":%d,\"lsb_offset\":%d,"
    "\"bw\":\"%s\",\"bw_idx\":%d,"
    "\"agc\":%d,\"att_db\":%d,\"avc\":%d,\"softmute\":%d,\"squelch\":%u,"
    "\"rssi\":%u,\"snr\":%u,\"s_level\":%d,\"stereo\":%s,"
    "\"station\":\"%s\",\"rds_text\":\"%s\",\"local_time\":\"%s\",\"utc_off\":%d,\"vbat\":%.2f,"
    "\"brt\":%u,\"screen_on\":%s,\"wifi_on\":%s,\"speaker_on\":%s,\"theme\":%u,\"theme_name\":\"%s\",\"cmd\":%u,"
    "\"lcd_layout\":%u,\"lcd_view\":%u,\"is_ap\":%s,\"ip\":\"%s\",\"ssid\":\"%s\","
    "\"synced\":%s,\"sync_src\":\"%s\",\"slot\":%u,\"decoding\":%s,"
    "\"last_duration_ms\":%lu,\"volume\":%u,\"mute\":%s,\"web_audio\":%s,"
    "\"adc_auto\":%s,\"rx_ppm\":%.1f,\"audio_level\":%u,\"heap_free\":%u,\"heap_largest\":%u,\"heap_min\":%u,\"msg_count\":%lu,"
    "\"adc_slot\":%lu,\"adc_slot_raw\":%lu,\"adc_slot_tail\":%u,\"dig_want\":%s,\"dig_run\":%s,\"dig_frames\":%lu,\"dig_peak\":%d,\"adc_samples\":%lu,\"adc_bad\":%lu,\"adc_spikes\":%lu,\"adc_raw\":[%d,%d,%d],\"tx\":%s,\"adc_pin\":%d,\"dig_ok\":%s,\"wa_pause\":%s,\"sleep\":%s,\"seek_sched\":%s,\"ctl_done\":%lu,\"mhz\":%s,\"unit_map\":\"%s\",\"mem_rev\":%lu,\"power_cfg\":[%d,%d,%d,%d],\"sleep_timer\":%u,\"sleep_left\":%lu%s}",
    freqStr, (unsigned int)currentFrequency, unit, getCurrentBand()->bandName, bandIdx,
    (unsigned int)getCurrentBand()->minimumFreq, (unsigned int)getCurrentBand()->maximumFreq,
    ft8GetDisplayModeDesc(), (unsigned int)currentMode, (unsigned int)ft8GetDigitalMode(), (int)currentBFO, cal, (int)usbOffsetHz, (int)lsbOffsetHz,
    getCurrentBandwidth()->desc, (int)bands[bandIdx].bandwidthIdx,
    (int)agcIdx, (int)agcNdx, (int)curAvc, (int)curSm, (unsigned int)currentSquelch,
    rssi, snr, getStrength(rssi), isStereo ? "true" : "false",
    stName, rdsTxt, tStr, getCurrentUTCOffset() * 15, batteryMonitor(),
    (unsigned int)currentBrt, powerScreenOn ? "true" : "false", powerWifiOn ? "true" : "false", powerSpeakerOn ? "true" : "false", (unsigned int)themeIdx, TH.name, (unsigned int)currentCmd,
    (unsigned int)uiLayoutIdx, ft8GetViewMode(), isAp ? "true" : "false", ip.c_str(), cleanSsid,
    clockAvailable() ? "true" : "false", ntpIsAvailable() ? "NTP" : "Manual",
    ft8GetCurrentSlotSecond(), ft8IsDecodingNow() ? "true" : "false",
    (unsigned long)ft8GetLastDurationMs(), ft8GetDigitalMode() != FT8_DIG_OFF ? ft8GetAdcVolume() : volume,
#if defined(BOARD_V3S)
    muteOn(MUTE_MAIN) || ft8IsSpeakerMuted() ? "true" : "false",
#else
    ft8IsSpeakerMuted() ? "true" : "false",
#endif
    ft8WebAudioActive() ? "true" : "false",
    ft8GetAdcAuto() ? "true" : "false", ssbPpmCal10 / 10.0f,
    ft8GetAudioLevel(), (unsigned int)heap_caps_get_free_size(MALLOC_CAP_8BIT),
    (unsigned int)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), (unsigned int)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT),
    (unsigned long)ft8GetTotalDecoded(),
    (unsigned long)adcSlot, (unsigned long)adcSlotRaw, (unsigned int)adcSlotTail,
    audioDigitalWanted() ? "true" : "false", audioDigitalRunning() ? "true" : "false",
    (unsigned long)audioDigitalFrames(), audioDigitalPeak(true),
    (unsigned long)adcSamples, (unsigned long)adcBad, (unsigned long)adcSpikes, adcMean, adcMin, adcMax,
    HAS_TX ? "true" : "false", (int)FT8_ADC_PIN, DIG_PIN_BCK >= 0 ? "true" : "false",
    FT8_WEB_AUDIO_BORROWS ? "true" : "false", sleepOn() ? "true" : "false",
    seekMode(false) == SEEK_SCHEDULE ? "true" : "false", (unsigned long)controlDone,
    freqUnitMhz() ? "true" : "false", unitMap,
    (unsigned long)memListRevision(),
    powerWebValue(POWER_SCREEN), powerWebValue(POWER_WIFI), powerWebValue(POWER_SPEAKER), powerWebValue(POWER_SLEEP),
    (unsigned int)sleepTimerMinutes(), (unsigned long)sleepTimerLeftSeconds(), scanRev
  );
  if (len < 0) len = 0;
  if (len >= (int)cap) len = cap - 1;
  return len;
}

//
// /ws WebSocket: page bookkeeping (AsyncTCP task) and sending (loop task)
//
//
// Remote visitors are not told the network name or the addresses
//

// Empties the "ip" and "ssid" values of a status JSON in place, returns the new length
// (the SSID is cleaned of quotes and backslashes, so the next quote ends a value)
static int jsonHideNetwork(char *json, int len)
{
  static const char *const keys[] = { "\"ip\":\"", "\"ssid\":\"" };
  for (const char *key : keys) {
    char *value = strstr(json, key);
    if (!value) continue;
    value += strlen(key);
    char *end = strchr(value, '"');
    if (!end) continue;
    memmove(value, end, json + len + 1 - end);
    len -= end - value;
  }
  return len;
}

// A log line that names the network or carries an IPv4 address. The log ring cuts long lines but
// never wraps them, so the line that holds a name or address also starts with these words
static bool logLineHasNetwork(const char *line)
{
  static const char *const words[] = { "[WiFi]", "[NET]", "Wi-Fi", "WiFi", "Hotspot" };
  for (const char *word : words)
    if (strstr(line, word)) return true;
  if (!strncmp(line, "  - '", 5)) return true;   // scan results
  for (const char *p = line; *p; p++) {
    unsigned a, b, c, d;
    if (isdigit((unsigned char)*p) && sscanf(p, "%3u.%3u.%3u.%3u", &a, &b, &c, &d) == 4) return true;
  }
  return false;
}

int netWebClients()
{
  int count = 0;
  portENTER_CRITICAL(&wsMux);
  for (int i = 0; i < WS_MAX_PAGES; i++)
    if (wsPages[i].id) count++;
  portEXIT_CRITICAL(&wsMux);
  return count;
}

static void wsOnEvent(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type,
                      void *arg, uint8_t *data, size_t len)
{
  if (type == WS_EVT_CONNECT) {
    bool added = false;
    // arg is the upgrade request; it has handed its connection to the client, so check the peer there
    bool remote = webIsRemote((AsyncWebServerRequest *)arg) ||
                  (client->client() && client->client()->remoteIP() == TUNNEL_HOST);
    portENTER_CRITICAL(&wsMux);
    for (int i = 0; i < WS_MAX_PAGES && !added; i++) {
      if (!wsPages[i].id) {
        uint32_t head = webLogHead();
        uint32_t wf = ft8GetWebWaterfallRowCount();
        // Replay the recent log lines and the whole waterfall (each tick clamps to what the radio keeps)
        wsPages[i] = { client->id(), client, false, remote, head > WEBLOG_LINES ? head - WEBLOG_LINES : 0, wf > 200 ? wf - 200 : 0 };
        added = true;
      }
    }
    portEXIT_CRITICAL(&wsMux);
    Serial.printf("[WS] +%u %s (heap %u, largest %u)\r\n", (unsigned)client->id(), added ? "page" : "refused: too many pages",
                  heap_caps_get_free_size(MALLOC_CAP_8BIT), heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    if (!added) client->close(1013, "too many pages");
  } else if (type == WS_EVT_DISCONNECT) {
    Serial.printf("[WS] -%u\r\n", (unsigned)client->id());
    bool locked = xSemaphoreTakeRecursive(wsObjLock, pdMS_TO_TICKS(WS_LOCK_WAIT_MS)) == pdTRUE;
    portENTER_CRITICAL(&wsMux);
    for (int i = 0; i < WS_MAX_PAGES; i++)
      if (wsPages[i].id == client->id()) wsPages[i].id = 0;
    portEXIT_CRITICAL(&wsMux);
    if (locked) xSemaphoreGiveRecursive(wsObjLock);
  } else if (type == WS_EVT_ERROR) {
    Serial.printf("[WS] err %u\r\n", (unsigned)client->id());
  } else if (type == WS_EVT_DATA) {
    AwsFrameInfo *info = (AwsFrameInfo *)arg;
    if (info->final && info->index == 0 && info->len == len && info->opcode == WS_TEXT && len >= 7 &&
        !memcmp(data, "audio=", 6)) {
      bool on = data[6] == '1';
      portENTER_CRITICAL(&wsMux);
      for (int i = 0; i < WS_MAX_PAGES; i++)
        if (wsPages[i].id == client->id()) wsPages[i].audio = on;
      portEXIT_CRITICAL(&wsMux);
    }
  }
}


// Client of page i if it is still the same connected one, else NULL. Call with a WsGuard held, and again
// after every send: a send can close and destroy the client.
static AsyncWebSocketClient *wsLive(int i, uint32_t id)
{
  portENTER_CRITICAL(&wsMux);
  AsyncWebSocketClient *c = (id && wsPages[i].id == id) ? wsPages[i].client : NULL;
  portEXIT_CRITICAL(&wsMux);
  return c && c->status() == WS_CONNECTED ? c : NULL;
}

static void wsSendAudio(const WsPage *pages, uint32_t now)
{
  static uint32_t lastAudioMs = 0;
  static bool wasAudio = false;
  // Audio: every 200 ms, the samples since the last send to every listening page.
  // A page whose send queue is backed up skips a chunk (it sees the gap and rebuffers).
  bool anyAudio = false;
  for (int i = 0; i < WS_MAX_PAGES; i++) anyAudio |= pages[i].id && pages[i].audio;
  if (!anyAudio) wasAudio = false;
  if (anyAudio && now - lastAudioMs >= 200) {
    if (wasAudio && now - lastAudioMs > wsAudGapMaxMs) wsAudGapMaxMs = now - lastAudioMs;
    lastAudioMs = now;
    uint32_t count = 0;
    uint32_t start = ft8WebAudioBegin(wsAudSeq, &count);   // also keeps web audio switched on
    uint32_t skip = (wasAudio && (int32_t)(start - wsAudSeq) > 0) ? start - wsAudSeq : 0;
    wasAudio = true;
    if (count > WS_AUDIO_MAX) {
      skip += count - WS_AUDIO_MAX;
      start += count - WS_AUDIO_MAX;
      count = WS_AUDIO_MAX;
    }
    if (count && wsHeapOk(5 + count)) {
      auto buf = std::make_shared<std::vector<uint8_t>>(5 + count);
      uint8_t *b = buf->data();
      b[0] = 'A'; b[1] = start; b[2] = start >> 8; b[3] = start >> 16; b[4] = start >> 24;
      ft8WebAudioCopy(b + 5, start, count);
      bool sent = false;
      for (int i = 0; i < WS_MAX_PAGES; i++) {
        if (!pages[i].id || !pages[i].audio) continue;
        WsGuard guard;
        AsyncWebSocketClient *c = wsLive(i, pages[i].id);
        if (c && c->canSend() && c->queueLen() < 4) { c->binary(buf); sent = true; }
      }
#ifdef BOARD_V3S
      if (sent) {                            // nothing could take it: send the backlog next time
        wsAudSeq = start + count;
        wsAudSkipped += skip;
      }
#else
      (void)sent;
      wsAudSeq = start + count;
      wsAudSkipped += skip;
#endif
    }
  }
}

#ifdef BOARD_V3S
void netPumpAudio()
{
  if (!ws.count()) return;
  WsPage pages[WS_MAX_PAGES];
  portENTER_CRITICAL(&wsMux);
  memcpy(pages, wsPages, sizeof(pages));
  portEXIT_CRITICAL(&wsMux);
  wsSendAudio(pages, millis());
}
#endif

static void wsTick()
{
  static uint32_t lastLogMs = 0, lastCleanMs = 0, lastStatusMs = 0;
  uint32_t now = millis();
  if (!ws.count()) return;

  if (now - lastCleanMs >= 1000) {
    lastCleanMs = now;
    ws.cleanupClients(WS_MAX_PAGES);
  }

  WsPage pages[WS_MAX_PAGES];
  portENTER_CRITICAL(&wsMux);
  memcpy(pages, wsPages, sizeof(pages));
  portEXIT_CRITICAL(&wsMux);

  wsSendAudio(pages, now);

  // Status JSON and new waterfall rows, every 500 ms
  if (now - lastStatusMs >= 500) {
    lastStatusMs = now;
    static char json[1568];
    int len = buildStatusJson(json, sizeof(json));
    // The status frame doubles as the page's heartbeat: a page that misses it falls back to HTTP polling,
    // which costs far more heap than the frame. So it gets a much lower reserve than the waterfall, and a
    // one-byte '.' heartbeat goes out when even that does not fit
    bool statusOk = wsHeapOk(len, WS_HEAP_RESERVE_STATUS, WS_SLACK_STATUS);
    static std::shared_ptr<std::vector<uint8_t>> beat;
    if (!statusOk && !beat && wsHeapOk(1, 1500, 128)) beat = std::make_shared<std::vector<uint8_t>>(1, (uint8_t)'.');
    // (without statusOk only the rows/logs below go out)
    std::shared_ptr<std::vector<uint8_t>> status, remoteStatus;
    if (statusOk) {
      bool local = false, remote = false;
      for (int i = 0; i < WS_MAX_PAGES; i++)
        if (pages[i].id) (pages[i].remote ? remote : local) = true;
      if (local) status = std::make_shared<std::vector<uint8_t>>((uint8_t *)json, (uint8_t *)json + len);
      if (remote && (!local || wsHeapOk(len, WS_HEAP_RESERVE_STATUS, WS_SLACK_STATUS))) {
        int hidden = jsonHideNetwork(json, len);   // after the local copy was taken
        remoteStatus = std::make_shared<std::vector<uint8_t>>((uint8_t *)json, (uint8_t *)json + hidden);
      }
    }
    uint32_t wfHead = ft8GetWebWaterfallRowCount();
    const uint8_t *wf = ft8GetWebWaterfallBuffer();
    for (int i = 0; i < WS_MAX_PAGES; i++) {
      if (!pages[i].id) continue;
      WsGuard guard;
      AsyncWebSocketClient *c = wsLive(i, pages[i].id);
      // A page whose queue does not drain for WS_STALL_MS is gone (or on a dead link): its queued
      // frames and pcb would sit in heap through the TCP retransmit timeouts, so reset it
      static uint32_t stallId[WS_MAX_PAGES], stallAt[WS_MAX_PAGES];
      if (c && c->queueLen() > 0) {
        if (stallId[i] != pages[i].id) { stallId[i] = pages[i].id; stallAt[i] = now; }
        else if (now - stallAt[i] > WS_STALL_MS) {
          Serial.printf("[NET] ws page %u stalled (queue %u): reset\r\n", (unsigned)pages[i].id, (unsigned)c->queueLen());
          if (AsyncClient *tcp = c->client()) tcp->abort();
          continue;
        }
      } else stallId[i] = 0;
      if (!c || !c->canSend() || c->queueLen() > 0) continue;   // still sending the last tick: it gets the next one
      const auto &frame = pages[i].remote ? remoteStatus : status;
      if (frame) c->text(frame);
      else if (beat) c->text(beat);
      if (!(c = wsLive(i, pages[i].id))) continue;
      // A page gets one kind of waterfall rows, history included, so it never changes its look: the
      // full-resolution ones while that option is on, else the 120-column ones
      bool hiRes = ft8HiResOn();
      uint32_t kept = hiRes ? ft8GetHiResCount() : 36;
      uint32_t behind = wfHead - pages[i].wfSeq;
      if (behind > kept) behind = kept;
      uint32_t rowsMax = hiRes ? WS_HR_ROWS_MAX : WS_WF_ROWS_MAX;
      uint32_t rows = behind > rowsMax ? rowsMax : behind;
      if (!optionWebWaterfall()) rows = 0;   // switched off in Options
      uint16_t hb = ft8GetHiResBins();
      size_t rowBytes = hiRes ? 2 + (hb + 1) / 2 : 120, head = hiRes ? 4 : 2;
      // Fewer rows when the largest block is small instead of none; the page catches up on later ticks
      while (rows && !wsHeapOk(head + rows * rowBytes, WS_HEAP_RESERVE_LIVE, WS_SLACK_LIVE)) rows = rows > 1 ? rows / 2 : 0;
      if (rows) {
        auto buf = std::make_shared<std::vector<uint8_t>>(head + rows * rowBytes);
        uint8_t *p = buf->data();
        if (hiRes) {
          p[0] = 'H'; p[1] = hb & 0xFF; p[2] = hb >> 8; p[3] = (uint8_t)rows;
          uint32_t first = wfHead - behind;   // oldest pending row
          for (uint32_t r = 0; r < rows; r++) {
            uint8_t *dst = p + head + r * rowBytes;
            memcpy(dst, ft8GetHiResMeta(first + r), 2);
            memcpy(dst + 2, ft8GetHiResRow(first + r), rowBytes - 2);
          }
        } else {
          p[0] = 'W'; p[1] = (uint8_t)rows;
          memcpy(p + head, wf + (behind - rows) * 120, rows * 120);   // oldest pending rows first
        }
        if ((c = wsLive(i, pages[i].id))) c->binary(buf);
      }
      if (rows) {
        portENTER_CRITICAL(&wsMux);
        if (wsPages[i].id == pages[i].id) wsPages[i].wfSeq = wfHead - (behind - rows);
        portEXIT_CRITICAL(&wsMux);
      }
    }
  }

  // Logs: a few new lines per page every 100 ms
  if (now - lastLogMs >= 100) {
    lastLogMs = now;
    uint32_t head = webLogHead();
    char line[WEBLOG_LINE_LEN];
    for (int i = 0; i < WS_MAX_PAGES; i++) {
      if (!pages[i].id || pages[i].logSeq == head) continue;
      WsGuard guard;
      AsyncWebSocketClient *c = wsLive(i, pages[i].id);
      if (!c) continue;
      uint32_t seq = pages[i].logSeq;
      if (head - seq > WEBLOG_LINES) seq = head - WEBLOG_LINES;   // fell behind: skip the lost lines
      for (int n = 0; n < 4 && seq != head && (c = wsLive(i, pages[i].id)) && c->canSend() && c->queueLen() < 2; n++, seq++)
        if (wsHeapOk(WEBLOG_LINE_LEN) && webLogGet(seq, line, sizeof(line)) &&
            !(pages[i].remote && logLineHasNetwork(line))) c->text(line);
      portENTER_CRITICAL(&wsMux);
      if (wsPages[i].id == pages[i].id) wsPages[i].logSeq = seq;
      portEXIT_CRITICAL(&wsMux);
    }
  }
}

//
// Initialize internal web server with full FT8 + Multi-WiFi APIs
//
static void webInit()
{
  if (webServerStarted) return;
  webServerStarted = true;
  if (!controlMutex) controlMutex = xSemaphoreCreateMutex();
  if (!wsObjLock) wsObjLock = xSemaphoreCreateRecursiveMutex();

  // Low on heap: refuse at once (the page retries) rather than crash half-way through a response
  server.addMiddleware([] (AsyncWebServerRequest *request, ArMiddlewareNext next) {
    powerNetActivity();   // holds the Wi-Fi off timer back
    // During an install only its progress is served
    if (updInstalling() && request->url() != "/api/update" && request->url() != "/api/ota") {
      sendBusy(request);
      return;
    }
    if (heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < HTTP_MIN_BLOCK) {
      sendBusy(request);
      return;
    }
    // An upload is received before this runs, so /api/ota also checks while receiving
    if (webIsRemote(request) && !remoteRequestAllowed(request)) {
      request->send(403, "application/json", "{\"ok\":false,\"error\":\"local network only\"}");
      return;
    }
    next();
  });

  // Main Web UI page and the world map for the station map (Natural Earth 1:110m SVG):
  // pre-gzipped in flash (zero heap copy), revalidated by ETag
  server.on("/", HTTP_GET, [] (AsyncWebServerRequest *request) {
    sendFlashGz(request, "text/html; charset=utf-8", WEBUI_HTML_GZ, WEBUI_HTML_GZ_LEN, WEBUI_ETAG);
  });
  server.on("/map.svg", HTTP_GET, [] (AsyncWebServerRequest *request) {
    sendFlashGz(request, "image/svg+xml", WORLDMAP_SVG_GZ, WORLDMAP_SVG_GZ_LEN, WORLDMAP_ETAG);
  });

  // Device settings page (Wi-Fi, web login)
  server.on("/config", HTTP_ANY, [] (AsyncWebServerRequest *request) {
    if(!webLoginOk(request)) return request->requestAuthentication();
    request->send(200, "text/html; charset=utf-8", webConfigPage());
  });

  server.on("/setconfig", HTTP_ANY, webSetConfig);

  // /api/status - Real-time radio, FT8 slot, and WiFi status
#ifdef BOARD_V3S
  // Capture and web-audio health counters (cumulative: read twice and subtract for rates)
  server.on("/api/audio_diag", HTTP_GET, [] (AsyncWebServerRequest *request) {
    char cap[320], out[440];
    ft8AudioDiagJson(cap, sizeof(cap));
    snprintf(out, sizeof(out), "{%s,\"ws_gap_max_ms\":%lu,\"ws_skipped\":%lu,\"reset_reason\":%d}", cap,
             (unsigned long)wsAudGapMaxMs, (unsigned long)wsAudSkipped, (int)esp_reset_reason());
    request->send(200, "application/json", out);
  });
#endif

  // Run-time statistics since the last "?reset=1"
  server.on("/api/perf", HTTP_GET, [] (AsyncWebServerRequest *request) {
    static char json[2560];
    if(request->hasParam("reset")) perfReset();
    perfJson(json, sizeof(json));
    request->send(200, "application/json", json);
  });

  server.on("/api/status", HTTP_GET, [] (AsyncWebServerRequest *request) {
    // Tells the page to leave out what only works on the local network
    static const char tail[] = ",\"remote\":true}";
    static char json[1568 + sizeof(tail)];
    int len = buildStatusJson(json, 1568);
    if (webIsRemote(request) && len > 0 && json[len - 1] == '}') {
      len = jsonHideNetwork(json, len);
      memcpy(json + len - 1, tail, sizeof(tail));
      len += sizeof(tail) - 2;
    }
    // json is reused by the next request while this one is still being sent
    uint8_t *copy = (uint8_t *)malloc((size_t)len);
    if (!copy) { sendBusy(request); return; }
    memcpy(copy, json, (size_t)len);
    AsyncWebServerResponse *response = new FlashResponse(200, "application/json", copy, (size_t)len, true);
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
  });

  // /api/presets - Memories (all slots) and built-in presets, one record layout.
  // Sent record by record: all slots in one buffer would not fit the classic heap
  server.on("/api/presets", HTTP_GET, [] (AsyncWebServerRequest *request) {
    std::shared_ptr<PresetList> list(new (std::nothrow) PresetList());
    if (!list) return request->send(503);
    AsyncWebServerResponse *response = request->beginChunkedResponse("application/json",
      [list](uint8_t *buf, size_t maxLen, size_t) -> size_t { return list->read(buf, maxLen); });
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
  });

  // /api/bookmarks - Return saved radio bookmarks from NVS memories[]
  server.on("/api/bookmarks", HTTP_GET, [] (AsyncWebServerRequest *request) {
    String out;
    out.reserve(1024);
    out = "[";
    bool first = true;
    int maxSlots = getTotalMemories();
    if (maxSlots > WEB_BOOKMARK_SLOTS) maxSlots = WEB_BOOKMARK_SLOTS;
    for (int i = 0; i < maxSlots; i++) {
      if (!memories[i].freq) continue;
      if (!first) out += ",";
      first = false;
      char nameBuf[PRESET_NAME_LEN];
      memoryName(i, nameBuf, sizeof(nameBuf));
      jsonBlank(nameBuf);
      uint8_t m = memories[i].mode <= 3 ? memories[i].mode : USB;
      uint8_t b = memories[i].band < getTotalBands() ? memories[i].band : 1;
      char item[192];
      snprintf(item, sizeof(item),
        "{\"slot\":%d,\"name\":\"%s\",\"freq_hz\":%lu,\"mode_id\":%u,\"mode\":\"%s\",\"band_id\":%u,\"band\":\"%s\"}",
        i, nameBuf, (unsigned long)memories[i].freq, (unsigned int)m, bandModeDesc[m], (unsigned int)b, bands[b].bandName
      );
      out += item;
    }
    out += "]";
    request->send(200, "application/json", out);
  });

  // /api/waterfall - 36 x 120 binary waterfall data (4,320 bytes)
  server.on("/api/waterfall", HTTP_GET, [] (AsyncWebServerRequest *request) {
    AsyncWebServerResponse *response = new FlashResponse(200, "application/octet-stream", ft8GetWebWaterfallBuffer(), 36 * 120);
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
  });

  // /api/ft8/traffic - JSON array of decoded FT8 messages
  server.on("/api/ft8/traffic", HTTP_GET, [] (AsyncWebServerRequest *request) {
    String out = "[";
    int cnt = ft8GetTrafficCount();
    for (int i = 0; i < cnt; i++) {
      const FT8MessageEntry *e = ft8GetTrafficEntry(i);
      if (!e) continue;
      if (out.length() > 1) out += ",";
      // The decoder rewrites entries from another task: work on a terminated copy
      FT8MessageEntry c = *e;
      c.timeStr[sizeof(c.timeStr) - 1] = c.call[sizeof(c.call) - 1] = c.msg[sizeof(c.msg) - 1] = '\0';
      jsonBlank(c.timeStr);
      jsonBlank(c.call);
      jsonBlank(c.msg);
      char item[192];
      snprintf(item, sizeof(item),
        "{\"time\":\"%s\",\"snr\":%d,\"dt\":%.1f,\"freq\":%u,\"call\":\"%s\",\"msg\":\"%s\"}",
        c.timeStr, (int)c.snr, c.dt, c.freq, c.call, c.msg
      );
      out += item;
    }
    out += "]";
    request->send(200, "application/json", out);
  });

  // /api/logs - JSON array of system logs
  server.on("/api/logs", HTTP_GET, [] (AsyncWebServerRequest *request) {
    request->send(200, "application/json", ft8GetLogsJson());
  });

  // /api/timesync - Set UTC time from browser epoch
  ft8TxRegisterWeb(server);
  pskrRegisterWeb(server);
  ft8SyncRegisterWeb(server);
  optionsRegisterWeb(server);
#ifdef BOARD_V3S
  sstvRegisterWeb(server);
  wefaxRegisterWeb(server);
  textRxRegisterWeb(server);
#endif

  server.on("/api/timesync", HTTP_GET, [] (AsyncWebServerRequest *request) {
    if (request->hasParam("epoch")) {
      uint32_t ep = strtoul(request->getParam("epoch")->value().c_str(), NULL, 10);
      uint16_t ms = request->hasParam("ms") ? (uint16_t)strtoul(request->getParam("ms")->value().c_str(), NULL, 10) : 0;
      // Browser time is only a fallback; SNTP is more accurate when available
      if (!ntpIsAvailable()) ft8SetEpochTime(ep, ms);
    }
    request->send(200, "application/json", "{\"ok\":true}");
  });

  // /api/autocal - Auto Cal progress and result (started via /api/control?action=autocal)
  server.on("/api/autocal", HTTP_GET, [] (AsyncWebServerRequest *request) {
    char json[256];
    autoCalStatusJson(json, sizeof(json));
    request->send(200, "application/json", json);
  });

#if defined(BOARD_V3S)
  // /api/scan - Band scan state, signal strength per step and the strongest stations
  server.on("/api/scan", HTTP_GET, [] (AsyncWebServerRequest *request) {
    sendScanJson(request);
  });
#endif

  // /api/control - Radio & FT8 control actions
  server.on("/api/control", HTTP_ANY, [] (AsyncWebServerRequest *request) {
#if defined(BOARD_V3S)
    // The sweep blocks loop(), so it is started and stopped here and not through the queue
    if (handleScanControl(request)) return;
#endif
    // Runs in the AsyncTCP task: only copy the parameters, the radio is driven from loop()
    uint32_t seq = queueControlRequest(request);
    if (!seq) {
      request->send(503, "application/json", "{\"ok\":false,\"error\":\"control queue full\"}");
      return;
    }
    char json[40];
    snprintf(json, sizeof(json), "{\"ok\":true,\"seq\":%lu}", (unsigned long)seq);
    request->send(200, "application/json", json);
  });

  // /api/screenshot.bmp - Stream 320x170 16-bit RGB565 BMP from the (half-height 8-bit) sprite, one band at a time
  server.on("/api/screenshot.bmp", HTTP_GET, [] (AsyncWebServerRequest *request) {
    const uint32_t width = 320;
    const uint32_t height = 170;
    const uint32_t hdrSize = 14 + 40 + 12;
    const uint32_t imgBytes = width * height * 2;
    const uint32_t fileSize = hdrSize + imgBytes;

    AsyncWebServerResponse *response = request->beginResponse("image/bmp", fileSize,
      [width, height, hdrSize, imgBytes, fileSize](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
        if (index >= fileSize) { screenshotDone(); return 0; }

        uint8_t hdr[66] = {0};
        hdr[0] = 'B'; hdr[1] = 'M';
        memcpy(&hdr[2], &fileSize, 4);
        memcpy(&hdr[10], &hdrSize, 4);
        uint32_t dibSize = 40;
        memcpy(&hdr[14], &dibSize, 4);
        memcpy(&hdr[18], &width, 4);
        memcpy(&hdr[22], &height, 4);
        uint16_t planes = 1, bpp = 16;
        memcpy(&hdr[26], &planes, 2);
        memcpy(&hdr[28], &bpp, 2);
        uint32_t comp = 3; // BI_BITFIELDS
        memcpy(&hdr[30], &comp, 4);
        memcpy(&hdr[34], &imgBytes, 4);
        uint32_t rMask = 0xF800, gMask = 0x07E0, bMask = 0x001F;
        memcpy(&hdr[54], &rMask, 4);
        memcpy(&hdr[58], &gMask, 4);
        memcpy(&hdr[62], &bMask, 4);

        // Byte by byte: maxLen follows the TCP window and may be smaller than a row,
        // and returning 0 would end the response
        size_t written = 0;
        int band = -1;
        while (written < maxLen && index < fileSize) {
          if (index < hdrSize) { buffer[written++] = hdr[index++]; continue; }
          uint32_t pix = (index - hdrSize) / 2;
          int y = (height - 1) - pix / width;
          int x = pix % width;
          // The sprite holds one half of the screen at a time: the LCD loop renders the band we need
          // (wait for it here: this library closes the connection on RESPONSE_TRY_AGAIN)
          if (y / SPR_BAND_H != band) {
            band = y / SPR_BAND_H;
            bool ready = screenshotBand(band);
            for (int t = 0; !ready && t < 750; t++) {
              delay(2);
              ready = screenshotBand(band);
            }
            if (!ready) { screenshotDone(); return written; }
          }
          uint16_t px = spr.readPixel(x, y % SPR_BAND_H);
          buffer[written++] = ((index - hdrSize) & 1) ? (px >> 8) : (px & 0xFF);
          index++;
        }
        // The length is known, so the filler is not called again after the last byte
        if (index >= fileSize) screenshotDone();
        return written;
      }
    );
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
  });

  // /api/audio.wav - Live 6000Hz 16-bit PCM WAV snapshot from GPIO34 (zero static RAM)
  server.on("/api/audio.wav", HTTP_GET, [] (AsyncWebServerRequest *request) {
    const size_t totalWavBytes = 44 + 960 * 2;
    AsyncWebServerResponse *response = request->beginResponse("audio/wav", totalWavBytes,
      [](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
        return ft8FillWavChunk(buffer, maxLen, index);
      }
    );
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
  });

  // /api/wifi/list - Return all 8 saved WiFi slots + connected SSID
  server.on("/api/wifi/list", HTTP_GET, [] (AsyncWebServerRequest *request) {
    Preferences p;
    p.begin("network", true, STORAGE_PARTITION);
    String out = "{\"connected_ssid\":\"";
    if (WiFi.status() == WL_CONNECTED) jsonEscapeAppend(out, WiFi.SSID().c_str());
    out += "\",\"networks\":[";
    String ssids[MAX_WIFI_SLOTS], passes[MAX_WIFI_SLOTS];
    readWifiSlots(p, ssids, passes);
    for (int i = 0; i < MAX_WIFI_SLOTS; i++) {
      if (i > 0) out += ",";
      out += "{\"ssid\":\"";
      jsonEscapeAppend(out, ssids[i].c_str());
      out += String("\",\"has_password\":") + (passes[i] != "" ? "true" : "false") + "}";
    }
    out += "]}";
    p.end();
    request->send(200, "application/json", out);
  });

  // /api/wifi/scan - Scan nearby 2.4GHz WiFi networks and return JSON list
  server.on("/api/wifi/scan", HTTP_GET, [] (AsyncWebServerRequest *request) {
    // Starts a background scan; the page asks again until the result (an array) is there
    if (netScanBusy() || !netScanDoneAt() || millis() - netScanDoneAt() > 10000) {
      netScanStart();
      request->send(202, "application/json", "{\"scanning\":true}");
      return;
    }
    if (netScanFailed()) { request->send(500, "application/json", "{\"error\":\"scan failed\"}"); return; }
    String out = "[";
    for (int i = 0; i < lastScannedCount; i++) {
      if (i > 0) out += ",";
      out += "{\"ssid\":\"";
      jsonEscapeAppend(out, lastScannedAPs[i].ssid);
      char item[64];
      snprintf(item, sizeof(item), "\",\"rssi\":%d,\"ch\":%d,\"enc\":%s}",
               (int)lastScannedAPs[i].rssi, (int)lastScannedAPs[i].ch,
               lastScannedAPs[i].enc ? "true" : "false");
      out += item;
    }
    out += "]";
    request->send(200, "application/json", out);
  });

  // /api/wifi/save - Save up to 8 WiFi networks and optionally reconnect immediately
  server.on("/api/wifi/save", HTTP_POST, [] (AsyncWebServerRequest *request) {
    if (!webLoginOk(request)) return request->requestAuthentication();
    Preferences nvs;
    nvs.begin("network", false, STORAGE_PARTITION);
    String ssids[MAX_WIFI_SLOTS], passes[MAX_WIFI_SLOTS];
    readWifiSlots(nvs, ssids, passes);
    bool haveSSID = false;
    for (int i = 0; i < MAX_WIFI_SLOTS; i++) {
      char pS[16], pP[16], kS[16], kP[16];
      snprintf(pS, sizeof(pS), "ssid%d", i + 1);
      snprintf(pP, sizeof(pP), "pass%d", i + 1);
      snprintf(kS, sizeof(kS), "wifissid%d", i + 1);
      snprintf(kP, sizeof(kP), "wifipass%d", i + 1);
      if (request->hasParam(pS, true)) {
        String s = request->getParam(pS, true)->value();
        String p = request->hasParam(pP, true) ? request->getParam(pP, true)->value() : "";
        nvs.putString(kS, s);
        nvs.putString(kP, wifiPassToSave(ssids, passes, i, s, p));
        if (s != "") haveSSID = true;
      }
    }
    nvs.end();

    bool reconnect = request->hasParam("reconnect", true) && request->getParam("reconnect", true)->value() == "1";
    if (reconnect && haveSSID) {
      if (wifiModeIdx <= NET_AP_ONLY) wifiModeIdx = NET_AP_CONNECT;
      netRequestConnect();
    }
    request->send(200, "application/json", "{\"ok\":true}");
  });

  aboutRegisterWeb(server);

#ifdef BOARD_V3S
  otaRegisterRoutes(server);
  updRegisterRoutes(server);
#endif

  server.onNotFound([] (AsyncWebServerRequest *request) {
    request->send(404, "text/plain", "Not found");
  });

  ws.onEvent(wsOnEvent);
  server.addHandler(&ws);
  server.begin();
  if (netWhyMagic == NET_WHY_MAGIC) {
    netWhy[sizeof(netWhy) - 1] = 0;
    Serial.printf("[NET] Last restart by the network watchdog: %s\r\n", netWhy);
    netWhyMagic = 0;
  }
  Serial.printf("[Web] HTTP server started on port 80 (free_heap=%u, free_8bit=%u, max_alloc=%u)\r\n",
                (unsigned int)ESP.getFreeHeap(),
                (unsigned int)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                (unsigned int)ESP.getMaxAllocHeap());
}

void webSetConfig(AsyncWebServerRequest *request)
{
  uint32_t prefsSave = 0;

  if(!webLoginOk(request)) return request->requestAuthentication();

  Preferences nvs;
  nvs.begin("network", false, STORAGE_PARTITION);

  if(request->hasParam("username", true) && request->hasParam("password", true))
  {
    loginUsername = request->getParam("username", true)->value();
    String pass = request->getParam("password", true)->value();
    // Blank keeps the stored password; a blank username removes the login
    if(pass == "" && loginUsername != "") pass = nvs.getString("loginpassword", "");
    loginPassword = pass;

    nvs.putString("loginusername", loginUsername);
    nvs.putString("loginpassword", loginPassword);
  }

  String ssids[MAX_WIFI_SLOTS], passes[MAX_WIFI_SLOTS];
  readWifiSlots(nvs, ssids, passes);
  bool haveSSID = false;
  for(int j=0 ; j<MAX_WIFI_SLOTS ; j++)
  {
    char nameSSID[16], namePASS[16];
    sprintf(nameSSID, "wifissid%d", j+1);
    sprintf(namePASS, "wifipass%d", j+1);

    if(request->hasParam(nameSSID, true) && request->hasParam(namePASS, true))
    {
      String ssid = request->getParam(nameSSID, true)->value();
      String pass = request->getParam(namePASS, true)->value();
      nvs.putString(nameSSID, ssid);
      nvs.putString(namePASS, wifiPassToSave(ssids, passes, j, ssid, pass));
      haveSSID |= ssid != "";
    }
  }

  if(request->hasParam("utcoffset", true))
  {
    String utcOffset = request->getParam("utcoffset", true)->value();
    int idx = utcOffset.toInt();
    if(idx >= 0 && idx < getTotalUTCOffsets()) utcOffsetIdx = idx;
    clockRefreshTime();
    prefsSave |= SAVE_SETTINGS;
  }

  if(request->hasParam("theme", true))
  {
    String theme = request->getParam("theme", true)->value();
    long idx = theme.toInt();
    if(idx >= 0 && idx < getTotalThemes()) themeIdx = idx;
    prefsSave |= SAVE_SETTINGS;
  }

  scrollDirection = request->hasParam("scroll", true)? -1 : 1;
#ifndef BOARD_V3S
  zoomMenu        = request->hasParam("zoom", true);
#endif
  prefsSave |= SAVE_SETTINGS;

  nvs.end();

  prefsRequestSave(prefsSave, true);
  request->redirect("/config");

  if(haveSSID) {
    if (wifiModeIdx <= NET_AP_ONLY) wifiModeIdx = NET_AP_CONNECT;
    netRequestConnect();
  }
}

static const String webPasswordField(const String &name, bool saved)
{
  return(
    "<INPUT TYPE='PASSWORD' NAME='" + name + "'" +
    (saved? " PLACEHOLDER='Saved: blank keeps it'" : "") + ">"
  );
}

static const String webInputField(const String &name, const String &value)
{
  String newValue(value);
  newValue.replace("\"", "&quot;");
  newValue.replace("'", "&apos;");

  return(
    "<INPUT TYPE='TEXT' NAME='" +
    name + "' VALUE='" + newValue + "'>"
  );
}

static const String webStyleSheet()
{
  return
"BODY { margin: 0; padding: 0; }"
"H1 { text-align: center; }"
"TABLE { width: 100%; max-width: 768px; border: 0px; margin-left: auto; margin-right: auto; }"
"TH, TD { padding: 0.5em; }"
"TH.HEADING { background-color: #80A0FF; column-span: all; text-align: center; }"
"TD.LABEL { text-align: right; }"
"INPUT[type=text], INPUT[type=password], SELECT { width: 95%; padding: 0.5em; }"
"INPUT[type=submit] { width: 50%; padding: 0.5em 0; }"
".CENTER { text-align: center; }"
;
}

static const String webPage(const String &body)
{
  return
"<!DOCTYPE HTML>"
"<HTML>"
"<HEAD>"
  "<META CHARSET='UTF-8'>"
  "<META NAME='viewport' CONTENT='width=device-width, initial-scale=1.0'>"
  "<TITLE>Amberwave Config</TITLE>"
  "<STYLE>" + webStyleSheet() + "</STYLE>"
"</HEAD>"
"<BODY STYLE='font-family: sans-serif;'>" + body +
  "<P ALIGN='CENTER'><A HREF='" FORK_URL "' TARGET='_blank' REL='noopener'>&lt;/&gt; Source</A></P>"
"</BODY>"
"</HTML>"
;
}

static const String webUtcOffsetSelector()
{
  String result = "";
  for(int i=0 ; i<getTotalUTCOffsets(); i++)
  {
    char text[64];
    sprintf(text,
      "<OPTION VALUE='%d'%s>%s (%s)</OPTION>",
      i, utcOffsetIdx==i? " SELECTED":"",
      utcOffsets[i].city, utcOffsets[i].desc
    );
    result += text;
  }
  return(result);
}

static const String webThemeSelector()
{
  String result = "";
  for(int i=0 ; i<getTotalThemes(); i++)
  {
    char text[64];
    sprintf(text,
      "<OPTION VALUE='%d'%s>%s</OPTION>",
       i, themeIdx==i? " SELECTED":"", theme[i].name
    );
    result += text;
  }
  return(result);
}

// "7.906 01 MHz" or "7 906.01 kHz": the last Hz set apart, left out when zero
static String webFreqText(uint32_t hz, bool isFm, bool mhz)
{
  char big[16], sub[8] = "";
  unsigned rest = isFm? 0 : hz % 1000;
  freqUnitFormat(big, sizeof(big), hz, isFm, mhz);
  if(rest)
    snprintf(sub, sizeof(sub), rest % 10? "%s%03u" : "%s%02u", mhz? " " : ".", rest % 10? rest : rest / 10);
  return(String(big) + sub + (mhz? " MHz " : " kHz "));
}

const String webConfigPage()
{
  Preferences nvs;
  nvs.begin("network", true, STORAGE_PARTITION);
  String wifiRows = "";
  String ssids[MAX_WIFI_SLOTS], passes[MAX_WIFI_SLOTS];
  readWifiSlots(nvs, ssids, passes);
  for (int i = 0; i < MAX_WIFI_SLOTS; i++) {
    char kS[16], kP[16];
    snprintf(kS, sizeof(kS), "wifissid%d", i + 1);
    snprintf(kP, sizeof(kP), "wifipass%d", i + 1);
    wifiRows += "<TR><TH COLSPAN=2 CLASS='HEADING'>WiFi Network " + String(i + 1) + "</TH></TR>";
    wifiRows += "<TR><TD CLASS='LABEL'>SSID</TD><TD>" + webInputField(kS, ssids[i]) + "</TD></TR>";
    wifiRows += "<TR><TD CLASS='LABEL'>Password</TD><TD>" + webPasswordField(kP, passes[i] != "") + "</TD></TR>";
  }
  nvs.end();

  return webPage(
"<H1>Amberwave Multi-WiFi & System Config</H1>"
"<P ALIGN='CENTER'>"
  "<A HREF='/'>FT8 WebSDR</A>"
"</P>"
"<FORM ACTION='/setconfig' METHOD='POST'>"
  "<TABLE COLUMNS=2>" +
  wifiRows +
  "<TR><TH COLSPAN=2 CLASS='HEADING'>This Web UI Login Credentials</TH></TR>"
  "<TR><TD CLASS='LABEL'>Username</TD><TD>" + webInputField("username", loginUsername) + "</TD></TR>"
  "<TR><TD CLASS='LABEL'>Password</TD><TD>" + webPasswordField("password", loginPassword != "") + "</TD></TR>"
  "<TR><TH COLSPAN=2 CLASS='HEADING'>Settings</TH></TR>"
  "<TR><TD CLASS='LABEL'>Time Zone</TD><TD><SELECT NAME='utcoffset'>" + webUtcOffsetSelector() + "</SELECT></TD></TR>"
  "<TR><TD CLASS='LABEL'>Theme</TD><TD><SELECT NAME='theme'>" + webThemeSelector() + "</SELECT></TD></TR>"
  "<TR><TD CLASS='LABEL'>Reverse Scrolling</TD><TD><INPUT TYPE='CHECKBOX' NAME='scroll' VALUE='on'" +
    (scrollDirection<0? " CHECKED ":"") + "></TD></TR>"
#ifndef BOARD_V3S
  "<TR><TD CLASS='LABEL'>Zoomed Menu</TD><TD><INPUT TYPE='CHECKBOX' NAME='zoom' VALUE='on'" +
    String(zoomMenu? " CHECKED ":"") + "></TD></TR>"
#endif
  "<TR><TH COLSPAN=2 CLASS='HEADING'><INPUT TYPE='SUBMIT' VALUE='Save & Reconnect'></TH></TR>"
  "</TABLE>"
"</FORM>"
);
}
