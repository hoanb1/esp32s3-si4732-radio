#ifndef TEST_AUDIO_H
#define TEST_AUDIO_H

//
// Test audio for a decoder (V3S): POST /api/<decoder>/test takes a 16-bit mono 6000 Hz WAV
// (LAN and firmware-update rights only, like /api/ota) that the decoder task plays in real time
// in place of the radio's audio
//

#include "Board.h"

#if defined(BOARD_V3S)

#include <atomic>
#include <stddef.h>
#include <stdint.h>

class AsyncWebServer;
class AsyncWebServerRequest;
class String;

class TestAudio {
public:
  // header: the request header that must be set; active: the decoder is selected
  TestAudio(const char *header, const char *notActive, bool (*active)())
    : header(header), notActive(notActive), active(active) {}

  void registerWeb(AsyncWebServer &server, const char *path);
  bool busy() const { return isBusy.load(); }   // From the upload until the audio has been played

  // Decoder task: a new recording (to be freed with free() and done()), or NULL
  int16_t *take(size_t *samples);
  void done() { isBusy.store(false); }

private:
  void upload(AsyncWebServerRequest *request, size_t index, uint8_t *data, size_t len, bool final);
  void finish(AsyncWebServerRequest *request);
  void drop();
  void fail(AsyncWebServerRequest *request, int code, const char *why);

  const char *header, *notActive;
  bool (*active)();

  // Handed to the decoder task
  std::atomic<int16_t *> next{nullptr};
  size_t nextSamples = 0;                       // Written before next
  std::atomic<bool> isBusy{false};

  // The upload being received. Web server task only
  AsyncWebServerRequest *owner = nullptr, *completed = nullptr;
  uint8_t *buf = nullptr;
  size_t bytes = 0;
};

#endif // BOARD_V3S
#endif // TEST_AUDIO_H
