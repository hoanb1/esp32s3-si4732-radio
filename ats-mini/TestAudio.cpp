#include "TestAudio.h"

#if defined(BOARD_V3S)

#include "Common.h"
#include "Utils.h"
#include "OnlineUpdate.h"
#include <ESPAsyncWebServer.h>

#define TEST_MAX_BYTES (2 * 1024 * 1024)  // 174 s of 6 kHz audio, longer than any SSTV mode

namespace {
struct TestError { int code; const char *why; };
}

int16_t *TestAudio::take(size_t *samples)
{
  int16_t *audio = next.exchange(nullptr, std::memory_order_acquire);
  if (audio) *samples = nextSamples;
  return audio;
}

void TestAudio::drop()
{
  free(buf);
  buf = NULL;
  owner = NULL;
}

// Remember the first error in the request (freed with it)
void TestAudio::fail(AsyncWebServerRequest *request, int code, const char *why)
{
  if (!request->_tempObject) {
    TestError *e = (TestError *)malloc(sizeof(TestError));
    if (e) { e->code = code; e->why = why; }
    request->_tempObject = e;
  }
  if (owner == request) drop();
}

// Moves the samples to the start of the buffer. Returns their number, 0: not a usable WAV
static size_t parseWav(uint8_t *buf, size_t len)
{
  auto le16 = [buf](size_t at) { return (uint32_t)(buf[at] | (buf[at + 1] << 8)); };
  auto le32 = [le16](size_t at) { return le16(at) | (le16(at + 2) << 16); };
  if (len < 12 || memcmp(buf, "RIFF", 4) || memcmp(buf + 8, "WAVE", 4)) return 0;

  bool format = false;
  for (size_t at = 12; at + 8 <= len; ) {
    size_t size = le32(at + 4), left = len - at - 8;
    if (!memcmp(buf + at, "fmt ", 4) && size >= 16 && left >= 16) {
      // PCM, mono, 6 kHz, 16 bits
      format = le16(at + 8) == 1 && le16(at + 10) == 1 && le32(at + 12) == 6000 && le16(at + 22) == 16;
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

void TestAudio::upload(AsyncWebServerRequest *request, size_t index, uint8_t *data, size_t len, bool final)
{
  if (request->_tempObject || webIsRemote(request) || !webAdminAllowed(request)) return;

  if (index == 0) {
    // A custom header makes browsers refuse this request coming from another web site
    if (!request->hasHeader(header)) return fail(request, 400, "not confirmed");
    if (!active()) return fail(request, 409, notActive);
    if (owner || isBusy.load()) return fail(request, 409, "another test is running");
    buf = (uint8_t *)ps_malloc(TEST_MAX_BYTES);
    if (!buf) return fail(request, 500, "no memory");
    owner = request;
    bytes = 0;
    request->onDisconnect([this, request] () { if (owner == request) drop(); });
  }
  if (owner != request) return;

  if (len > TEST_MAX_BYTES - bytes) return fail(request, 413, "file too large");
  memcpy(buf + bytes, data, len);
  bytes += len;
  if (final) {
    size_t n = parseWav(buf, bytes);
    if (!n) return fail(request, 400, "need a 16-bit mono 6000 Hz WAV");
    nextSamples = n;
    isBusy.store(true);
    next.store((int16_t *)buf, std::memory_order_release);
    buf = NULL;
    owner = NULL;
    completed = request;
  }
}

void TestAudio::finish(AsyncWebServerRequest *request)
{
  if (webIsRemote(request)) return request->send(403, "text/plain", "local network only");
  if (!webAdminAllowed(request)) return webAdminRefuse(request);
  if (completed == request) {
    completed = NULL;
    request->send(200, "application/json", "{\"ok\":true}");
    return;
  }
  const TestError *e = (const TestError *)request->_tempObject;
  char json[100];
  snprintf(json, sizeof(json), "{\"ok\":false,\"error\":\"%s\"}", e ? e->why : "no file received");
  request->send(e ? e->code : 400, "application/json", json);
}

void TestAudio::registerWeb(AsyncWebServer &server, const char *path)
{
  server.on(path, HTTP_POST, [this](AsyncWebServerRequest *request) { finish(request); },
    [this](AsyncWebServerRequest *request, const String &, size_t index, uint8_t *data, size_t len, bool final) {
      upload(request, index, data, len, final);
    });
}

#endif // BOARD_V3S
