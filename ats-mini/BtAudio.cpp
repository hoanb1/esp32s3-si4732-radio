#include "BtAudio.h"
#if ATS_BT_SPEAKER
#include "Common.h"
#include "BtAudio.h"
#include "Options.h"
#include "Storage.h"

#include <Preferences.h>
#include <strings.h>
#include <esp_log.h>
#include <EspBleClassic.h>
#include <PCMFlowBluetooth.h>

// 6 kHz ring (power of two): 1024 samples = 170 ms of audio
#define BT_RING        1024
#define BT_PREBUF      480    // 80 ms queued before the first packet, to ride out loop stalls
#define BT_IN_PER_PKT  16     // 128 frames at 48 kHz = 16 samples at 6 kHz, each held for 8 frames
#define BT_PCM_FRAMES  128    // 16 SBC blocks x 8 subbands
#define BT_SEARCH_S    10     // one inquiry per attempt
#define BT_RETRY_MS    8000   // pause between attempts
#define BT_MAX_PKT     8      // packets per loop pass, so the UI keeps running

static EspBleClassic bluetooth;
static SbcEncoder encoder;
static uint8_t encoded[SbcEncoder::maxEncodedBytesPerSbcFrame()];
static size_t encodedBytes = 0;
static uint32_t timestamp = 0;

// Written by the Bluetooth task, read by the loop task
static volatile bool connected = false, linking = false, streaming = false, codecReady = false;
static volatile bool foundPending = false;
static char foundAddr[20];

// Loop task only
static bool btOn = false, searching = false, playing = false, packetPending = false;
static char speakerName[32];
static uint32_t nextSearchMs = 0;
static int16_t ring[BT_RING];
static uint32_t head = 0, tail = 0;   // 6 kHz samples written / consumed
static float dc = 950.0f;

bool btAudioActive() { return btOn; }

bool btAudioWantedAtBoot() {
  return true;   // the speaker build always runs the controller
}

// Map the codec the speaker accepted onto the encoder settings (the same mapping as the PCMFlow example)
static SbcEncoder::ChannelMode toEncoderMode(EspBleClassicSbcChannelMode mode) {
  switch (mode) {
    case EspBleClassicSbcChannelMode::Mono: return SbcEncoder::ChannelMode::Mono;
    case EspBleClassicSbcChannelMode::DualChannel: return SbcEncoder::ChannelMode::DualChannel;
    case EspBleClassicSbcChannelMode::Stereo: return SbcEncoder::ChannelMode::Stereo;
    default: return SbcEncoder::ChannelMode::JointStereo;
  }
}

static void configureEncoder(const EspBleClassicA2dpCodecConfig &codec) {
  SbcEncoder::Config config;
  config.sampleRate = codec.sampleRate;
  config.channelMode = toEncoderMode(codec.sbcChannelMode);
  config.blockLength = codec.sbcBlockLength;
  config.subbands = codec.sbcSubbands;
  config.allocationMethod = codec.sbcAllocationMethod == EspBleClassicSbcAllocationMethod::Snr
                              ? SbcEncoder::AllocationMethod::Snr : SbcEncoder::AllocationMethod::Loudness;
  config.bitpool = codec.maximumBitpool;
  codecReady = encoder.begin(config);
  packetPending = false;
  timestamp = 0;
  Serial.printf("[BT] codec %luHz/%uch bitpool %u: %s\r\n", (unsigned long)codec.sampleRate, codec.channels,
                config.bitpool, codecReady ? "ready" : "failed");
}

static void startSearch() {
  EspBleClassicInquiryConfig cfg;
  cfg.durationSeconds = BT_SEARCH_S;
  searching = bluetooth.inquiry().start(cfg);
  Serial.printf("[BT] searching for \"%s\" (%u s): %s\r\n", speakerName, (unsigned)BT_SEARCH_S, searching ? "started" : "not started");
  if (!searching) nextSearchMs = millis() + BT_RETRY_MS;
}

void btAudioSetEnabled(bool on, const char *name) {
  if (!on) {
    if (!btOn) return;
    btOn = false;
    searching = false;
    playing = packetPending = false;
    connected = false;
    linking = false;
    streaming = false;
    codecReady = false;
    bluetooth.a2dpSource().disconnect();
    bluetooth.a2dpSource().end();
    bluetooth.end();
    encoder.end();
    Serial.println("[BT] speaker mode off");
    return;
  }
  strlcpy(speakerName, name, sizeof(speakerName));
  if (btOn) return;   // a new name is used for the next search

  esp_log_level_set("*", ESP_LOG_DEBUG);   // debug: the Bluetooth stack logs why a link drops
  EspBleClassicConfig cfg;
  cfg.deviceName = "ATS-Mini Radio";
  cfg.security.enabled = true;   // Just Works pairing: speakers ask for a bond before they accept an A2DP link
  cfg.security.ioCapability = EspBleClassicSecurityIoCapability::None;
  if (!bluetooth.begin(cfg)) {
    Serial.printf("[BT] begin failed: %s\r\n", bluetooth.lastErrorName());
    return;
  }

  bluetooth.onSecurityChanged([](const EspBleClassicSecurityChanged &s) {
    Serial.printf("[BT] pairing %s\r\n", s.success ? "ok" : "failed");
  });
  auto &src = bluetooth.a2dpSource();
  src.onConnected([](const EspBleClassicA2dpConnection &c) {
    connected = true;
    linking = false;
    Serial.printf("[BT] connected to %s\r\n", c.peerAddress.c_str());
  });
  src.onDisconnected([](const EspBleClassicA2dpConnection &) {
    connected = false;
    linking = false;
    streaming = false;
    codecReady = false;
    packetPending = false;
    Serial.println("[BT] disconnected");
    nextSearchMs = millis() + BT_RETRY_MS;
  });
  src.onCodecConfigured(configureEncoder);
  src.onStreamStateChanged([](const EspBleClassicA2dpStreamEvent &e) {
    streaming = e.state == EspBleClassicA2dpStreamState::Started;
    if (!streaming) packetPending = false;
  });

  auto &inq = bluetooth.inquiry();
  inq.onResult([](const EspBleClassicInquiryResult &r) {
    Serial.printf("[BT] seen %s name \"%s\" rssi %d\r\n", r.address.c_str(), r.name.c_str(), r.hasRssi ? r.rssi : 0);
    if (foundPending || r.address.length() == 0) return;
    if (strcasecmp(r.name.c_str(), speakerName) != 0) return;
    strlcpy(foundAddr, r.address.c_str(), sizeof(foundAddr));
    foundPending = true;
    Serial.printf("[BT] found \"%s\" at %s\r\n", r.name.c_str(), foundAddr);
  });
  inq.onComplete([](const EspBleClassicInquiryComplete &) {
    searching = false;   // loop task re-arms the retry timer
    Serial.println("[BT] search ended");
  });

  EspBleClassicA2dpSourceConfig sc;
  sc.sampleRate = 48000;
  sc.channelMode = EspBleClassicSbcChannelMode::JointStereo;
  sc.blockLength = 16;
  sc.subbands = 8;
  sc.allocationMethod = EspBleClassicSbcAllocationMethod::Loudness;
  sc.minimumBitpool = 2;
  sc.maximumBitpool = 53;
  if (!src.begin(sc)) {
    Serial.printf("[BT] A2DP source begin failed: %s\r\n", bluetooth.lastErrorName());
    bluetooth.end();
    return;
  }
  btOn = true;
  head = tail = 0;
  nextSearchMs = millis();
  Serial.printf("[BT] speaker mode on, looking for \"%s\"\r\n", speakerName);
}

// 6 kHz samples from the FT8 ADC path. Only one loop task writes and reads the ring.
void btAudioPush(float acc) {
  if (!btOn) return;
  dc += (acc - dc) * (1.0f / 2048.0f);
  float v = (acc - dc) * 32.0f;
  if (v > 32767.0f) v = 32767.0f;
  if (v < -32768.0f) v = -32768.0f;
  if (head - tail >= BT_RING) tail = head - BT_RING + BT_PREBUF;   // overrun: drop the oldest audio
  ring[head & (BT_RING - 1)] = (int16_t)lroundf(v);
  head++;
}

static void sendAudio(EspBleClassicA2dpSource &src) {
  static int16_t pcm[BT_PCM_FRAMES * 2];   // interleaved stereo; mono codecs use the left half
  for (int n = 0; n < BT_MAX_PKT; n++) {
    if (!packetPending) {
      const uint32_t avail = head - tail;
      if (avail < BT_IN_PER_PKT) { if (avail == 0) playing = false; return; }
      if (!playing) {
        if (avail < BT_PREBUF) return;
        playing = true;
      }
      const bool stereo = encoder.format().channels == 2;
      for (int i = 0; i < BT_IN_PER_PKT; i++) {
        const int16_t s = ring[(tail + i) & (BT_RING - 1)];
        for (int k = 0; k < 8; k++) {
          const int f = i * 8 + k;
          if (stereo) pcm[f * 2] = pcm[f * 2 + 1] = s;
          else pcm[f] = s;
        }
      }
      tail += BT_IN_PER_PKT;
      if (!encoder.encodeFrame(pcm, BT_PCM_FRAMES, encoded, sizeof(encoded), encodedBytes)) return;
      packetPending = true;
    }
    EspBleClassicEncodedAudioPacket packet;
    packet.timestamp = timestamp;
    packet.frameCount = 1;
    packet.data = encoded;
    packet.length = encodedBytes;
    const EspBleClassicAudioSendResult r = src.send(packet);
    if (r == EspBleClassicAudioSendResult::Accepted) {
      packetPending = false;
      timestamp += BT_PCM_FRAMES;
    } else if (r == EspBleClassicAudioSendResult::WouldBlock) {
      return;   // keep this packet and send it on the next pass
    } else {
      packetPending = false;
      Serial.printf("[BT] send failed: %u\r\n", (unsigned)r);
      return;
    }
  }
}

void btAudioService() {
  if (!btOn) return;
  bluetooth.update();
  auto &src = bluetooth.a2dpSource();
  if (foundPending) {
    foundPending = false;
    bluetooth.inquiry().stop();
    searching = false;
    linking = src.connect(foundAddr);
    Serial.printf("[BT] connecting to %s: %s\r\n", foundAddr, linking ? "requested" : "refused");
    if (!linking) nextSearchMs = millis() + BT_RETRY_MS;
  }
  if (!searching && !linking && !connected && millis() >= nextSearchMs) startSearch();
  if (streaming && codecReady) sendAudio(src);
}

const char *btAudioState() {
  if (!btOn) return "off";
  if (streaming) return "streaming";
  if (connected) return "connected";
  if (linking) return "connecting";
  if (searching) return "searching";
  return "waiting";
}

#endif // ATS_BT_SPEAKER
