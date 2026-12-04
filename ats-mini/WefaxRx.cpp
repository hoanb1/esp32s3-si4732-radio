#include "WefaxRx.h"

#if defined(BOARD_V3S)

#include "Common.h"
#include "Utils.h"
#include "OnlineUpdate.h"
#include "TestAudio.h"
#include <ESPAsyncWebServer.h>
#include <Preferences.h>
#include <atomic>
#include <new>
#include <time.h>

#define RING_SAMPLES 32768          // 5.5 s of audio, a power of two
#define CHUNK        600            // 100 ms
#define ROWS_PER_GET 40             // Rows of one /api/wefax/rows answer, 36 KB
#define ROW_MARGIN   16             // Oldest rows not served: they may be overwritten while sent

#define CMD_START 1
#define CMD_STOP  2
#define CMD_CLEAR 4

static wefax::Decoder *dec;
static int16_t *ring;
static uint8_t *rowBuf;             // WEFAX_ROWS rows, by row number
static SemaphoreHandle_t lock;

static std::atomic<bool> active{false};
static std::atomic<bool> restart{false};
static std::atomic<uint32_t> ringHead{0}, ringTail{0};
static std::atomic<int> commands{0};
static std::atomic<int> slantPpm{0};

// Test audio from POST /api/wefax/test
static TestAudio testAudio("X-WEFAX-Test", "select WEFAX first", [] { return wefaxIsActive(); });

// Guarded by lock
static WefaxStatus status;
static uint32_t nextId = 0;
static int scroll = 0;

static void loadPpm()
{
  static bool done = false;
  if (done) return;
  Preferences p;
  if (p.begin("wefax", true)) {
    slantPpm = p.getShort("ppm", 0);
    p.end();
  }
  done = true;
}

static uint32_t utcNow()
{
  time_t t = time(NULL);
  return t > 1700000000L ? (uint32_t)t : 0;
}

// The decoder's callbacks run in its task
static void onStart(void *)
{
  xSemaphoreTake(lock, portMAX_DELAY);
  if (status.images == WEFAX_IMAGES) {
    memmove(status.image, status.image + 1, (WEFAX_IMAGES - 1) * sizeof(WefaxImage));
    status.images--;
  }
  status.image[status.images++] = { ++nextId, status.total, 0, false, utcNow() };
  scroll = 0;
  xSemaphoreGive(lock);
}

static void onRow(void *, const uint8_t *grey)
{
  xSemaphoreTake(lock, portMAX_DELAY);
  memcpy(rowBuf + (size_t)(status.total % WEFAX_ROWS) * wefax::WIDTH, grey, wefax::WIDTH);
  status.total++;
  status.oldest = status.total > WEFAX_ROWS ? status.total - WEFAX_ROWS : 0;
  if (status.images) status.image[status.images - 1].rows = status.total - status.image[status.images - 1].first;
  if (scroll) scroll++;             // A scrolled view stays on its rows
  xSemaphoreGive(lock);
}

static void onEnd(void *, int drop)
{
  xSemaphoreTake(lock, portMAX_DELAY);
  if (status.images) {
    WefaxImage &i = status.image[status.images - 1];
    i.rows = i.rows > (uint32_t)drop ? i.rows - drop : 0;
    i.done = true;
  }
  xSemaphoreGive(lock);
}

static void publish()
{
  xSemaphoreTake(lock, portMAX_DELAY);
  status.state = dec->state();
  status.ppm = slantPpm.load();
  status.hasMeasured = dec->hasMeasured();
  status.measured = status.hasMeasured ? (int16_t)lroundf(dec->measuredPpm()) : 0;
  status.offsetHz = (int16_t)lroundf(dec->offsetHz());
  status.revision = dec->revision();
  xSemaphoreGive(lock);
}

// Decoder task only: end the picture and forget the audio waiting in the ring
static void resetReceiver()
{
  ringTail.store(ringHead.load());
  dec->stopNow();
  dec->reset();
  publish();
}

static void runCommands()
{
  int c = commands.exchange(0);
  if (c & CMD_STOP) dec->stopNow();
  if (c & CMD_CLEAR) {
    dec->stopNow();
    xSemaphoreTake(lock, portMAX_DELAY);
    status.images = 0;
    scroll = 0;
    xSemaphoreGive(lock);
  }
  if (c & CMD_START) dec->startNow();
  if (c) publish();
}

static void wefaxTask(void *)
{
  static int16_t chunk[CHUNK];
  int16_t *test = nullptr;              // Test audio being played instead of the radio
  size_t testPos = 0, testLen = 0;
  TickType_t testTick = 0;

  for (;;) {
    if (updQuiet()) vTaskDelete(NULL);    // an update takes the RAM
    bool restarted = restart.exchange(false);
    if (restarted) resetReceiver();
    dec->setSlantPpm(slantPpm.load());

    size_t samples = 0;
    int16_t *next = testAudio.take(&samples);
    if (next) {
      test = next;
      testPos = 0;
      testLen = samples;
      resetReceiver();
      testTick = xTaskGetTickCount();
    }
    runCommands();
    if (test) {
      // Switching WEFAX off (or off and on) ends the test
      if (!active.load() || (restarted && !next) || testPos >= testLen) {
        free(test);
        test = nullptr;
        ringTail.store(ringHead.load());
        testAudio.done();
        continue;
      }
      size_t n = testLen - testPos < CHUNK ? testLen - testPos : CHUNK;
      dec->process(test + testPos, n);
      testPos += n;
      publish();
      vTaskDelayUntil(&testTick, pdMS_TO_TICKS(1000 * CHUNK / wefax::SAMPLE_RATE)); // Real time
      continue;
    }

    uint32_t head = ringHead.load(std::memory_order_acquire);
    uint32_t tail = ringTail.load();
    if (head - tail > RING_SAMPLES - CHUNK) tail = head - (RING_SAMPLES - CHUNK); // Overrun: drop the oldest
    size_t n = head - tail;
    if (!active.load() || n < CHUNK) {
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }
    for (size_t i = 0; i < CHUNK; i++) chunk[i] = ring[(tail + i) & (RING_SAMPLES - 1)];
    ringTail.store(tail + CHUNK);
    dec->process(chunk, CHUNK);
    publish();
    vTaskDelay(1);
  }
}

static bool allocate()
{
  static bool done = false, failed = false;
  if (done || failed) return done;

  ring = (int16_t *)ps_malloc(RING_SAMPLES * sizeof(int16_t));
  rowBuf = (uint8_t *)ps_malloc((size_t)WEFAX_ROWS * wefax::WIDTH);
  void *obj = ps_malloc(sizeof(wefax::Decoder));
  lock = xSemaphoreCreateMutex();
  bool ok = ring && rowBuf && obj && lock;
  if (ok) {
    dec = new (obj) wefax::Decoder();
    dec->begin();
    dec->onStart = onStart;
    dec->onRow = onRow;
    dec->onEnd = onEnd;
    // Stack in PSRAM (this task never touches flash/NVS): keeps 8192 B of internal RAM free
    ok = xTaskCreatePinnedToCoreWithCaps(wefaxTask, "wefax", 8192, NULL, 1, NULL, 0, MALLOC_CAP_SPIRAM) == pdPASS;
  }
  // Nothing is freed on failure: it cannot happen on a board with its PSRAM, and no retry follows
  failed = !ok;
  done = ok;
  return ok;
}

void wefaxSetActive(bool on)
{
  if (on == active.load()) return;
  if (on) {
    loadPpm();
    if (!allocate()) return;
    restart.store(true);
  }
  active.store(on, std::memory_order_release);
}

bool wefaxIsActive() { return active.load(); }

void wefaxFeed(float sample)
{
  if (!active.load(std::memory_order_acquire)) return;
  uint32_t head = ringHead.load(std::memory_order_relaxed);
  ring[head & (RING_SAMPLES - 1)] = (int16_t)lroundf(constrain(sample, -32767.0f, 32767.0f));
  ringHead.store(head + 1, std::memory_order_release);
}

void wefaxGetStatus(WefaxStatus &out)
{
  out = WefaxStatus();
  if (!lock) {
    out.ppm = wefaxPpm();
    return;
  }
  xSemaphoreTake(lock, portMAX_DELAY);
  out = status;
  xSemaphoreGive(lock);
  out.active = active.load();
  out.ppm = slantPpm.load();
}

void wefaxStart() { if (active.load()) commands.fetch_or(CMD_START); }
void wefaxStop()  { if (active.load()) commands.fetch_or(CMD_STOP); }
void wefaxClear() { if (active.load()) commands.fetch_or(CMD_CLEAR); }

int wefaxPpm()
{
  loadPpm();
  return slantPpm.load();
}

void wefaxSetPpm(int ppm)
{
  loadPpm();
  ppm = constrain(ppm, -(int)wefax::MAX_PPM, (int)wefax::MAX_PPM);
  if (ppm == slantPpm.exchange(ppm)) return;
  Preferences p;
  if (p.begin("wefax", false)) {
    p.putShort("ppm", ppm);
    p.end();
  }
}

const uint8_t *wefaxRow(uint32_t number)
{
  if (!rowBuf || number >= status.total || status.total - number > WEFAX_ROWS) return NULL;
  return rowBuf + (size_t)(number % WEFAX_ROWS) * wefax::WIDTH;
}

void wefaxScroll(int rows) { scroll = max(0, scroll + rows); }
int wefaxScrollPos() { return scroll; }
void wefaxScrollLimit(int limit) { if (scroll > limit) scroll = max(0, limit); }

//
// Web
//

static void handleStatus(AsyncWebServerRequest *request)
{
  static const char * const states[] = { "wait", "start", "phasing", "image" };
  WefaxStatus st;
  wefaxGetStatus(st);
  char text[256], measured[12] = "null";
  if (st.hasMeasured) snprintf(measured, sizeof(measured), "%d", st.measured);
  snprintf(text, sizeof(text),
    "{\"active\":%s,\"test\":%s,\"state\":\"%s\",\"ppm\":%d,\"measured\":%s,\"offset\":%d,\"rev\":%lu,"
    "\"width\":%d,\"total\":%lu,\"oldest\":%lu,\"images\":[",
    st.active ? "true" : "false", testAudio.busy() ? "true" : "false", states[st.state & 3], st.ppm, measured,
    st.offsetHz, (unsigned long)st.revision, wefax::WIDTH, (unsigned long)st.total, (unsigned long)st.oldest);
  String out = text;
  for (int i = 0; i < st.images; i++) {
    const WefaxImage &m = st.image[i];
    snprintf(text, sizeof(text), "%s{\"id\":%lu,\"first\":%lu,\"rows\":%lu,\"done\":%s,\"epoch\":%lu}",
      i ? "," : "", (unsigned long)m.id, (unsigned long)m.first, (unsigned long)m.rows, m.done ? "true" : "false",
      (unsigned long)m.epoch);
    out += text;
  }
  out += "]}";
  AsyncWebServerResponse *response = request->beginResponse(200, "application/json", out);
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

// Rows from number `from`, wefax::WIDTH grey bytes each, at most ROWS_PER_GET
static void handleRows(AsyncWebServerRequest *request)
{
  uint32_t from = request->hasParam("from") ? strtoul(request->getParam("from")->value().c_str(), NULL, 10) : 0;
  WefaxStatus st;
  wefaxGetStatus(st);
  uint32_t first = st.oldest ? st.oldest + ROW_MARGIN : 0;
  if (from < first) {
    request->send(410, "text/plain", "rows no longer kept");
    return;
  }
  if (!rowBuf || from >= st.total) {
    request->send(204);
    return;
  }
  uint32_t count = st.total - from < ROWS_PER_GET ? st.total - from : ROWS_PER_GET;
  size_t len = (size_t)count * wefax::WIDTH;
  AsyncWebServerResponse *response = request->beginResponse("application/octet-stream", len,
    [from, len](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
      size_t at = index % wefax::WIDTH;
      size_t n = wefax::WIDTH - at;   // To the end of this row: the rows wrap around in the buffer
      if (n > maxLen) n = maxLen;
      if (n > len - index) n = len - index;
      uint32_t row = from + index / wefax::WIDTH;
      memcpy(buffer, rowBuf + (size_t)(row % WEFAX_ROWS) * wefax::WIDTH + at, n);
      return n;
    });
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

void wefaxRegisterWeb(AsyncWebServer &server)
{
  // The longer path first: a handler for "/api/wefax" also matches below it
  server.on("/api/wefax/rows", HTTP_GET, handleRows);
  testAudio.registerWeb(server, "/api/wefax/test");
  server.on("/api/wefax", HTTP_GET, handleStatus);
}

#endif // BOARD_V3S
