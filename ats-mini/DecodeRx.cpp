#include "DecodeRx.h"

#if defined(BOARD_V3S)

#include "Common.h"
#include "CwDecoder.h"
#include "RttyDecoder.h"
#include "NavtexDecoder.h"
#include "OnlineUpdate.h"
#include <ESPAsyncWebServer.h>
#include <atomic>
#include <new>

#define RING_SAMPLES   8192           // 1.4 s of audio, a power of two
#define CHUNK          300            // 50 ms

static cw::Decoder *cwDec;
static rtty::Decoder *rttyDec;       // Also the demodulator of NAVTEX
static navtex::Decoder *navDec;
static int16_t *ring;
static char *text;                    // Ring of TEXTRX_TEXT characters, by character number
static SemaphoreHandle_t lock;

static std::atomic<int> mode{TEXTRX_OFF};
static std::atomic<bool> restart{false};
static std::atomic<bool> reverse{false};
static std::atomic<uint32_t> ringHead{0}, ringTail{0};

// Guarded by lock
static TextRxStatus status;
static int scroll = 0;

static void onChar(void *, char c)
{
  if (restart.load()) return;         // A character of the mode just left
  xSemaphoreTake(lock, portMAX_DELAY);
  text[status.total & (TEXTRX_TEXT - 1)] = c;
  status.total++;
  if (status.total - status.first > TEXTRX_TEXT) status.first = status.total - TEXTRX_TEXT;
  status.revision++;
  xSemaphoreGive(lock);
}

static void onSoft(void *, float v) { navDec->sample(v); }

static void publish(int kind, uint16_t load)
{
  TextRxStatus s = {};
  s.kind = kind;
  if (kind == TEXTRX_CW) {
    s.locked = cwDec->locked();
    s.keyed = cwDec->keyed();
    s.wpm = cwDec->wpm();
    s.toneHz = (uint16_t)lroundf(cwDec->pitchHz());
  } else if (kind == TEXTRX_NAVTEX) {
    s.locked = navDec->synced();
    s.markHz = (uint16_t)lroundf(rttyDec->lowHz() + rtty::SHIFT_HZ);
    s.spaceHz = (uint16_t)lroundf(rttyDec->lowHz());
    const navtex::Header &h = navDec->header();
    s.station = h.station;
    s.type = h.type;
    s.serial = h.serial;
  } else {
    s.locked = rttyDec->locked();
    s.reverse = reverse.load();
    s.markHz = (uint16_t)lroundf(rttyDec->markHz());
    s.spaceHz = (uint16_t)lroundf(rttyDec->spaceHz());
  }

  xSemaphoreTake(lock, portMAX_DELAY);
  bool changed = s.locked != status.locked || s.reverse != status.reverse || s.wpm != status.wpm ||
                 s.toneHz / 10 != status.toneHz / 10 || s.markHz / 10 != status.markHz / 10 ||
                 s.station != status.station || s.type != status.type || s.serial != status.serial;
  s.load = load;
  s.first = status.first;
  s.total = status.total;
  s.revision = status.revision + (changed ? 1 : 0);
  status = s;
  xSemaphoreGive(lock);
}

static void textRxTask(void *)
{
  static int16_t chunk[CHUNK];
  int kind = TEXTRX_OFF;
  float load = 0;

  for (;;) {
    if (updQuiet()) vTaskDelete(NULL);    // an update takes the RAM
    if (restart.exchange(false)) {
      kind = mode.load();
      ringTail.store(ringHead.load());
      if (kind == TEXTRX_CW) cwDec->reset();
      if (kind == TEXTRX_RTTY) {
        rttyDec->configure(rtty::Decoder::DEFAULT_BIT, 2125);
        rttyDec->onSoft = nullptr;
        rttyDec->reset();
      }
      if (kind == TEXTRX_NAVTEX) {
        navDec->reset();
        const int low = navtex::CENTER_HZ - rtty::SHIFT_HZ / 2;
        rttyDec->configure(navtex::SAMPLES_PER_BIT, low, low - navtex::SEARCH_HZ, low + navtex::SEARCH_HZ);
        rttyDec->onSoft = onSoft;
        rttyDec->reset();
      }
      load = 0;
    }

    uint32_t head = ringHead.load(std::memory_order_acquire);
    uint32_t tail = ringTail.load();
    if (head - tail > RING_SAMPLES - CHUNK) tail = head - (RING_SAMPLES - CHUNK); // Overrun: drop the oldest
    if (kind == TEXTRX_OFF || mode.load() == TEXTRX_OFF || head - tail < CHUNK) {
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }
    for (size_t i = 0; i < CHUNK; i++) chunk[i] = ring[(tail + i) & (RING_SAMPLES - 1)];
    ringTail.store(tail + CHUNK);

    uint32_t start = micros();
    if (kind == TEXTRX_CW) cwDec->process(chunk, CHUNK);
    else {
      rttyDec->setReverse(kind == TEXTRX_RTTY && reverse.load());
      rttyDec->process(chunk, CHUNK);
    }
    // Includes the time taken by higher priority tasks meanwhile: an upper bound
    float permille = (micros() - start) * (6000.0f / 1000.0f) / CHUNK;
    load += 0.05f * (permille - load);

    publish(kind, (uint16_t)lroundf(load));
    vTaskDelay(1);
  }
}

static bool allocate()
{
  static bool done = false, failed = false;
  if (done || failed) return done;

  ring = (int16_t *)ps_malloc(RING_SAMPLES * sizeof(int16_t));
  text = (char *)ps_malloc(TEXTRX_TEXT);
  void *c = ps_malloc(sizeof(cw::Decoder));
  void *r = ps_malloc(sizeof(rtty::Decoder));
  void *x = ps_malloc(sizeof(navtex::Decoder));
  lock = xSemaphoreCreateMutex();
  bool ok = ring && text && c && r && x && lock;
  if (ok) {
    cwDec = new (c) cw::Decoder();
    rttyDec = new (r) rtty::Decoder();
    navDec = new (x) navtex::Decoder();
    cwDec->onChar = onChar;
    rttyDec->onChar = onChar;
    navDec->onChar = onChar;
    // Stack in PSRAM (this task never touches flash/NVS): keeps 4096 B of internal RAM free
    ok = xTaskCreatePinnedToCoreWithCaps(textRxTask, "textrx", 4096, NULL, 1, NULL, 0, MALLOC_CAP_SPIRAM) == pdPASS;
  }
  // Nothing is freed on failure: it cannot happen on a board with its PSRAM, and no retry follows
  failed = !ok;
  done = ok;
  return ok;
}

void textRxSetMode(int kind)
{
  if (kind == mode.load()) return;
  if (kind != TEXTRX_OFF) {
    if (!allocate()) return;
    // The text stays over a pause (a menu, another band) but not over a change of decoder
    static int lastKind = TEXTRX_OFF;
    if (kind != lastKind) textRxClear();
    lastKind = kind;
    restart.store(true);
  }
  mode.store(kind, std::memory_order_release);
}

void textRxFeed(float sample)
{
  if (mode.load(std::memory_order_acquire) == TEXTRX_OFF) return;
  uint32_t head = ringHead.load(std::memory_order_relaxed);
  ring[head & (RING_SAMPLES - 1)] = (int16_t)lroundf(constrain(sample, -32767.0f, 32767.0f));
  ringHead.store(head + 1, std::memory_order_release);
}

void textRxSetReverse(bool on) { reverse.store(on); }

bool textRxReverse() { return reverse.load(); }

void textRxGetStatus(TextRxStatus &out)
{
  out = TextRxStatus();
  if (lock) {
    xSemaphoreTake(lock, portMAX_DELAY);
    out = status;
    xSemaphoreGive(lock);
  }
  out.kind = mode.load();
  out.reverse = reverse.load();
}

size_t textRxCopy(uint32_t from, char *out, size_t max, uint32_t *at)
{
  if (at) *at = 0;
  if (!lock) return 0;
  xSemaphoreTake(lock, portMAX_DELAY);
  if (from < status.first || from > status.total) from = status.first;
  size_t n = status.total - from;
  if (n > max) n = max;
  for (size_t i = 0; i < n; i++) out[i] = text[(from + i) & (TEXTRX_TEXT - 1)];
  xSemaphoreGive(lock);
  if (at) *at = from;
  return n;
}

void textRxClear()
{
  if (!lock) return;
  xSemaphoreTake(lock, portMAX_DELAY);
  status.first = status.total;
  status.revision++;
  scroll = 0;
  xSemaphoreGive(lock);
}

void textRxScroll(int lines)
{
  scroll += lines;
  if (scroll < 0) scroll = 0;
  if (lock) {
    xSemaphoreTake(lock, portMAX_DELAY);
    status.revision++;
    xSemaphoreGive(lock);
  }
}

int textRxScrollPos() { return scroll; }

void textRxScrollLimit(int max)
{
  if (scroll > max) scroll = max > 0 ? max : 0;
}

//
// Web
//

// GET /api/decoder?from=N: state and the text from character number N on
static void handleStatus(AsyncWebServerRequest *request)
{
  uint32_t from = request->hasParam("from") ? strtoul(request->getParam("from")->value().c_str(), NULL, 10) : 0;
  TextRxStatus s;
  textRxGetStatus(s);

  char *buf = (char *)ps_malloc(TEXTRX_TEXT);
  if (!buf) {
    request->send(503, "text/plain", "no memory");
    return;
  }
  uint32_t at = 0;
  size_t n = textRxCopy(from, buf, TEXTRX_TEXT, &at);

  char head[384];
  snprintf(head, sizeof(head),
    "{\"mode\":\"%s\",\"locked\":%s,\"keyed\":%s,\"reverse\":%s,\"wpm\":%u,\"tone\":%u,\"mark\":%u,\"space\":%u,"
    "\"station\":\"%.1s\",\"type\":\"%.1s\",\"type_name\":\"%s\",\"serial\":%u,"
    "\"load\":%u,\"first\":%lu,\"from\":%lu,\"text\":\"",
    s.kind == TEXTRX_CW ? "CW" : s.kind == TEXTRX_RTTY ? "RTTY" : s.kind == TEXTRX_NAVTEX ? "NAVTEX" : "",
    s.locked ? "true" : "false", s.keyed ? "true" : "false", s.reverse ? "true" : "false",
    s.wpm, s.toneHz, s.markHz, s.spaceHz,
    &s.station, &s.type, navtex::typeName(s.type), s.serial, s.load, (unsigned long)s.first, (unsigned long)at);
  String out;
  out.reserve(strlen(head) + n + 64);
  out = head;
  for (size_t i = 0; i < n; i++) {
    char c = buf[i];
    if (c == '\n') out += "\\n";
    else if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if (c >= 32 && c < 127) out += c;
    else out += '?';                  // One character each: the client counts them
  }
  out += "\"}";
  free(buf);

  AsyncWebServerResponse *response = request->beginResponse(200, "application/json", out);
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

static void handleClear(AsyncWebServerRequest *request)
{
  textRxClear();
  request->send(204);
}

// POST /api/decoder/reverse?on=0|1
static void handleReverse(AsyncWebServerRequest *request)
{
  if (!request->hasParam("on")) {
    request->send(400, "text/plain", "on=0|1");
    return;
  }
  textRxSetReverse(request->getParam("on")->value() == "1");
  request->send(204);
}

void textRxRegisterWeb(AsyncWebServer &server)
{
  // Longer paths first: a handler also takes the paths below its own
  server.on("/api/decoder/clear", HTTP_POST, handleClear);
  server.on("/api/decoder/reverse", HTTP_POST, handleReverse);
  server.on("/api/decoder", HTTP_GET, handleStatus);
}

#endif // BOARD_V3S
