#include "SstvRx.h"

#if defined(BOARD_V3S)

#include "Common.h"
#include "Utils.h"
#include "OnlineUpdate.h"
#include <ESPAsyncWebServer.h>
#include <atomic>
#include <new>
#include <time.h>

#define RING_SAMPLES   32768          // 5.5 s of audio, a power of two
#define CHUNK          600            // 100 ms
#define SLOTS          (SSTV_SAVED + 1)   // One spare: a listed image is never being overwritten
#define IMAGE_PIXELS   (sstv::MAX_WIDTH * sstv::MAX_HEIGHT)
#define TEST_MAX_BYTES (2 * 1024 * 1024)  // A test WAV: 174 s of 6 kHz audio, longer than any mode

static sstv::Decoder *dec;
static int16_t *ring;
static uint16_t *liveImg;
static uint16_t *slotImg[SLOTS];
static SstvImageInfo slotInfo[SLOTS];
static SemaphoreHandle_t lock;

static std::atomic<bool> active{false};
static std::atomic<bool> restart{false};
static std::atomic<uint32_t> ringHead{0}, ringTail{0};

// Test audio from POST /api/sstv/test, owned by the decoder task once it is handed over
static std::atomic<int16_t *> testNew{nullptr};
static size_t testNewSamples = 0;           // Written before testNew
static std::atomic<bool> testBusy{false};   // From the hand-over until the audio has been played

// Guarded by lock
static SstvStatus status;
static uint32_t nextId = 0;
static int newestSlot = -1, savedCount = 0;

static uint32_t startEpoch = 0;       // Decoder task only
static int viewIndex = 0;

static uint32_t utcNow()
{
  time_t t = time(NULL);
  return t > 1700000000L ? (uint32_t)t : 0;
}

static void fillInfo(SstvImageInfo &info)
{
  info.mode = dec->mode();
  info.lines = dec->lines();
  info.offsetHz = (int16_t)lroundf(constrain(dec->offsetHz(), -2000.0f, 2000.0f));
  info.slantPpm = (int16_t)lroundf(constrain(dec->slantPpm(), -30000.0f, 30000.0f));
  info.epoch = startEpoch;
}

// Called by the decoder, in its task, while it still holds the finished image
static void onImage(void *)
{
  int slot = (newestSlot + 1) % SLOTS;
  memcpy(slotImg[slot], liveImg, IMAGE_PIXELS * sizeof(uint16_t));
  xSemaphoreTake(lock, portMAX_DELAY);
  fillInfo(slotInfo[slot]);
  slotInfo[slot].id = ++nextId;
  newestSlot = slot;
  if (savedCount < SSTV_SAVED) savedCount++;
  xSemaphoreGive(lock);
  viewIndex = 0;
}

static void publish()
{
  static uint32_t lastHeaders = 0, lastRev = 0;
  static bool lastRx = false;
  if (dec->headers() != lastHeaders) startEpoch = utcNow();
  bool changed = dec->headers() != lastHeaders || dec->revision() != lastRev || dec->receiving() != lastRx;
  lastHeaders = dec->headers();
  lastRev = dec->revision();
  lastRx = dec->receiving();
  if (!changed) return;

  xSemaphoreTake(lock, portMAX_DELAY);
  status.receiving = lastRx;
  fillInfo(status.live);
  // A finished image got the next id when it was saved
  status.live.id = lastRx ? nextId + 1 : nextId;
  status.syncs = dec->syncCount();
  status.headers = lastHeaders;
  status.revision = lastRev;
  xSemaphoreGive(lock);
}

// Decoder task only: forget the current picture and the audio waiting in the ring
static void resetReceiver()
{
  ringTail.store(ringHead.load());
  dec->reset();
  xSemaphoreTake(lock, portMAX_DELAY);
  status.receiving = false;
  status.live = SstvImageInfo();
  status.syncs = 0;
  xSemaphoreGive(lock);
  memset(liveImg, 0, IMAGE_PIXELS * sizeof(uint16_t));
}

static void sstvTask(void *)
{
  static int16_t chunk[CHUNK];
  int16_t *test = nullptr;              // Test audio being played instead of the radio
  size_t testPos = 0, testLen = 0;
  TickType_t testTick = 0;

  for (;;) {
    if (updQuiet()) vTaskDelete(NULL);    // an update takes the RAM
    bool restarted = restart.exchange(false);
    if (restarted) resetReceiver();

    int16_t *next = testNew.exchange(nullptr, std::memory_order_acquire);
    if (next) {
      test = next;
      testPos = 0;
      testLen = testNewSamples;
      resetReceiver();
      testTick = xTaskGetTickCount();
    }
    if (test) {
      // Switching SSTV off (or off and on) ends the test
      if (!active.load() || (restarted && !next) || testPos >= testLen) {
        free(test);
        test = nullptr;
        ringTail.store(ringHead.load());
        testBusy.store(false);
        continue;
      }
      size_t n = testLen - testPos < CHUNK ? testLen - testPos : CHUNK;
      dec->process(test + testPos, n);
      testPos += n;
      publish();
      vTaskDelayUntil(&testTick, pdMS_TO_TICKS(1000 * CHUNK / sstv::SAMPLE_RATE)); // Real time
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

  int16_t *freq = (int16_t *)ps_malloc(sstv::FREQ_CAPACITY * sizeof(int16_t));
  ring = (int16_t *)ps_malloc(RING_SAMPLES * sizeof(int16_t));
  liveImg = (uint16_t *)ps_calloc(IMAGE_PIXELS, sizeof(uint16_t));
  void *obj = ps_malloc(sizeof(sstv::Decoder));
  lock = xSemaphoreCreateMutex();
  bool ok = freq && ring && liveImg && obj && lock;
  for (int i = 0; i < SLOTS; i++) {
    slotImg[i] = (uint16_t *)ps_malloc(IMAGE_PIXELS * sizeof(uint16_t));
    ok = ok && slotImg[i];
  }
  if (ok) {
    dec = new (obj) sstv::Decoder();
    dec->begin(freq, sstv::FREQ_CAPACITY, liveImg);
    dec->onImage = onImage;
    ok = xTaskCreatePinnedToCore(sstvTask, "sstv", 8192, NULL, 1, NULL, 0) == pdPASS;
  }
  // Nothing is freed on failure: it cannot happen on a board with its PSRAM, and no retry follows
  failed = !ok;
  done = ok;
  return ok;
}

void sstvSetActive(bool on)
{
  if (on == active.load()) return;
  if (on) {
    if (!allocate()) return;
    viewIndex = 0;
    restart.store(true);
  }
  active.store(on, std::memory_order_release);
}

bool sstvIsActive() { return active.load(); }

void sstvFeed(float sample)
{
  if (!active.load(std::memory_order_acquire)) return;
  uint32_t head = ringHead.load(std::memory_order_relaxed);
  ring[head & (RING_SAMPLES - 1)] = (int16_t)lroundf(constrain(sample, -32767.0f, 32767.0f));
  ringHead.store(head + 1, std::memory_order_release);
}

void sstvGetStatus(SstvStatus &out)
{
  out = SstvStatus();
  if (!lock) return;
  xSemaphoreTake(lock, portMAX_DELAY);
  out = status;
  xSemaphoreGive(lock);
  out.active = active.load();
}

int sstvImageCount() { return savedCount; }

bool sstvGetImage(int index, SstvImageInfo &info, const uint16_t **pixels)
{
  if (!lock) return false;
  xSemaphoreTake(lock, portMAX_DELAY);
  bool ok = index >= 0 && index < savedCount;
  if (ok) {
    int slot = (newestSlot - index + SLOTS) % SLOTS;
    info = slotInfo[slot];
    if (pixels) *pixels = slotImg[slot];
  }
  xSemaphoreGive(lock);
  return ok;
}

const uint16_t *sstvLivePixels() { return liveImg; }

void sstvBrowse(int dir)
{
  int n = savedCount + 1;
  viewIndex = (viewIndex + (dir > 0 ? 1 : n - 1)) % n;
}

int sstvViewIndex() { return viewIndex <= savedCount ? viewIndex : 0; }

//
// Web
//

static void appendInfo(String &out, const SstvImageInfo &i)
{
  const sstv::ModeInfo &m = sstv::modeInfo((sstv::Mode)i.mode);
  char item[200];
  snprintf(item, sizeof(item),
    "{\"id\":%lu,\"mode\":\"%s\",\"vis\":%u,\"w\":%u,\"h\":%u,\"lines\":%u,\"offset\":%d,\"ppm\":%d,\"epoch\":%lu}",
    (unsigned long)i.id, i.mode ? m.name : "", m.vis, m.width, m.height, i.lines, i.offsetHz, i.slantPpm,
    (unsigned long)i.epoch);
  out += item;
}

static void handleStatus(AsyncWebServerRequest *request)
{
  SstvStatus st;
  sstvGetStatus(st);
  char head[140];
  snprintf(head, sizeof(head), "{\"active\":%s,\"test\":%s,\"rx\":%s,\"syncs\":%u,\"rev\":%lu,\"headers\":%lu,\"live\":",
    sstvIsActive() ? "true" : "false", testBusy.load() ? "true" : "false", st.receiving ? "true" : "false", st.syncs,
    (unsigned long)st.revision, (unsigned long)st.headers);
  String out = head;
  appendInfo(out, st.live);
  out += ",\"images\":[";
  SstvImageInfo info;
  for (int i = 0; sstvGetImage(i, info, NULL); i++) {
    if (i) out += ",";
    appendInfo(out, info);
  }
  out += "]}";
  AsyncWebServerResponse *response = request->beginResponse(200, "application/json", out);
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

// Rows of an image as little-endian RGB565, sstv::MAX_WIDTH pixels each. id 0: the live image
static void handleImage(AsyncWebServerRequest *request)
{
  uint32_t id = request->hasParam("id") ? strtoul(request->getParam("id")->value().c_str(), NULL, 10) : 0;
  long from = request->hasParam("from") ? request->getParam("from")->value().toInt() : 0;

  const uint16_t *pixels = NULL;
  int rows = 0;
  if (!id) {
    SstvStatus st;
    sstvGetStatus(st);
    pixels = sstvLivePixels();
    rows = st.live.lines;
  } else {
    SstvImageInfo info;
    const uint16_t *p = NULL;
    for (int i = 0; sstvGetImage(i, info, &p); i++) {
      if (info.id != id) continue;
      pixels = p;
      rows = info.lines;
      break;
    }
    if (!pixels) {
      request->send(404, "text/plain", "no such image");
      return;
    }
  }
  if (rows > sstv::MAX_HEIGHT) rows = sstv::MAX_HEIGHT;
  if (!pixels || from < 0 || from >= rows) {
    request->send(204);
    return;
  }

  const uint8_t *data = (const uint8_t *)(pixels + from * sstv::MAX_WIDTH);
  size_t len = (rows - from) * sstv::MAX_WIDTH * sizeof(uint16_t);
  AsyncWebServerResponse *response = request->beginResponse("application/octet-stream", len,
    [data, len](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
      size_t n = len - index < maxLen ? len - index : maxLen;
      memcpy(buffer, data + index, n);
      return n;
    });
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

//
// POST /api/sstv/test (LAN and firmware-update rights only, like /api/ota): a 16-bit mono 6 kHz
// WAV is played into the decoder in real time in place of the radio's audio, to test reception
//

// The upload being received. Web server task only
static AsyncWebServerRequest *testOwner = NULL, *testDone = NULL;
static uint8_t *testBuf = NULL;
static size_t testBytes = 0;

struct TestError { int code; const char *why; };

static void testDrop()
{
  free(testBuf);
  testBuf = NULL;
  testOwner = NULL;
}

// Remember the first error in the request (freed with it)
static void testFail(AsyncWebServerRequest *request, int code, const char *why)
{
  if (!request->_tempObject) {
    TestError *e = (TestError *)malloc(sizeof(TestError));
    if (e) { e->code = code; e->why = why; }
    request->_tempObject = e;
  }
  if (testOwner == request) testDrop();
}

// Moves the samples to the start of the buffer. Returns their number, 0: not a usable WAV
static size_t testParseWav(uint8_t *buf, size_t len)
{
  auto le16 = [buf](size_t at) { return (uint32_t)(buf[at] | (buf[at + 1] << 8)); };
  auto le32 = [le16](size_t at) { return le16(at) | (le16(at + 2) << 16); };
  if (len < 12 || memcmp(buf, "RIFF", 4) || memcmp(buf + 8, "WAVE", 4)) return 0;

  bool format = false;
  for (size_t at = 12; at + 8 <= len; ) {
    size_t size = le32(at + 4), left = len - at - 8;
    if (!memcmp(buf + at, "fmt ", 4) && size >= 16 && left >= 16) {
      // PCM, mono, 6 kHz, 16 bits
      format = le16(at + 8) == 1 && le16(at + 10) == 1 && le32(at + 12) == (uint32_t)sstv::SAMPLE_RATE &&
               le16(at + 22) == 16;
    } else if (!memcmp(buf + at, "data", 4)) {
      size_t n = (size < left ? size : left) / sizeof(int16_t);
      if (!format) return 0;
      memmove(buf, buf + at + 8, n * sizeof(int16_t));
      return n;
    }
    if (size >= left) break;
    at += 8 + size + (size & 1);
  }
  return 0;
}

static void testUpload(AsyncWebServerRequest *request, const String &filename, size_t index,
                       uint8_t *data, size_t len, bool final)
{
  if (request->_tempObject || webIsRemote(request) || !webAdminAllowed(request)) return;

  if (index == 0) {
    // A custom header makes browsers refuse this request coming from another web site
    if (!request->hasHeader("X-SSTV-Test")) return testFail(request, 400, "not confirmed");
    if (!sstvIsActive()) return testFail(request, 409, "select SSTV first");
    if (testOwner || testBusy.load()) return testFail(request, 409, "another test is running");
    testBuf = (uint8_t *)ps_malloc(TEST_MAX_BYTES);
    if (!testBuf) return testFail(request, 500, "no memory");
    testOwner = request;
    testBytes = 0;
    request->onDisconnect([request] () { if (testOwner == request) testDrop(); });
  }
  if (testOwner != request) return;

  if (len > TEST_MAX_BYTES - testBytes) return testFail(request, 413, "file too large");
  memcpy(testBuf + testBytes, data, len);
  testBytes += len;
  if (final) {
    size_t n = testParseWav(testBuf, testBytes);
    if (!n) return testFail(request, 400, "need a 16-bit mono 6000 Hz WAV");
    testNewSamples = n;
    testBusy.store(true);
    testNew.store((int16_t *)testBuf, std::memory_order_release);
    testBuf = NULL;
    testOwner = NULL;
    testDone = request;
  }
}

static void handleTest(AsyncWebServerRequest *request)
{
  if (webIsRemote(request)) return request->send(403, "text/plain", "local network only");
  if (!webAdminAllowed(request)) return webAdminRefuse(request);
  if (testDone == request) {
    testDone = NULL;
    request->send(200, "application/json", "{\"ok\":true}");
    return;
  }
  const TestError *e = (const TestError *)request->_tempObject;
  char json[100];
  snprintf(json, sizeof(json), "{\"ok\":false,\"error\":\"%s\"}", e ? e->why : "no file received");
  request->send(e ? e->code : 400, "application/json", json);
}

void sstvRegisterWeb(AsyncWebServer &server)
{
  // The longer path first: a handler for "/api/sstv" also matches below it
  server.on("/api/sstv/image", HTTP_GET, handleImage);
  server.on("/api/sstv/test", HTTP_POST, handleTest, testUpload);
  server.on("/api/sstv", HTTP_GET, handleStatus);
}

#endif // BOARD_V3S
