#include "Layout-FT8.h"
#include "NavtexDecoder.h"
#include "PowerSave.h"
#include "Json.h"
#include "DigitalFreqs.h"
#include "Common.h"
#include "Themes.h"
#include "Utils.h"
#include "Menu.h"
#include "Draw.h"
#include "V3sUi.h"
#include "FreqUnit.h"
#include "Storage.h"
#include "Ft8Tx.h"
#include "Ft8Sync.h"
#include "OnlineUpdate.h"
#include "PskReporter.h"
#include "SstvRx.h"
#include "DecodeRx.h"
#include "WefaxRx.h"

#include "Si5351Ctl.h"
#include <Preferences.h>
#include <driver/i2s_std.h>
#include <WiFi.h>
#include <esp_timer.h>
static volatile uint32_t adcOverruns = 0;       // times the resampler task fell a whole raw ring behind
#if HAS_FT8_ADC
#include <soc/sens_struct.h>
#ifdef BOARD_V3S
#include <hal/adc_ll.h>
#include <esp_private/sar_periph_ctrl.h>
// ADC2 conversions the arbiter refused (WiFi owns the unit) or that were not finished in time
static volatile uint32_t adcBadReads = 0;
static volatile uint16_t adcLastGood = 0;
#ifdef BOARD_V3S
// Sample-interval histogram in microseconds (nominal 62.5): <50, 50-59, 60-65, 66-75, 76-125, >125
static volatile uint32_t adcDtHist[6] = {0};
static volatile uint32_t adcDtMax = 0;
#endif
#endif
#endif
#include <hal/misc.h>
#include <sys/time.h>
#include <stdarg.h>
#include <math.h>
#include <ft8_lib.h>
#include "AutoCal.h"
#include "Ft8Map.h"
#include <websdr_test1.h>

#define FT8_SAMPLE_RATE     6000
#define FT8_ADC_RATE        16000 // FT8_ADC_PIN sampled by a hardware timer (80 MHz / 5 / 1000), resampled 3/8 to 6 kHz
#define FT8_RS_UP           3
#define FT8_RS_DOWN         8
#define FT8_RS_TAPS         96    // taps per polyphase branch (prototype = 288 taps at 48 kHz)
#define FT8_RAW_RING        2048  // 128 ms of raw 16 kHz samples (the resampler drains it every 4 ms)
#define FT8_BLOCK_LATE      1000  // block numbers from here on: the slot start was missed
#define FT8_RING_BLOCKS     4     // 4 x 160 ms = 640 ms ring buffer (absorbs WiFi/I2C jitter without dropping blocks)
#define FT8_MAX_CANDIDATES  100
#define FT8_LDPC_ITERATIONS 35
#define FT8_MIN_SYNC_SCORE  4     // Catch all weak & moderate off-air FT8 signals
// A-priori CQ pass (ftx_decode_candidate_ap): for candidates that nearly decoded. On real 15 m slots it
// took the ESP32 decoder from 1 to 5 of jt9's 9 decodes, with no false decodes on real or noise slots,
// at 1-4 extra LDPC passes (~28 ms each) per slot.
#define FT8_AP_MAX_ERRORS   12    // try AP when normal BP ends with 1..12 parity errors
#define FT8_AP_MIN_SCORE    8     // and the candidate's sync score is at least this
#define FT8_ADC_VOLUME      48    // SI4732 volume for GPIO34 capture; the line out sits only ~0.1 V above the ADC floor, so louder clips
#define FT8_ADC_VPP_LO      300   // auto level: raise the SI4732 volume while the slot's mean block Vpp is below this
#define FT8_ADC_VPP_HI      600   // auto level: lower it while the mean block Vpp is above this

// Battery ADC reading (GPIO35), taken at boot before ADC1 switches to DMA mode
volatile uint16_t g_latestVbatRaw = 2400;

// The ADC buffers below hold 32-bit words and live in the 32-bit-only IRAM heap (~30 KB that
// nothing else uses): byte-addressable DRAM is what WiFi, lwIP and the web server run out of.
// IRAM only takes 32-bit integer loads/stores: never bytewise (no memset/memcpy), and no floats
// (FPU loads from IRAM raise LoadStoreError).
static void *iramAlloc(size_t bytes) {
  void *p = heap_caps_malloc(bytes, MALLOC_CAP_EXEC | MALLOC_CAP_32BIT);   // IRAM only
  if (!p) p = heap_caps_malloc(bytes, MALLOC_CAP_32BIT | MALLOC_CAP_INTERNAL);   // the ISR writes here: never PSRAM
  if (p) for (size_t i = 0; i < bytes / 4; i++) ((volatile uint32_t *)p)[i] = 0;
  return p;
}

// Lock-free 4-block ADC capture ring buffer in IRAM: two int16 samples per 32-bit word
// (4 * 960 * 2 bytes). Only blkGet()/blkSet() touch it, with whole-word loads and stores.
// volatile: keeps the compiler from narrowing reads to 16-bit loads, which IRAM rejects
static volatile uint32_t *adcBuf = NULL;
static inline int32_t blkGet(uint8_t b, int i) {
  uint32_t w = adcBuf[b * (FT8_BLOCK_SAMPLES / 2) + (i >> 1)];
  return (int16_t)((i & 1) ? (w >> 16) : (w & 0xFFFF));
}
static inline void blkSet(uint8_t b, int i, int32_t v) {
  if (v > 32767) v = 32767;
  if (v < -32768) v = -32768;
  volatile uint32_t *p = &adcBuf[b * (FT8_BLOCK_SAMPLES / 2) + (i >> 1)];
  uint32_t w = *p;
  w = (i & 1) ? ((w & 0x0000FFFFu) | ((uint32_t)(uint16_t)v << 16)) : ((w & 0xFFFF0000u) | (uint16_t)v);
  *p = w;
}
static volatile uint8_t adcWriteBlock = 0;
static volatile uint8_t adcReadBlock = 0;
static volatile uint8_t readyBufIdx = 0;
static volatile uint32_t adcDroppedBlocks = 0;
static volatile uint32_t adcBlockCounter[FT8_RING_BLOCKS];
static volatile uint32_t adcBlockSlot[FT8_RING_BLOCKS];   // 15 s slot id the block belongs to
static volatile uint16_t adcBlockIndex[FT8_RING_BLOCKS];  // block number within that slot (0 = starts at :00.0)
static volatile uint32_t adcTotalBlocks = 0;
static hw_timer_t *adcTimer = NULL;
static volatile bool adcRunning = false;
static volatile uint32_t *adcRaw = NULL;                   // FT8_RAW_RING 12-bit samples, two per IRAM word
static volatile uint32_t adcRawHead = 0;                   // total raw samples written by the timer ISR
static volatile uint32_t adcClkSlot = 0xFFFFFFFF;          // last slot boundary the capture aligned to,
static volatile uint32_t adcClkRaw = 0;                    // the raw sample index taken at that boundary,
static volatile uint16_t adcClkTail = 0;                   // and the partial block it cut (720 at 6000 Hz)
static uint32_t monSlotId = 0xFFFFFFFF;                     // slot currently being collected into liveMon
static bool monSlotUsable = false;                           // false if the slot start was missed
static uint32_t lastBiasRecoverSlot = 0;                    // slot of the last SSB patch / bias recovery

// Web audio: continuous 6 kHz mu-law ring read by absolute sample number, so consecutive
// /api/audio requests join without gaps or repeats. This board has no spare heap for it (WiFi
// stalls below ~40 KB free), so while someone listens the ring borrows the tail of the FT8
// waterfall magnitude buffer: the waterfall keeps running on the rows left in front of it, and
// FT8 decoding (which needs all 79 symbols) pauses until WEB_AUD_IDLE_MS after the last request.
// The V3S has PSRAM: its ring is separate and decoding keeps running while someone listens.
#define WEB_AUD_RING_MAX    16384 // 2.7 s
#define WEB_AUD_IDLE_MS     3000
static uint8_t *volatile webAudRing = NULL;
static volatile uint32_t webAudMask = 0;
static volatile uint32_t webAudHead = 0;                    // total samples written
static volatile uint32_t webAudLastReq = 0;                 // millis() of the last /api/audio request
static volatile bool webAudWanted = false;
static int webAudSavedMaxBlocks = 0;                         // liveMon.wf.max_blocks while the ring is borrowed
static bool webAudBorrowed = false;                          // the ring sits in the waterfall: no decoding
static float webAudDc = 950.0f;
// With the speaker muted outside FT8/FT4 the SI4732 level only feeds the browser: run it high, back off on clipping
#define WEB_AUD_VOLUME      63
#define WEB_AUD_VOLUME_MIN  30
static uint8_t webAudVolume = WEB_AUD_VOLUME;

// Live ADC signal statistics
static float lastAdcMean = 950.0f;
static int16_t lastAdcMin = 950;
static int16_t lastAdcMax = 950;
static int16_t lastAdcVpp = 0;
static float lastBlockRms = 10.0f;
static uint8_t ft8AudioLevel = 0;

// FT8 DSP Monitor (allocated once in ft8Init)
#if HAS_FT4
static monitor_t ft4Mon;
#endif
static monitor_t liveMon;
static bool monInitialized = false;
extern "C" {
  float g_ft8_dspFrame[1104]; // 960 samples for FFT + 1103 floats (522+581) for LDPC tov/toc
}
#ifdef BOARD_V3S
// The decoder runs on the other core and uses g_ft8_dspFrame while the STFT keeps going
static float stftFrame[FT8_BLOCK_SAMPLES + 2];
#define dspFrame stftFrame
static void ft8DecodeTask(void *);
static TaskHandle_t decTaskHandle = NULL;
#else
#define dspFrame g_ft8_dspFrame
#endif

static void ft8AbortDecode();   // stop a background decode before its monitor is reset

// Waterfall buffer (36 rows x 120 cols = 4,320 bytes, shared by Web UI and LCD)
#define WEB_WF_ROWS 36
static uint8_t webWf[WEB_WF_ROWS * 120];
static uint32_t webWfRowCount = 0;   // rows ever added, so /ws can send only the new ones

// Full-resolution web waterfall rows: every FFT bin (6.25 Hz, 200..2900 Hz), 4 bits per bin
// = level above the row median in 1.5 dB steps (-3 .. +19.5 dB). Row n of webWfRowCount lives at
// n % FT8_HIRES_ROWS.
#define HR_MAX_BINS 440
static uint8_t (*hrRows)[HR_MAX_BINS / 2] = NULL;   // heap, only while the hi-res web waterfall is on
static uint8_t hrMeta[FT8_HIRES_ROWS][2];   // block index within the FT8 slot (255 = not slot aligned), slot of the hour (0..239)
static uint16_t hrBins = 0, hrStored = 0;   // hrStored: rows in the buffer that have these bins

static void storeHiResRow(const uint8_t *mag, int numBins, uint32_t rowNo, uint8_t blockInSlot, uint8_t slotOfHour) {
  hrMeta[rowNo % FT8_HIRES_ROWS][0] = blockInSlot;
  hrMeta[rowNo % FT8_HIRES_ROWS][1] = slotOfHour;
  if (!hrRows) return;
  if (numBins > HR_MAX_BINS) numBins = HR_MAX_BINS;
  // Row median (0.5 dB units) from a histogram
  uint16_t hist[256] = {0};
  for (int b = 0; b < numBins; b++) hist[wf_read_u8(&mag[b])]++;
  int half = numBins / 2, acc = 0, med = 0;
  for (; med < 255; med++) { acc += hist[med]; if (acc > half) break; }
  // The level follows the median slowly so rows do not flicker in brightness; a step over 6 dB is taken at once
  static int level4 = 0;   // quarter units
  if (!hrStored || numBins != hrBins || abs(med * 4 - level4) > 48) level4 = med * 4;
  else level4 += (med * 4 - level4) / 4;
  med = (level4 + 2) / 4;
  uint8_t *dst = hrRows[rowNo % FT8_HIRES_ROWS];
  memset(dst, 0, HR_MAX_BINS / 2);
  for (int b = 0; b < numBins; b++) {
    int q = ((int)wf_read_u8(&mag[b]) - med + 6) / 3;
    if (q < 0) q = 0;
    if (q > 15) q = 15;
    dst[b >> 1] |= (b & 1) ? (q << 4) : q;
  }
  if (numBins != hrBins) hrStored = 0;
  hrBins = numBins;
  if (hrStored < FT8_HIRES_ROWS) hrStored++;
}
#define LCD_WF_ROWS 36
#define LCD_WF_COLS 120

// Decoded FT8 traffic log
static FT8MessageEntry ft8Traffic[FT8_MAX_TRAFFIC];
static int ft8TrafficCount = 0;
static uint32_t ft8TotalDecoded = 0;
int ft8RecentFreqs(uint16_t *out, int max) {
  int n = ft8TrafficCount < max ? ft8TrafficCount : max;
  for (int i = 0; i < n; i++) out[i] = ft8Traffic[i].freq;
  return n;
}

// System diagnostic log ring buffer for Web UI (/api/logs) - fixed char array avoids heap fragmentation

// FT8 slot timing & state
static uint32_t manualSlotSyncMs = 0;
static uint32_t epochBaseSec = 0;
static uint32_t epochBaseMs = 0;
static bool hasManualEpoch = false;
static bool slotDecoded = false;
static uint8_t monSlotGen = 0;    // slot grid the current capture started on (Ft8Sync)

// ADC spike filter: a sample more than spikeThr counts from both neighbours is replaced by their mean.
// At 6 kHz a loud 2-3 kHz tone also jumps that far between samples, so the threshold is adjustable
// (serial H<n>, 0 = off) and H A alternates on/off by slot to compare decode counts on the air.
static int16_t spikeThrSet = 300;      // configured threshold
static int16_t spikeThr = 300;         // threshold used for the current slot
static bool spikeAB = false;
static uint32_t spikeFixes = 0;        // samples changed in the current slot
static uint32_t abSlots[2] = {0, 0}, abDecodes[2] = {0, 0};   // [0] filter off, [1] filter on
static volatile bool ft8IsDecoding = false;
static uint32_t ft8LastDurationMs = 0;
static int ft8LastDecodeCount = 0;
#if defined(BOARD_V3S)
#define FT8_VIEW_DEFAULT FT8_VIEW_SPLIT   // Waterfall beside the decoded messages
#else
#define FT8_VIEW_DEFAULT FT8_VIEW_LOG     // Decoded message list
#endif
static uint8_t ft8ViewMode = FT8_VIEW_DEFAULT;
static uint8_t ft8DigitalMode = FT8_DIG_OFF;
static bool ft8SpeakerMuted = false;  // Speaker amplifier off (SI4732 keeps feeding ADC); toggled only by user mute
static uint8_t ft8AdcVolume = FT8_ADC_VOLUME;   // Speaker off by default in FT8/FT4 (the SI4732 runs loud for the ADC)
static bool ft8AdcAuto = true;                   // steer ft8AdcVolume from the measured GPIO34 level each slot
static uint32_t ft8VppSum = 0, ft8VppCnt = 0;    // block Vpp accumulated over the current slot
static bool ft8AudioStreamOn = false;
static uint32_t ft8AudioStreamSeq = 0;

// Hash table for FT8 nonstandard callsigns
static ftx_callsign_hash_interface_t callHashIf;
struct CallHashEntry {
  char call[12];
  uint32_t hash22;
  bool used;
};
static CallHashEntry callHashTable[32];

static void hashInit() {
  memset(callHashTable, 0, sizeof(callHashTable));
}

static void hashSave(const char *callsign, uint32_t n22) {
  uint32_t idx = (n22 * 2654435761UL) & 31;
  for (int i = 0; i < 32; i++) {
    int pos = (idx + i) & 31;
    if (!callHashTable[pos].used || callHashTable[pos].hash22 == n22 || strcmp(callHashTable[pos].call, callsign) == 0) {
      strncpy(callHashTable[pos].call, callsign, 11);
      callHashTable[pos].call[11] = '\0';
      callHashTable[pos].hash22 = n22;
      callHashTable[pos].used = true;
      return;
    }
  }
}

static bool hashLookup(ftx_callsign_hash_type_t hash_type, uint32_t hash, char *callsign) {
  int shift = (hash_type == FTX_CALLSIGN_HASH_12_BITS) ? 10 : (hash_type == FTX_CALLSIGN_HASH_10_BITS ? 12 : 0);
  for (int i = 0; i < 32; i++) {
    if (callHashTable[i].used && ((callHashTable[i].hash22 >> shift) == hash)) {
      strcpy(callsign, callHashTable[i].call);
      return true;
    }
  }
  return false;
}

void ft8GetCurrentUTC(uint8_t *h, uint8_t *m, uint8_t *s, uint16_t *msOut = NULL);

void ft8AddLog(const char *fmt, ...) {
  char buf[104];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);

  Serial.printf("%s\r\n", buf);   // the web radio log keeps it (when on)
}

// The last lines of the web radio log ("[]" while the log is off)
String ft8GetLogsJson() {
  String out = "[";
  char line[WEBLOG_LINE_LEN];
  uint32_t head = webLogHead();
  bool first = true;
  for (uint32_t seq = head > FT8_MAX_LOGS ? head - FT8_MAX_LOGS : 0; seq != head; seq++) {
    if (!webLogGet(seq, line, sizeof(line))) continue;
    if (!first) out += ",";
    out += "\"";
    jsonEscapeAppend(out, line);
    out += "\"";
    first = false;
  }
  out += "]";
  return out;
}

// Helper to get current UTC H:M:S and sub-second ms
void ft8GetCurrentUTC(uint8_t *h, uint8_t *m, uint8_t *s, uint16_t *msOut) {
  uint8_t ch = 0, cm = 0, cs = 0;
  uint16_t cms = 0;
  if (clockGetHMS(&ch, &cm, &cs, &cms)) {
    *h = ch;
    *m = cm;
    *s = cs;
    if (msOut) *msOut = cms;
    return;
  }
  if (hasManualEpoch) {
    uint32_t elapsedMs = millis() - epochBaseMs;
    uint32_t nowSec = epochBaseSec + elapsedMs / 1000;
    *h = (nowSec % 86400UL) / 3600UL;
    *m = (nowSec % 3600UL) / 60UL;
    *s = nowSec % 60UL;
    if (msOut) *msOut = elapsedMs % 1000;
    return;
  }
  uint32_t el = millis() - manualSlotSyncMs;
  uint32_t totSec = el / 1000;
  *h = (totSec / 3600) % 24;
  *m = (totSec / 60) % 60;
  *s = totSec % 60;
  if (msOut) *msOut = el % 1000;
}

uint8_t ft8GetCurrentSlotSecond() {
  uint8_t h = 0, m = 0, s = 0;
  ft8GetSlotTime(&h, &m, &s);
  return s % 15;
}

void ft8SyncSlotManual() {
  manualSlotSyncMs = millis();
  uint8_t h = 0, m = 0, s = 0;
  if (clockGetHMS(&h, &m, &s, NULL)) {
    uint8_t alignedSec = (s / 15) * 15;
    clockSet(h, m, alignedSec);
  } else if (hasManualEpoch) {
    uint32_t elapsedMs = millis() - epochBaseMs;
    uint32_t nowSec = epochBaseSec + elapsedMs / 1000;
    epochBaseSec = (nowSec / 15) * 15;
    epochBaseMs = millis();
  }
  ft8SyncReset();
  ft8AbortDecode();
  if (monInitialized) monitor_reset(&liveMon);
  slotDecoded = false;
  ft8AddLog("[INFO] FT8 slot timer aligned to :00");
}

void ft8SetEpochTime(uint32_t epoch, uint16_t ms) {
  if (epoch < 1700000000UL) return;
  uint8_t oh = 0, om = 0, os = 0;
  uint16_t oms = 0;
  ft8GetCurrentUTC(&oh, &om, &os, &oms);
  int32_t moved = (int32_t)(epoch % 86400UL) * 1000 + ms % 1000 - (((int32_t)oh * 3600 + om * 60 + os) * 1000 + oms);
  struct timeval tv = { (time_t)epoch, (suseconds_t)(ms % 1000) * 1000 };
  settimeofday(&tv, NULL);
  epochBaseSec = epoch;
  epochBaseMs = millis();
  hasManualEpoch = true;
  uint8_t h = (epoch % 86400UL) / 3600UL;
  uint8_t m = (epoch % 3600UL) / 60UL;
  uint8_t s = epoch % 60UL;
  clockSet(h, m, s);
  // The web page sets the time on every load: a clock that barely moved keeps its slot correction
  if (abs(moved) > 500) ft8SyncReset();
  ft8AddLog("[INFO] UTC clock set: %02u:%02u:%02u", h, m, s);
}

// 15 s slot id and position inside the slot from the corrected slot clock
static uint32_t ft8SlotId(uint32_t *msIntoSlot) {
  uint8_t h = 0, m = 0, s = 0;
  uint16_t ms = 0;
  ft8GetSlotTime(&h, &m, &s, &ms);
  uint32_t daySec = (uint32_t)h * 3600UL + (uint32_t)m * 60UL + s;
  if (msIntoSlot) *msIntoSlot = (daySec % 15) * 1000UL + ms;
  return daySec / 15;
}

// Crystal-timed ADC capture: a hardware timer interrupt reads GPIO34 at exactly 16 kHz straight from the
// SAR ADC registers (pipelined: collect the previous conversion, start the next one), and a task resamples
// 16 kHz -> 6 kHz with a polyphase FIR (low-pass ~2.75 kHz). Blocks of 960 samples (one FT8 symbol) are
// tagged with their slot id and index; block 0 starts at the input sample taken at the slot start.
static float rsTaps[FT8_RS_UP][FT8_RS_TAPS];   // DRAM: the FPU cannot load floats from IRAM
static float rsHist[FT8_RS_TAPS];

static void rsDesign() {
  const int n = FT8_RS_UP * FT8_RS_TAPS;
  const float fs = (float)FT8_ADC_RATE * FT8_RS_UP;   // 48 kHz prototype rate
  const float fc = 2750.0f / fs;                      // cycles per sample
  float proto[FT8_RS_UP * FT8_RS_TAPS];
  float sum = 0.0f;
  for (int i = 0; i < n; i++) {
    float m = i - (n - 1) / 2.0f;
    float sinc = (fabsf(m) < 1e-6f) ? 2.0f * fc : sinf(2.0f * (float)M_PI * fc * m) / ((float)M_PI * m);
    float w = 0.54f - 0.46f * cosf(2.0f * (float)M_PI * i / (n - 1));
    proto[i] = sinc * w;
    sum += proto[i];
  }
  for (int i = 0; i < n; i++) rsTaps[i % FT8_RS_UP][i / FT8_RS_UP] = proto[i] * FT8_RS_UP / sum;
}

#if HAS_FT8_ADC && defined(BOARD_V3S)
static const uint32_t FT8_ADC2_CH = FT8_ADC_PIN - 11;   // ESP32-S3: GPIO11..20 are ADC2_CH0..9
#endif

static void IRAM_ATTR adcTimerIsr() {
#if HAS_FT8_ADC
#ifdef BOARD_V3S
  static uint32_t lastUs = 0;
  uint32_t us = (uint32_t)esp_timer_get_time();
  if (lastUs) {
    uint32_t dt = us - lastUs;
    int bin = dt < 50 ? 0 : dt < 60 ? 1 : dt <= 65 ? 2 : dt <= 75 ? 3 : dt <= 125 ? 4 : 5;
    adcDtHist[bin] = adcDtHist[bin] + 1;
    if (dt > adcDtMax) adcDtMax = dt;
  }
  lastUs = us;
  // ADC2 is shared with WiFi: a refused or unfinished conversion repeats the previous sample
  uint32_t r = HAL_FORCE_READ_U32_REG_FIELD(SENS.sar_meas2_ctrl2, meas2_data_sar);
  if (SENS.sar_meas2_ctrl2.meas2_done_sar && (r >> 14) == 0) adcLastGood = r & 0x0FFF;
  else adcBadReads = adcBadReads + 1;
  uint16_t v = adcLastGood;
  // Reselect pin and 0 dB each time: other ADC users (battery reading, driver) clear the channel bitmap
  SENS.sar_atten2 = SENS.sar_atten2 & ~(0x3u << (FT8_ADC2_CH * 2));
  SENS.sar_meas2_ctrl2.sar2_en_pad = 1u << FT8_ADC2_CH;
  SENS.sar_meas2_ctrl2.meas2_start_sar = 0;
  SENS.sar_meas2_ctrl2.meas2_start_sar = 1;
#else
  static uint16_t vbatDiv = 0;
  static uint8_t vbatPhase = 0;
  static uint16_t lastAudio = 2048;
  uint16_t v;
  if (vbatPhase) {
    // Collect the VBAT (GPIO35 / ADC1_CH7) sample and switch back to audio (GPIO34 / ADC1_CH6)
    g_latestVbatRaw = (uint16_t)HAL_FORCE_READ_U32_REG_FIELD(SENS.sar_meas_start1, meas1_data_sar);
    SENS.sar_meas_start1.sar1_en_pad = (1 << 6);
    vbatPhase = 0;
    v = lastAudio;
  } else {
    v = (uint16_t)HAL_FORCE_READ_U32_REG_FIELD(SENS.sar_meas_start1, meas1_data_sar);
    lastAudio = v;
    if (++vbatDiv >= FT8_ADC_RATE) {
      vbatDiv = 0;
      vbatPhase = 1;
      SENS.sar_meas_start1.sar1_en_pad = (1 << 7);  // ADC1_CH7 = GPIO35 (PIN_VBAT)
    }
  }
  SENS.sar_meas_start1.meas1_start_sar = 0;
  SENS.sar_meas_start1.meas1_start_sar = 1;
#endif
  uint32_t h = adcRawHead;
  // Two samples per word; the reader only reads words, so this read-modify-write cannot lose one
  volatile uint32_t *p = &adcRaw[(h & (FT8_RAW_RING - 1)) >> 1];
  *p = (h & 1) ? ((*p & 0x0000FFFFu) | ((uint32_t)v << 16)) : ((*p & 0xFFFF0000u) | v);
  adcRawHead = h + 1;
#endif
}

// G.711 mu-law: 8 bits per sample with ~13-bit dynamic range
static uint8_t linearToUlaw(int32_t x) {
  uint8_t sign = 0;
  if (x < 0) { x = -x; sign = 0x80; }
  if (x > 32635) x = 32635;
  x += 0x84;
  int exp = 7;
  for (int mask = 0x4000; (x & mask) == 0 && exp > 0; mask >>= 1) exp--;
  return ~(sign | (exp << 4) | ((x >> (exp + 3)) & 0x0F));
}

#ifdef BOARD_V3S
// WiFi activity corrupts some ADC2 conversions without flagging them (bursts about every beacon, 102 ms):
// a sample far outside the recent signal level repeats the last good one. A change that lasts longer
// than DESPIKE_MAX_HOLD samples is a real level change and is accepted.
#define DESPIKE_MAX_HOLD 64                 // 4 ms at 16 kHz
static volatile uint32_t adcSpikeSamples = 0;
static float despikeRaw(float s) {
  static float mean = 2048.0f, dev = 100.0f, good = 2048.0f;
  static int held = 0;
  float d = fabsf(s - mean);
  if (d > fmaxf(6.0f * dev, 100.0f) && held < DESPIKE_MAX_HOLD) {
    held++;
    adcSpikeSamples = adcSpikeSamples + 1;
    return good;
  }
  if (held >= DESPIKE_MAX_HOLD) { mean = s; d = 0.0f; }
  held = 0;
  mean += (s - mean) * (1.0f / 256.0f);
  dev += (d - dev) * (1.0f / 1024.0f);
  return good = s;
}
#endif

static void adcTask(void *arg) {
  uint32_t tail = adcRawHead;           // next raw sample to consume (absolute index)
  uint32_t histCount = 0;
  int histPos = 0;
  uint64_t outIdx = 0;                  // absolute output sample index
  uint64_t inBase = tail;               // raw index corresponding to output 0
  uint16_t sampleIdx = 0;
  uint16_t blockInSlot = 0;
  uint32_t slotId = 0xFFFFFFFF;
  uint32_t pendSlot = 0xFFFFFFFF;
  uint32_t pendInIdx = 0;               // raw index taken at the slot boundary
  bool pendLate = false;                // the grid jumped: this boundary is long past
  const uint32_t groupDelay = (FT8_RS_TAPS - 1) / 2;   // FIR delay in raw samples

  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(4));
    if (updQuiet()) {                     // an update takes the RAM: capture ends until the restart
      if (adcTimer) { timerStop(adcTimer); timerEnd(adcTimer); adcTimer = NULL; }
      adcRunning = false;
      vTaskDelete(NULL);
    }
    if (!adcRunning) { tail = adcRawHead; continue; }

    // Locate the next slot boundary in the raw stream
    uint32_t msInto = 0;
    uint32_t nowSlot = ft8SlotId(&msInto);
    uint32_t head = adcRawHead;
    if (nowSlot != slotId && nowSlot != pendSlot) {
      pendSlot = nowSlot;
      pendInIdx = head - msInto * (FT8_ADC_RATE / 1000);
      pendLate = msInto > 300;
    }
    if (head - tail > FT8_RAW_RING - 64) {   // overrun: skip ahead and restart the resampler there
      tail = head - (FT8_RAW_RING - 64);
      inBase = tail;
      outIdx = 0;
      histCount = 0;
      histPos = 0;
      adcOverruns = adcOverruns + 1;
    }

    while (tail != head) {
      uint32_t rw = adcRaw[(tail & (FT8_RAW_RING - 1)) >> 1];
      float raw = (float)((tail & 1) ? (rw >> 16) : (rw & 0xFFFF));
#ifdef BOARD_V3S
      raw = despikeRaw(raw);
#endif
      rsHist[histPos] = raw;
      histPos = (histPos + 1) % FT8_RS_TAPS;
      if (histCount < FT8_RS_TAPS) histCount++;
      uint32_t newest = tail;
      tail++;

      // Emit every output whose newest needed input is available: m = floor(8n/3)
      for (;;) {
        uint64_t prod = (outIdx + 1) * FT8_RS_DOWN;
        uint32_t m = (uint32_t)(inBase + prod / FT8_RS_UP);
        if ((int32_t)(m - newest) > 0) break;
        int phase = prod % FT8_RS_UP;
        outIdx++;
        if (histCount < FT8_RS_TAPS) continue;
        float acc = 0.0f;
        int k = (histPos + FT8_RS_TAPS - 1 - (int)(newest - m)) % FT8_RS_TAPS;
        for (int q = 0; q < FT8_RS_TAPS; q++) {
          acc += rsTaps[phase][q] * rsHist[k];
          if (--k < 0) k = FT8_RS_TAPS - 1;
        }

        // New slot: start block 0 at the output that corresponds to the boundary input sample
        if (pendSlot != 0xFFFFFFFF && (int32_t)(m - (pendInIdx + groupDelay)) >= 0) {
          adcClkTail = sampleIdx;
          adcClkRaw = pendInIdx;
          adcClkSlot = pendSlot;
          slotId = pendSlot;
          pendSlot = 0xFFFFFFFF;
          sampleIdx = 0;
          blockInSlot = pendLate ? FT8_BLOCK_LATE : 0;
        }

        uint8_t wBuf = adcWriteBlock;
        blkSet(wBuf, sampleIdx, (int32_t)lroundf(acc));
        uint8_t *ring = webAudRing;
#ifdef BOARD_V3S
        sstvFeed(acc);
        textRxFeed(acc);
        wefaxFeed(acc);
        static bool webAudWas = false;
        if (ring && !webAudWas) webAudDc = acc;   // start at the present DC level: no thump
        webAudWas = ring != NULL;
#endif
        if (ring) {
          webAudDc += (acc - webAudDc) * (1.0f / 2048.0f);
          ring[webAudHead & webAudMask] = linearToUlaw(lroundf((acc - webAudDc) * 32.0f));
          webAudHead = webAudHead + 1;
        }
        if (++sampleIdx >= FT8_BLOCK_SAMPLES) {
          sampleIdx = 0;
          adcBlockCounter[wBuf] = adcTotalBlocks++;
          adcBlockSlot[wBuf] = slotId;
          adcBlockIndex[wBuf] = blockInSlot++;
          readyBufIdx = wBuf;
          uint8_t nextW = (wBuf + 1) % FT8_RING_BLOCKS;
          if (nextW != adcReadBlock) adcWriteBlock = nextW;
          else if (!slotDecoded && !ft8IsDecoding) adcDroppedBlocks++;
        }
      }
    }
  }
}

// ---- Digital audio input: Si4732 DOUT -> ESP32 I2S1 (master RX, 48 kHz 16-bit) ----
// ESP32 drives DCLK (GPIO21) and DFS (GPIO22); DOUT (Si4732 pin 16) goes to GPIO34. Each 3 frames are averaged into one
// 16 kHz sample (the Si4732 audio is already below 4 kHz) and written to the same raw ring as the SAR ADC ISR,
// scaled to 12 bits with a 2048 offset, so the resampler and everything after it are unchanged.
#define DIG_RATE    48000
static bool digWanted = false, digRunning = false;
static i2s_chan_handle_t digChan = NULL;
static volatile uint32_t digFrames = 0;
static volatile int16_t digPeak = 0;

bool audioDigitalWanted() {
  Preferences p; bool v = false;
  if (p.begin("radiocal", true)) { v = p.getBool("digin", false); p.end(); }
  return v;
}
bool audioDigitalOn() { return HAS_FT8_ADC && DIG_PIN_BCK >= 0 && audioDigitalWanted() && extRefActive(); }
void audioDigitalSet(bool on) {
  Preferences p;
  if (p.begin("radiocal", false)) { p.putBool("digin", on); p.end(); }
}
bool audioDigitalRunning() { return digRunning; }
uint32_t audioDigitalFrames() { return digFrames; }
int audioDigitalPeak(bool clear) { int v = digPeak; if (clear) digPeak = 0; return v; }

static void digTask(void *arg) {
  static int16_t buf[144 * 2];
  for (;;) {
    if (updQuiet()) {                     // gives the DMA buffers back too
      i2s_channel_disable(digChan);
      i2s_del_channel(digChan);
      digChan = NULL;
      digRunning = false;
      vTaskDelete(NULL);
    }
    size_t got = 0;
    if (i2s_channel_read(digChan, buf, sizeof(buf), &got, 100) != ESP_OK || got < 12) continue;
    int frames = got / 4;
    int16_t pk = 0;
    for (int i = 0; i + 2 < frames; i += 3) {
      int32_t s = ((int32_t)buf[i * 2] + buf[i * 2 + 2] + buf[i * 2 + 4]) / 3;
      int16_t a = s < 0 ? -s : s; if (a > pk) pk = a;
      uint16_t v = (uint16_t)((s >> 4) + 2048);
      uint32_t h = adcRawHead;
      volatile uint32_t *p = &adcRaw[(h & (FT8_RAW_RING - 1)) >> 1];
      *p = (h & 1) ? ((*p & 0x0000FFFFu) | ((uint32_t)v << 16)) : ((*p & 0xFFFF0000u) | v);
      adcRawHead = h + 1;
    }
    digFrames += frames;
    if (pk > digPeak) digPeak = pk;
  }
}

static bool digStart() {
  i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
  cc.dma_desc_num = 4; cc.dma_frame_num = 144;
  if (i2s_new_channel(&cc, NULL, &digChan) != ESP_OK) return false;
  i2s_std_config_t sc = {
    .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(DIG_RATE),
    .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
    .gpio_cfg = { .mclk = I2S_GPIO_UNUSED, .bclk = (gpio_num_t)DIG_PIN_BCK, .ws = (gpio_num_t)DIG_PIN_WS,
                  .dout = I2S_GPIO_UNUSED, .din = (gpio_num_t)FT8_ADC_PIN, .invert_flags = {0, 0, 0} },
  };
  if (i2s_channel_init_std_mode(digChan, &sc) != ESP_OK || i2s_channel_enable(digChan) != ESP_OK) return false;
  xTaskCreatePinnedToCore(digTask, "ft8_dig", 3072, NULL, 5, NULL, 1);
  digRunning = true;
  return true;
}

bool ft8AdcOwnsAdc1() {
#if defined(BOARD_V3S)
  return false;   // V3S audio is on ADC2 (GPIO11); ADC1 (PIN_VBAT = GPIO4) is free
#else
  return adcRunning && !digRunning;
#endif
}

static bool adcStart() {
#if !HAS_FT8_ADC
  return false;                                         // no audio wire on this board
#else
  // One regular read configures the pin's ADC channel, 0 dB attenuation, calibration and the RTC controller
  analogSetPinAttenuation(FT8_ADC_PIN, ADC_0db);
  analogRead(FT8_ADC_PIN);
#ifdef BOARD_V3S
  sar_periph_ctrl_adc_oneshot_power_acquire();          // keep the SAR ADC powered and clocked
  adc_ll_set_controller(ADC_UNIT_2, ADC_LL_CTRL_ARB);
#else
  SENS.sar_meas_wait2.force_xpd_sar = 3;                // keep the SAR ADC powered
  SENS.sar_meas_start1.meas1_start_force = 1;
  SENS.sar_meas_start1.sar1_en_pad_force = 1;
  SENS.sar_meas_start1.sar1_en_pad = (1 << 6);          // ADC1_CH6
  SENS.sar_meas_start1.meas1_start_sar = 0;
  SENS.sar_meas_start1.meas1_start_sar = 1;
#endif

  adcTimer = timerBegin(16000000);                      // 80 MHz / 5
  if (!adcTimer) return false;
  timerAttachInterrupt(adcTimer, &adcTimerIsr);
  // The auto-reload lands one count after the alarm, so the period is alarm + 1 ticks
  // (an alarm of 1000 measured 239760 samples per 15 s slot, i.e. 16 MHz / 1001)
  timerAlarm(adcTimer, 16000000 / FT8_ADC_RATE - 1, true, 0);
  adcRunning = true;
  return true;
#endif
}

void ft8StopForUpdate() {
#ifdef BOARD_V3S
  if (decTaskHandle) xTaskNotifyGive(decTaskHandle);   // an idle decoder wakes to end itself
#endif
}

void ft8Init() {
  if (monInitialized) return;

  hashInit();
  callHashIf.lookup_hash = hashLookup;
  callHashIf.save_hash = hashSave;

  // ADC buffers first, so they get the IRAM before the monitor's time-OSR halves (5.8 KB) do
  adcBuf = (volatile uint32_t *)iramAlloc(sizeof(uint32_t) * FT8_RING_BLOCKS * FT8_BLOCK_SAMPLES / 2);
  adcRaw = (volatile uint32_t *)iramAlloc(sizeof(uint32_t) * FT8_RAW_RING / 2);

  // Initialize FT8 DSP monitor: 200..2900 Hz @ 6000 Hz, time_osr=2, freq_osr=1. The local ft8_lib
  // (WF_NIBBLE) packs both half-symbol time offsets as 4-bit levels into one 85 x 433 byte plane,
  // the same RAM as 8-bit 1x1; offline tests on real slots gave 4.5x the decodes of 1x1.
  Serial.printf("[FT8] Before monitor: IRAM-only free=%u, largest 32bit=%u\r\n",
                (unsigned int)(heap_caps_get_free_size(MALLOC_CAP_32BIT) - heap_caps_get_free_size(MALLOC_CAP_8BIT)),
                (unsigned int)heap_caps_get_largest_free_block(MALLOC_CAP_32BIT));

  // FT8 stations use 200..3000 Hz audio; 2900 Hz keeps clear of the 3 kHz Nyquist edge
  monitor_config_t cfg;
  cfg.f_min = 200.0f;
  cfg.f_max = 2900.0f;
  cfg.sample_rate = FT8_SAMPLE_RATE;
  cfg.time_osr = 2;
  cfg.freq_osr = 1;
  cfg.protocol = FTX_PROTOCOL_FT8;

  monitor_init(&liveMon, &cfg);
  monInitialized = true;
#if HAS_FT4
  cfg.protocol = FTX_PROTOCOL_FT4;
  monitor_init(&ft4Mon, &cfg);
  if (!ft4Mon.wf.mag) Serial.println("[FT4] waterfall allocation failed");
#endif
  Serial.printf("[FT8] DSP Monitor ready: wf.mag=%p (%dx%d, time_osr=%d), free_heap=%u (8bit=%u)\r\n",
                liveMon.wf.mag, liveMon.wf.max_blocks, liveMon.wf.num_bins,
                liveMon.wf.time_osr, (unsigned int)ESP.getFreeHeap(),
                (unsigned int)heap_caps_get_free_size(MALLOC_CAP_8BIT));
  Serial.printf("[FT8] OSR halves=%p, IRAM-only free=%u\r\n", liveMon.half_buf,
                (unsigned int)(heap_caps_get_free_size(MALLOC_CAP_32BIT) - heap_caps_get_free_size(MALLOC_CAP_8BIT)));

  memset(webWf, 0, sizeof(webWf));

  // Configure PIN_VBAT attenuation and take an initial reading before adcStart() runs
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_VBAT, ADC_11db);
  g_latestVbatRaw = (uint16_t)analogRead(PIN_VBAT);

  // Start crystal-timed audio capture (stays off when HAS_FT8_ADC is 0)
  if (!adcBuf || !adcRaw) Serial.println("[FT8] ADC buffer allocation failed");
  rsDesign();
  digWanted = audioDigitalOn();
  bool adcOk = adcBuf && adcRaw && (digWanted ? digStart() : adcStart());
  if (digWanted) { adcRunning = true; Serial.printf("[FT8] digital audio input %s (I2S1 %d Hz, BCK %d WS %d DIN %d)\r\n", adcOk ? "running" : "FAILED", DIG_RATE, DIG_PIN_BCK, DIG_PIN_WS, FT8_ADC_PIN); }
  xTaskCreatePinnedToCore(adcTask, "ft8_adc", 2560, NULL, 5, NULL, 1);   // peak use ~1 KB (serial Z)
#ifdef BOARD_V3S
  xTaskCreatePinnedToCore(ft8DecodeTask, "ft8_dec", 12288, NULL, 1, &decTaskHandle, 0);
#endif
  Serial.printf("[FT8] ADC capture %s (%d Hz timer, resample %d/%d -> %d Hz)\r\n",
                adcOk ? "running" : HAS_FT8_ADC ? "FAILED" : "disabled (no audio input wired)", FT8_ADC_RATE, FT8_RS_UP, FT8_RS_DOWN, FT8_SAMPLE_RATE);

  if (HAS_FT8_ADC) ft8AddLog("[INFO] FT8 DSP receiver started on GPIO%d (6000 Hz, 200..2900 Hz)", FT8_ADC_PIN);
  else ft8AddLog("[INFO] FT8 receiver off: no audio input wired on this board");
}

static int g_lastRowAvgMag = 0;
static int g_lastRowMinMag = 0;
static int g_lastRowMaxMag = 0;
static float g_absNoiseFloor = 111.0f;

// Update shared Web UI & LCD waterfall (36 rows x 120 cols) from the block monitor_process just added
// (mon->row_db8 keeps its unquantized 8-bit magnitudes; the waterfall plane only holds 4-bit levels)
static void pushMonitorRowToWaterfalls(const monitor_t *mon, int blockIdx) {
  if (!mon || !mon->row_db8 || blockIdx < 0 || blockIdx >= mon->wf.max_blocks) return;
  const uint8_t *rowMag0 = mon->row_db8;
  int numBins = mon->wf.num_bins;

  // Compute row mean, min, max across the passband (0.5 dB units)
  int sumMag = 0;
  int minMag = 255;
  int maxMag = 0;
  for (int b = 0; b < numBins; b++) {
    int v = rowMag0[b];
    sumMag += v;
    if (v < minMag) minMag = v;
    if (v > maxMag) maxMag = v;
  }
  int avgMag = sumMag / (numBins > 0 ? numBins : 1);
  g_lastRowAvgMag = avgMag;
  g_lastRowMinMag = minMag;
  g_lastRowMaxMag = maxMag;

  // Calibrate absolute hardware ADC noise floor ONLY when audio RMS is at the quiet floor (RMS < 13.0)
  // At Vol=0 (Muted), RMS is ~10.8 and avgMag is ~110..111.
  if (lastBlockRms < 13.0f && avgMag >= 95 && avgMag <= 116) {
    g_absNoiseFloor = 0.85f * g_absNoiseFloor + 0.15f * (float)avgMag;
  }

  // Step 1: Compute per-column average and peak across the 120 columns (200..2900 Hz)
  uint8_t colAvg[120];
  uint8_t colPeak[120];
  for (int c = 0; c < 120; c++) {
    int bStart = (c * numBins) / 120;
    int bEnd = ((c + 1) * numBins) / 120;
    if (bEnd <= bStart) bEnd = bStart + 1;
    int s = 0;
    uint8_t pk = 0;
    for (int b = bStart; b < bEnd; b++) {
      uint8_t m = rowMag0[b];
      s += m;
      if (m > pk) pk = m;
    }
    colAvg[c] = (uint8_t)(s / (bEnd - bStart));
    colPeak[c] = pk;
  }

  // Step 2: Preserve harmonic peaks (2/3 peak + 1/3 avg) + RC high-pass bass compensation (+6 at 200Hz .. 0 at 1300Hz)
  // with light temporal smoothing so voice formants and music notes on AM/FM stand out vividly
  static uint8_t prevSmooth[120] = {0};
  int smoothCol[120];
  int sumComp = 0;
  for (int c = 0; c < 120; c++) {
    int bassComp = (c < 60) ? ((60 - c) / 10) : 0;
    int rawVal = ((int)colPeak[c] * 2 + (int)colAvg[c]) / 3 + bassComp;
    int cL = (c > 0) ? (c - 1) : 0;
    int cR = (c < 119) ? (c + 1) : 119;
    int rawL = ((int)colPeak[cL] * 2 + (int)colAvg[cL]) / 3 + ((cL < 60) ? ((60 - cL) / 10) : 0);
    int rawR = ((int)colPeak[cR] * 2 + (int)colAvg[cR]) / 3 + ((cR < 60) ? ((60 - cR) / 10) : 0);
    int freqSmoothed = (rawL + 2 * rawVal + rawR + 2) >> 2;
    if (prevSmooth[c] < 10) {
      prevSmooth[c] = (uint8_t)freqSmoothed;
    } else {
      prevSmooth[c] = (uint8_t)((3 * freqSmoothed + (int)prevSmooth[c] + 2) >> 2);
    }
    smoothCol[c] = prevSmooth[c];
    sumComp += smoothCol[c];
  }
  int meanSmooth = sumComp / 120;

  // Volume & Signal Envelope gain:
  // On real AM/FM stations (SNR=15..31 dB, Vol=36), RMS is 16..35 and avgMag is 117..130, with harmonic peaks +4..+20 above meanSmooth.
  int volGain = 0;
  int baseEnv = 0;
  if (!ft8SpeakerMuted && volume > 0 && (lastBlockRms > 13.0f || avgMag > (int)(g_absNoiseFloor + 2.0f))) {
    int dbAboveFloor = avgMag - (int)g_absNoiseFloor;
    if (dbAboveFloor < 1) dbAboveFloor = 1;
    if (dbAboveFloor > 45) dbAboveFloor = 45;
    volGain = ((int)volume * (14 + dbAboveFloor / 2)) / 36;
    if (volGain < 5) volGain = 5;
    if (volGain > 38) volGain = 38;
    baseEnv = ((int)volume * dbAboveFloor * 2) / 36;
    if (baseEnv > 75) baseEnv = 75;
  }

  // Scroll waterfall (WEB_WF_ROWS x 120 cols) down by 1 row
  memmove(&webWf[120], &webWf[0], (WEB_WF_ROWS - 1) * 120);
  bool slotAligned = (ft8DigitalMode == FT8_DIG_FT8 || ft8DigitalMode == FT8_DIG_FT4) &&
                     (currentMode == USB || currentMode == LSB) && monSlotUsable;
  storeHiResRow(rowMag0, numBins, webWfRowCount, slotAligned ? (uint8_t)blockIdx : 255, (uint8_t)(monSlotId % 240));
  webWfRowCount++;
  bool ssbMode = isSSB();
  for (int c = 0; c < 120; c++) {
    int audioVis = 0;
    if (ssbMode) {
      // On SSB (FT8), suppress flat white-noise floor so only real signals/tones above local passband mean light up
      int specDiff = smoothCol[c] - (meanSmooth + 3);
      if (specDiff > 0 && volGain > 0) {
        audioVis = specDiff * 14;
      }
    } else {
      // 1. Continuous Audio Spectrum + Harmonic Formant emphasis for AM/FM broadcast
      int aboveFloor = smoothCol[c] - (int)(g_absNoiseFloor + 2.0f);
      if (aboveFloor < 0) aboveFloor = 0;
      int specDiff = smoothCol[c] - (meanSmooth - 1);
      if (volGain > 0) {
        audioVis = (aboveFloor * 3 * (int)volume) / 36 + ((specDiff > 0) ? (specDiff * volGain) : 0);
        if (audioVis > 0 && audioVis < baseEnv) audioVis = baseEnv;
      }
    }

    // 2. Narrowband FT8 FSK tone detector (sharp 1-bin peak >= 4.0 dB above local neighborhood)
    int toneVis = 0;
    if ((int)colPeak[c] >= (int)(g_absNoiseFloor + 18.0f)) {
      int c0 = (c >= 3) ? (c - 3) : 0;
      int c1 = (c <= 116) ? (c + 3) : 119;
      int localSum = 0;
      for (int k = c0; k <= c1; k++) localSum += colAvg[k];
      int localBase = localSum / (c1 - c0 + 1);
      int toneDiff = (int)colPeak[c] - (localBase + 8);
      if (toneDiff > 0) {
        toneVis = toneDiff * 16;
      }
    }

    int vis = (toneVis > audioVis) ? toneVis : audioVis;
    if (vis > 255) vis = 255;
    webWf[c] = (uint8_t)vis;
  }
}


// Extract transmitting station callsign from unpacked FT8 message text
static void extractSenderCallsign(const char *msgText, char *outCall, size_t maxLen, bool *outIsCQ) {
  outCall[0] = '\0';
  *outIsCQ = false;

  char tmp[48];
  strncpy(tmp, msgText, sizeof(tmp) - 1);
  tmp[sizeof(tmp) - 1] = '\0';

  char *tok1 = strtok(tmp, " ");
  char *tok2 = strtok(NULL, " ");
  char *tok3 = strtok(NULL, " ");

  if (!tok1) return;

  if (strcmp(tok1, "CQ") == 0) {
    *outIsCQ = true;
    if (tok2) {
      // Check if tok2 has a digit (standard callsign) or is a modifier like "DX", "TEST", "POTA"
      bool hasDigit = false;
      for (const char *p = tok2; *p; p++) {
        if (*p >= '0' && *p <= '9') { hasDigit = true; break; }
      }
      const char *chosen = (!hasDigit && tok3) ? tok3 : tok2;
      strncpy(outCall, chosen, maxLen - 1);
      outCall[maxLen - 1] = '\0';
    } else {
      strncpy(outCall, "CQ", maxLen - 1);
    }
  } else if (tok2) {
    strncpy(outCall, tok2, maxLen - 1);
    outCall[maxLen - 1] = '\0';
  } else {
    strncpy(outCall, tok1, maxLen - 1);
    outCall[maxLen - 1] = '\0';
  }
}

#define FT8_JOB_RESULTS 32

struct Ft8Result { int8_t snr; bool ap; uint16_t freq; float dt; char text[40]; };

// One decode of one monitor: what it needs from the radio and what it found
struct Ft8Job {
  monitor_t *mon;
  bool isTest, background;
  char timeStr[12];
  int numBlocks, numCandidates, numTried, decoded, apDecodes, topScore, minLdpcErr, bestErrScore;
  uint16_t topFreqHz, bestErrFreqHz;
  float bestErrDt;
  uint32_t durationMs, syncMs, ldpcUs, ldpcMaxUs;
  uint8_t syncGen;
};

static float syncDt[FT8_JOB_RESULTS];   // DTs of the decode being applied (main loop only)
static int syncDtCount = 0;

typedef void (*Ft8Emit)(const Ft8Job *job, const Ft8Result *res);

static volatile bool decAbort = false;

static bool ft8PrepareJob(Ft8Job *job, monitor_t *mon, bool isTest) {
  if (!mon || !mon->wf.mag || mon->wf.num_blocks < 40) return false;
  *job = {};
  job->mon = mon;
  job->isTest = isTest;
  job->numBlocks = mon->wf.num_blocks;
  job->minLdpcErr = 999;
  job->syncGen = monSlotGen;
  uint8_t utcH = 0, utcM = 0, utcS = 0;
  ft8GetCurrentUTC(&utcH, &utcM, &utcS);
  snprintf(job->timeStr, sizeof(job->timeStr), "%02u:%02u:%02u", utcH, utcM, utcS);
  return true;
}

// Costas sync search + LDPC decoding (FT8 or FT4, per mon->wf.protocol). Touches only the job, the
// monitor and the LDPC scratch buffer, so it can run outside the main loop.
static void ft8Compute(Ft8Job *job, Ft8Emit emit) {
  monitor_t *mon = job->mon;
  const bool isTest = job->isTest;
  uint32_t t0 = millis();

  ftx_candidate_t candidates[FT8_MAX_CANDIDATES];
  int numCandidates = ftx_find_candidates(&mon->wf, FT8_MAX_CANDIDATES, candidates, FT8_MIN_SYNC_SCORE);
  job->syncMs = millis() - t0;
  job->numCandidates = numCandidates;
#ifdef BOARD_V3S
  if (!job->background) netPumpAudio();
#endif

  uint16_t seenHashes[32];
  int numSeen = 0;

  const float binHz = 1.0f / mon->symbol_period;   // 6.25 Hz (FT8) or 20.83 Hz (FT4)
  job->topScore = (numCandidates > 0) ? candidates[0].score : 0;
  job->topFreqHz = (numCandidates > 0) ? (uint16_t)roundf((mon->min_bin + candidates[0].freq_offset) * binHz) : 0;

  for (int i = 0; i < numCandidates && !decAbort; i++) {
    // Never exceed 1050 ms (live) or 1400 ms (test) so decoding ends before the next slot
    // (FT4 starts decoding at 6.14 s of its 7.5 s slot, so it gets less)
    if (millis() - t0 > (isTest ? 1400UL : mon->wf.protocol == FTX_PROTOCOL_FT4 ? 800UL : 1050UL)) break;
    job->numTried++;

    const ftx_candidate_t *cand = &candidates[i];
    ftx_message_t msg;
    ftx_decode_status_t status;

    uint32_t tc0 = micros();
#ifdef BOARD_V3S
    if (!job->background) netPumpAudio();   // a decode in the main loop takes about a second: keep web audio flowing
#endif
    bool ok = ftx_decode_candidate_ap(&mon->wf, cand, FT8_LDPC_ITERATIONS,
                                      cand->score >= FT8_AP_MIN_SCORE ? FT8_AP_MAX_ERRORS : 0, &msg, &status);
    uint32_t tc = micros() - tc0;
    job->ldpcUs += tc;
    if (tc > job->ldpcMaxUs) job->ldpcMaxUs = tc;
    if (status.ldpc_errors < job->minLdpcErr) {
      job->minLdpcErr = status.ldpc_errors;
      job->bestErrFreqHz = (uint16_t)roundf((mon->min_bin + cand->freq_offset + (float)cand->freq_sub / mon->wf.freq_osr) * binHz);
      job->bestErrDt = (cand->time_offset + (float)cand->time_sub / mon->wf.time_osr) * mon->symbol_period - (isTest ? 0.0f : 0.5f);
      job->bestErrScore = cand->score;
    }
    if (!ok) {
      continue;
    }

    // Deduplicate identical messages in the same slot
    bool duplicate = false;
    for (int h = 0; h < numSeen; h++) {
      if (seenHashes[h] == msg.hash) {
        duplicate = true;
        break;
      }
    }
    if (duplicate) continue;

    Ft8Result res;
    ftx_message_offsets_t offsets;
    ftx_message_rc_t rc = ftx_message_decode(&msg, &callHashIf, res.text, &offsets);
    if (rc != FTX_MESSAGE_RC_OK || res.text[0] == '\0') {
      continue;
    }

    if (numSeen < 32) seenHashes[numSeen++] = msg.hash;

    // Compute SNR (dB), DT (s), and Audio Frequency (Hz)
    // SNR in 2500 Hz from the re-encoded tones along the decoded path (WSJT-X style)
    res.snr = (int8_t)(int)lroundf(ftx_message_snr(&mon->wf, cand, &msg));

    float dtSec = (cand->time_offset + (float)cand->time_sub / mon->wf.time_osr) * mon->symbol_period - (isTest ? 0.0f : 0.5f);
    res.dt = roundf(dtSec * 10.0f) / 10.0f;
    res.freq = (uint16_t)roundf((mon->min_bin + cand->freq_offset + (float)cand->freq_sub / mon->wf.freq_osr) * binHz);
    res.ap = status.used_ap;

    job->decoded++;
    if (status.used_ap) job->apDecodes++;
    emit(job, &res);
  }

  job->durationMs = millis() - t0;
}

// Add one decoded message to the traffic list, the log and the reporters (main loop only)
static void ft8ApplyResult(const Ft8Job *job, const Ft8Result *res) {
  char senderCall[16];
  bool isCQ = false;
  extractSenderCallsign(res->text, senderCall, sizeof(senderCall), &isCQ);

  // Prepend newest message at index 0 of ft8Traffic[]
  if (ft8TrafficCount < FT8_MAX_TRAFFIC) {
    memmove(&ft8Traffic[1], &ft8Traffic[0], ft8TrafficCount * sizeof(FT8MessageEntry));
    ft8TrafficCount++;
  } else {
    memmove(&ft8Traffic[1], &ft8Traffic[0], (FT8_MAX_TRAFFIC - 1) * sizeof(FT8MessageEntry));
  }

  FT8MessageEntry *entry = &ft8Traffic[0];
  strncpy(entry->timeStr, job->timeStr, sizeof(entry->timeStr) - 1);
  entry->timeStr[sizeof(entry->timeStr) - 1] = '\0';
  entry->snr = res->snr;
  entry->dt = res->dt;
  entry->freq = res->freq;
  strncpy(entry->call, senderCall, sizeof(entry->call) - 1);
  entry->call[sizeof(entry->call) - 1] = '\0';
  strncpy(entry->msg, res->text, sizeof(entry->msg) - 1);
  entry->msg[sizeof(entry->msg) - 1] = '\0';
  entry->isCQ = isCQ;

  ft8TotalDecoded++;
  if (!job->isTest && syncDtCount < FT8_JOB_RESULTS) syncDt[syncDtCount++] = res->dt;

  Serial.printf("  %s | %+3ddB | %+4.1fs | %4uHz | %-8s | %s\r\n",
                job->timeStr, res->snr, entry->dt, res->freq, senderCall, res->text);
  ft8AddLog("[%s] %s | %+ddB | %uHz | %s", job->isTest ? "TEST" : "FT8", senderCall, res->snr, res->freq, res->text);
  if (!job->isTest) ft8TxOnDecode(res->text, res->snr);
  if (!job->isTest) pskrOnDecode(res->text, res->snr, res->freq);
  ft8MapAdd(res->text, res->snr);
}

// Statistics and log lines of a finished decode (main loop only)
static void ft8FinishJob(const Ft8Job *job) {
  const bool isTest = job->isTest;
  ft8LastDurationMs = job->durationMs;
  ft8LastDecodeCount = job->decoded;
  ft8IsDecoding = false;

  if (!isTest) {
    ft8SyncSlotDone(job->mon->wf.protocol == FTX_PROTOCOL_FT4, job->syncGen, job->decoded, syncDt, syncDtCount);
    syncDtCount = 0;
  }

  if (!isTest && spikeAB) {
    abSlots[spikeThr > 0]++;
    abDecodes[spikeThr > 0] += job->decoded;
  }
  Serial.printf("[FT8 %s] spike filter %s: %lu samples changed\r\n", isTest ? "TEST" : "LIVE",
                spikeThr > 0 ? "on" : "OFF", (unsigned long)spikeFixes);
  Serial.printf("[FT8 %s] %s %u kHz (BFO:%+d) | Decoded=%d (AP %d) in %lu ms (sync=%lu, ldpc=%lu/max%lu, cand=%d/%d, top=%d@%uHz, bestErr=%d@%uHz/DT%+4.1fs/sc%d, blk=%d, drop=%lu, Vpp=%d, RMS=%.1f)\r\n",
                isTest ? "TEST" : "LIVE", getCurrentBand()->bandName, currentFrequency, currentBFO,
                job->decoded, job->apDecodes, (unsigned long)job->durationMs, (unsigned long)job->syncMs, (unsigned long)(job->ldpcUs / 1000), (unsigned long)(job->ldpcMaxUs / 1000), job->numTried, job->numCandidates, job->topScore, job->topFreqHz,
                job->minLdpcErr, job->bestErrFreqHz, job->bestErrDt, job->bestErrScore, job->numBlocks, (unsigned long)adcDroppedBlocks, lastAdcVpp, lastBlockRms);
  if (job->decoded > 0 || isTest) {
    ft8AddLog("[INFO] %s decode done: %d messages (%lu ms, %d blocks)",
              isTest ? "TEST" : "LIVE", job->decoded, (unsigned long)job->durationMs, job->numBlocks);
  }
}

// Decode here and now, blocking the caller
static int ft8DecodeFromMonitor(monitor_t *mon, bool isTest) {
  Ft8Job job;
  if (!ft8PrepareJob(&job, mon, isTest)) return 0;

  ft8IsDecoding = true;
  ft8Compute(&job, ft8ApplyResult);
  ft8FinishJob(&job);

  // Discard ADC blocks queued during the decode (tail of this slot, not needed any more)
  adcReadBlock = adcWriteBlock;

  return job.decoded;
}

#ifdef BOARD_V3S
// Live decodes run in a low priority task on core 0, so the UI on core 1 never waits for them. The main
// loop owns the job while the state is idle or done, the task while it is running.
enum { DEC_IDLE, DEC_RUNNING, DEC_DONE };
static volatile uint8_t decState = DEC_IDLE;
static Ft8Job decJob;
static Ft8Result decResults[FT8_JOB_RESULTS];

static void ft8StoreResult(const Ft8Job *job, const Ft8Result *res) {
  if (job->decoded <= FT8_JOB_RESULTS) decResults[job->decoded - 1] = *res;
}

static void ft8DecodeTask(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (updQuiet()) {
      __atomic_store_n(&decState, DEC_IDLE, __ATOMIC_RELEASE);
      decTaskHandle = NULL;
      vTaskDelete(NULL);
    }
    ft8Compute(&decJob, ft8StoreResult);
    __atomic_store_n(&decState, DEC_DONE, __ATOMIC_RELEASE);
  }
}

static bool ft8DecoderBusy(const monitor_t *mon) {
  return __atomic_load_n(&decState, __ATOMIC_ACQUIRE) == DEC_RUNNING && decJob.mon == mon;
}

// Apply the results of a finished background decode. True when there are new messages or the
// "decoding" mark has to go.
static bool ft8CollectDecode() {
  if (__atomic_load_n(&decState, __ATOMIC_ACQUIRE) != DEC_DONE) return false;
  int n = min(decJob.decoded, FT8_JOB_RESULTS);
  for (int i = 0; i < n; i++) ft8ApplyResult(&decJob, &decResults[i]);
  ft8FinishJob(&decJob);
  decState = DEC_IDLE;
  return true;
}

static void ft8AbortDecode() {
  if (decState == DEC_IDLE) return;
  decAbort = true;
  for (int i = 0; i < 2000 && __atomic_load_n(&decState, __ATOMIC_ACQUIRE) == DEC_RUNNING; i++) delay(1);
  decAbort = false;
  if (decState != DEC_DONE) return;
  decState = DEC_IDLE;     // the results belong to the old setting: drop them
  ft8IsDecoding = false;
}

// Start a live decode; its messages arrive later through ft8CollectDecode()
static int ft8LiveDecode(monitor_t *mon) {
  if (!decTaskHandle) return ft8DecodeFromMonitor(mon, false);
  if (decState != DEC_IDLE || !ft8PrepareJob(&decJob, mon, false)) return 0;
  decJob.background = true;
  ft8IsDecoding = true;
  __atomic_store_n(&decState, DEC_RUNNING, __ATOMIC_RELEASE);
  xTaskNotifyGive(decTaskHandle);
  return 0;
}
#else
static bool ft8DecoderBusy(const monitor_t *) { return false; }
static bool ft8CollectDecode() { return false; }
static void ft8AbortDecode() {}
static int ft8LiveDecode(monitor_t *mon) { return ft8DecodeFromMonitor(mon, false); }
#endif

static volatile bool g_webTestDecodePending = false;
static volatile bool g_webRedrawPending = false;

void ft8RequestTestDecode() {
  g_webTestDecodePending = true;
}

void ft8RequestRedraw() {
  g_webRedrawPending = true;
}

// Web audio switched on or off: apply or drop the high listening level (FT8/FT4 keep their own level)
static void webAudioLevelChanged(bool on) {
  if (on) webAudVolume = WEB_AUD_VOLUME;
  if (ft8GetDigitalMode() == FT8_DIG_OFF && !autoCalActive()) ft8ApplyAudio();
}

// One ADC block while the high level is in use: step down when peaks reach the ADC rails or the
// +-1024 count range of the web stream, creep back up after 30 s of ample headroom
static void webAudioLevelGuard(int buf, int mean) {
  static uint32_t lastStep = 0, lastLoud = 0;
  int clipped = 0, peak = 0;
  for (int i = 0; i < FT8_BLOCK_SAMPLES; i++) {
    int v = blkGet(buf, i), dev = abs(v - mean);
    if (dev > peak) peak = dev;
    if (v >= 4050 || v <= 45 || dev >= 1000) clipped++;
  }
  uint32_t now = millis();
  if (peak >= 500) lastLoud = now;
  int step = 0;
  if (clipped >= 3 && now - lastStep >= 500 && webAudVolume > WEB_AUD_VOLUME_MIN) step = -3;
  else if (webAudVolume < WEB_AUD_VOLUME && now - lastLoud >= 30000 && now - lastStep >= 30000) step = 1;
  if (!step) return;
  int v = webAudVolume + step;
  webAudVolume = v < WEB_AUD_VOLUME_MIN ? WEB_AUD_VOLUME_MIN : v;
  lastStep = now;
  ft8ApplyAudio();
}

// Lend the tail of the FT8 waterfall buffer to web audio while someone listens, and take it back when they stop
static void webAudioService() {
  bool listening = webAudWanted && millis() - webAudLastReq < WEB_AUD_IDLE_MS;
#if !FT8_WEB_AUDIO_BORROWS
  static uint8_t *own = NULL;
  if (listening && !webAudRing) {
    if (!own) own = (uint8_t *)ps_malloc(WEB_AUD_RING_MAX);
    if (!own) return;
    memset(own, 0xFF, WEB_AUD_RING_MAX);  // mu-law silence
    webAudMask = WEB_AUD_RING_MAX - 1;
    webAudRing = own;
    Serial.println("[AUD] Web audio on");
    webAudioLevelChanged(true);
  } else if (!listening && webAudRing) {
    webAudRing = NULL;                    // the buffer stays allocated: the capture task may still hold it
    webAudWanted = false;
    Serial.println("[AUD] Web audio off");
    webAudioLevelChanged(false);
  }
#else
  if (listening && !webAudRing) {
    const size_t row = (size_t)liveMon.wf.block_stride * sizeof(liveMon.wf.mag[0]);
    const size_t size = (size_t)liveMon.wf.max_blocks * row;
    size_t ring = WEB_AUD_RING_MAX;
    while (ring > size / 2) ring >>= 1;   // leave at least half of the rows to the waterfall
    uint8_t *mag = (uint8_t *)liveMon.wf.mag;
    // Needs byte-addressable DRAM (not 32-bit-only IRAM)
    bool usable = mag && (uint32_t)mag >= 0x3FF80000UL && (uint32_t)mag < 0x40000000UL;
    if (!usable || !row || ring < 4096) return;
    monitor_reset(&liveMon);
    webAudSavedMaxBlocks = liveMon.wf.max_blocks;
    liveMon.wf.max_blocks = (int)((size - ring) / row);   // the waterfall wraps over these rows
    uint8_t *tail = mag + size - ring;
    memset(tail, 0xFF, ring);             // mu-law silence
    webAudMask = ring - 1;
    webAudRing = tail;
    webAudBorrowed = true;
    Serial.printf("[AUD] Web audio on (%u-sample ring, waterfall on %d rows): FT8 decoding paused\r\n",
                  (unsigned)ring, liveMon.wf.max_blocks);
    webAudioLevelChanged(true);
  } else if (!listening && webAudRing) {
    webAudRing = NULL;
    webAudBorrowed = false;
    webAudWanted = false;
    liveMon.wf.max_blocks = webAudSavedMaxBlocks;
    monitor_reset(&liveMon);
    monSlotId = 0xFFFFFFFF;               // restart FT8 collection at the next slot start
    Serial.println("[AUD] Web audio off: FT8 decoding resumed");
    webAudioLevelChanged(false);
  }
#endif
}

#if HAS_FT4
#define FT4_BLOCK_SAMPLES   288     // one FT4 symbol (48 ms) at 6 kHz
#define FT4_SLOT_SAMPLES    45000   // 7.5 s
#define FT4_DECODE_BLOCKS   128     // 6.14 s: transmissions end by ~5.6 s

// Cuts one 960-sample block (number blockIndex of its 15 s slot) into FT4 symbols, restarting at each
// 7.5 s boundary, and decodes once per half slot. A half with a missed block is skipped. True after a decode.
static bool ft4Feed(const float *frame, uint32_t slot, uint16_t blockIndex) {
  static float sym[FT4_BLOCK_SAMPLES + 2];   // monitor_process() runs its FFT in place: block_size + 2 floats
  static uint32_t curHalf = 0xFFFFFFFF, nextPos = 0;
  static int fill = 0;
  static bool usable = false, decoded = false;
  if (!ft4Mon.wf.mag || ft8DecoderBusy(&ft4Mon)) return false;
  for (int i = 0; i < FT8_BLOCK_SAMPLES; i++) {
    uint32_t n = (uint32_t)blockIndex * FT8_BLOCK_SAMPLES + i;
    if (n >= 2 * FT4_SLOT_SAMPLES) break;
    uint32_t half = slot * 2 + n / FT4_SLOT_SAMPLES, pos = n % FT4_SLOT_SAMPLES;
    if (half != curHalf) {
      curHalf = half;
      usable = (pos == 0);
      decoded = false;
      nextPos = 0;
      fill = 0;
      monitor_reset(&ft4Mon);
    }
    if (pos != nextPos) usable = false;
    nextPos = pos + 1;
    if (!usable || decoded) continue;
    sym[fill++] = frame[i];
    if (fill == FT4_BLOCK_SAMPLES) {
      fill = 0;
      if (ft4Mon.wf.num_blocks < ft4Mon.wf.max_blocks) monitor_process(&ft4Mon, sym);
    }
  }
  if (!usable || decoded || ft4Mon.wf.num_blocks < FT4_DECODE_BLOCKS) return false;
  decoded = true;
  ft8LiveDecode(&ft4Mon);
  return true;
}
#endif

bool ft8TickWaterfall() {
  if (!monInitialized) ft8Init();
  webAudioService();
  ft8SyncPoll();

  bool needRedraw = ft8CollectDecode();
  if (g_webRedrawPending) {
    g_webRedrawPending = false;
    needRedraw = true;
  }
  if (g_webTestDecodePending) {
    g_webTestDecodePending = false;
    ft8RunTestDecode();
    return true;
  }

  uint8_t h = 0, m = 0, s = 0;
  uint16_t subMs = 0;
  ft8GetSlotTime(&h, &m, &s, &subMs);
  uint8_t slotSec = s % 15;
  bool digActive = ft8DigitalMode != FT8_DIG_OFF && !autoCalActive() && (currentMode == USB || currentMode == LSB);
  bool ft4Mode = HAS_FT4 && digActive && ft8DigitalMode == FT8_DIG_FT4;
  bool sstvMode = digActive && ft8DigitalMode == FT8_DIG_SSTV;
  bool textMode = digActive && ft8IsTextDig(ft8DigitalMode);
  bool faxMode = digActive && ft8DigitalMode == FT8_DIG_WEFAX;
#ifdef BOARD_V3S
  sstvSetActive(sstvMode);
  textRxSetMode(!textMode ? TEXTRX_OFF : ft8DigitalMode == FT8_DIG_CW ? TEXTRX_CW :
                ft8DigitalMode == FT8_DIG_RTTY ? TEXTRX_RTTY : TEXTRX_NAVTEX);
  wefaxSetActive(faxMode);
  if (faxMode) {
    // Redraw for new rows or a new state
    static uint32_t drawnFax = 0;
    WefaxStatus fax;
    wefaxGetStatus(fax);
    if (fax.revision != drawnFax) {
      drawnFax = fax.revision;
      needRedraw = true;
    }
  }
  if (textMode) {
    // Redraw for new text or a new lock state
    static uint32_t drawnRevision = 0;
    TextRxStatus text;
    textRxGetStatus(text);
    if (text.revision != drawnRevision) {
      drawnRevision = text.revision;
      needRedraw = true;
    }
  }
#endif


  // Drain any pending 160ms ADC blocks from the lock-free ring buffer
  while (adcReadBlock != adcWriteBlock) {
    uint8_t rBuf = adcReadBlock;

    // A block from a new slot starts a new FT8 collection; block 0 begins exactly at the slot start
    uint32_t blkSlot = adcBlockSlot[rBuf];
#if HAS_FT4
    uint16_t blkIndex = adcBlockIndex[rBuf];
#endif
    if (blkSlot != monSlotId) {
      if (ft8DecoderBusy(&liveMon)) break;   // the block waits in the ring until the last slot is decoded
      // Reload at most once per 4 slots: a reload resets the SI4732 volume, so reloading every slot kept the ADC level low.
      // GPIO34 normally sits only ~30..90 counts above the ADC floor, so only a dead input (mean ~0) counts as lost bias;
      // the ~1.7 s I2C patch load stalls this loop and leaves a gap in the slot's blocks.
      bool reloaded = false;
      if (!sleepOn() && isSSB() && (lastAdcMean < 5.0f || rx.getPatchId() == 0) && blkSlot - lastBiasRecoverSlot >= 4) {
        Serial.printf("[FT8] Recovering SI4732 SSB patch / GPIO34 bias (mean=%.0f, patch=0x%04X)...\r\n",
                      lastAdcMean, rx.getPatchId());
        lastBiasRecoverSlot = blkSlot;
        unloadSSB();
        selectBand(bandIdx, false);
        ft8ApplyAudio();   // restore the fixed FT8 ADC volume that the reload reset
        reloaded = true;
      }
      // Auto level: one step per slot toward the window [FT8_ADC_VPP_LO, FT8_ADC_VPP_HI] (mean block Vpp of the slot just ended)
      if (ft8AdcAuto && digActive && ft8VppCnt > 0) {
        uint32_t avgVpp = ft8VppSum / ft8VppCnt;
        int nv = ft8AdcVolume;
        if (avgVpp < FT8_ADC_VPP_LO && nv < 63) nv++;
        else if (avgVpp > FT8_ADC_VPP_HI && nv > 36) nv--;
        if (nv != ft8AdcVolume) ft8SetAdcVolume((uint8_t)nv);
      }
      ft8VppSum = 0;
      ft8VppCnt = 0;
      monSlotId = blkSlot;
      monSlotGen = ft8SyncGen();
      monSlotUsable = (adcBlockIndex[rBuf] == 0) && !reloaded;   // blocks were overwritten during the reload
      adcDroppedBlocks = 0;
      monitor_reset(&liveMon);
      slotDecoded = digActive && !monSlotUsable;   // a slot whose start was missed cannot be time-aligned
      if (digActive) needRedraw = true;
      spikeThr = (spikeAB && (blkSlot & 1)) ? 0 : spikeThrSet;
      spikeFixes = 0;
    }
    if (spikeThr > 0) {
      for (int i = 1; i < FT8_BLOCK_SAMPLES - 1; i++) {
        int32_t prev = blkGet(rBuf, i - 1);
        int32_t cur  = blkGet(rBuf, i);
        int32_t next = blkGet(rBuf, i + 1);
        if (abs(cur - prev) > spikeThr && abs(cur - next) > spikeThr) {
          blkSet(rBuf, i, (prev + next) >> 1);
          spikeFixes++;
        }
      }
    }

    // Debug: stream raw 6000 Hz ADC blocks over Serial (921600 baud) as "AUD0" + seq + 960 x int16
    if (ft8AudioStreamOn) {
      Serial.write((const uint8_t *)"AUD0", 4);
      ft8AudioStreamSeq = adcBlockCounter[rBuf];
      Serial.write((const uint8_t *)&ft8AudioStreamSeq, 4);
      int16_t pcm[96];
      for (int i = 0; i < FT8_BLOCK_SAMPLES; i += 96) {
        for (int j = 0; j < 96; j++) pcm[j] = (int16_t)blkGet(rBuf, i + j);
        Serial.write((const uint8_t *)pcm, sizeof(pcm));
      }
    }

    int32_t sum = 0;
    int16_t minV = 4095;
    int16_t maxV = 0;
    for (int i = 0; i < FT8_BLOCK_SAMPLES; i++) {
      int16_t v = (int16_t)blkGet(rBuf, i);
      sum += v;
      if (v < minV) minV = v;
      if (v > maxV) maxV = v;
    }
    float mean = (float)sum / (float)FT8_BLOCK_SAMPLES;
    lastAdcMean = mean;
    lastAdcMin = minV;
    lastAdcMax = maxV;
    lastAdcVpp = maxV - minV;
    ft8VppSum += lastAdcVpp;
    ft8VppCnt++;
    if (webAudRing && ft8SpeakerMuted && !digRunning && ft8GetDigitalMode() == FT8_DIG_OFF && !autoCalActive())
      webAudioLevelGuard(rBuf, (int)mean);

    // Fixed linear scaling (+6dB digital boost for quiet speaker volume) preserves exact log-dB differences across all 79 symbols
    const float normScale = 1.0f / 256.0f;
    float sumSq = 0.0f;
    for (int i = 0; i < FT8_BLOCK_SAMPLES; i++) {
      float diff = (float)blkGet(rBuf, i) - mean;
      sumSq += diff * diff;
      dspFrame[i] = diff * normScale;
    }
    lastBlockRms = sqrtf(sumSq / (float)FT8_BLOCK_SAMPLES);
    if (autoCalActive()) autoCalFeed(dspFrame, FT8_BLOCK_SAMPLES, adcBlockCounter[rBuf]);

    // Done reading this ring buffer slot
    adcReadBlock = (rBuf + 1) % FT8_RING_BLOCKS;

    // Compute VU meter percentage (0..100%)
    int vu = (int)((lastAdcVpp * 100) / 1000);   // full scale ~1000 counts: ~30% at the FT8 level, not pegged
    if (vu < 0) vu = 0;
    if (vu > 100) vu = 100;
    ft8AudioLevel = (uint8_t)vu;

    // In non-digital mode (FM / AM / SSB Voice), wrap monitor blocks continuously so waterfall never pauses
    // (also while web audio holds part of the buffer: FT8 cannot decode then, so just keep scrolling)
    bool scrollOnly = !digActive || ft4Mode || sstvMode || textMode || faxMode || webAudBorrowed;
    if (scrollOnly && liveMon.wf.num_blocks >= liveMon.wf.max_blocks) {
      monitor_reset(&liveMon);
    }

#if HAS_FT4
    // Before the FT8 waterfall: monitor_process() overwrites the frame with its FFT
    if (ft4Mode && ft4Feed(dspFrame, blkSlot, blkIndex)) needRedraw = true;
#endif

    // Feed live 960-sample frame into FT8 STFT waterfall if slot hasn't finished yet
    if ((!slotDecoded || webAudBorrowed) && liveMon.wf.num_blocks < liveMon.wf.max_blocks) {
      int blockIdx = liveMon.wf.num_blocks;
      monitor_process(&liveMon, dspFrame);
      pushMonitorRowToWaterfalls(&liveMon, blockIdx);
      // Redraw TFT every 2 blocks (320ms) when in FT8 LCD layout
      if (digActive && (blockIdx & 1) == 0) {
        needRedraw = true;
      }
    }
  }

  // Trigger live FT8 LDPC decoding at 84 blocks (13.44s) so the ~1.07s decode finishes at ~14.51s (before :00.0s of next slot)
  if (digActive && !ft4Mode && !sstvMode && !textMode && !faxMode && !slotDecoded && !webAudBorrowed) {
    if (liveMon.wf.num_blocks >= 84 || ((slotSec == 13 && subMs >= 440 || slotSec >= 14) && liveMon.wf.num_blocks >= 55)) {
      slotDecoded = true;
      int cnt = ft8LiveDecode(&liveMon);
      if (cnt > 0 || ft8IsDecoding) {
        needRedraw = true;
      }
      ft8TxSlotDone();
    } else if (slotSec >= 14) {
      slotDecoded = true;
      ft8TxSlotDone();
    }
  }

  return needRedraw;
}


void ft8RunTestDecode() {
  if (!monInitialized) ft8Init();
  ft8AbortDecode();

  Serial.println("\r\n[FT8] Starting DSP decode (6000Hz, 93 blocks)...");
  ft8AddLog("[INFO] Decoding the WebSDR test vector (15s)...");
  ft8IsDecoding = true;
  drawScreen();

  monitor_reset(&liveMon);
  const int totalSamples = 90000;
  int numBlocks = totalSamples / FT8_BLOCK_SAMPLES; // 93 blocks

  for (int b = 0; b < numBlocks && b < liveMon.wf.max_blocks; b++) {
    const int16_t *src = &websdr_test1_pcm[b * FT8_BLOCK_SAMPLES];
    for (int i = 0; i < FT8_BLOCK_SAMPLES; i++) {
      int16_t sample = (int16_t)pgm_read_word(&src[i]);
      dspFrame[i] = (float)sample / 32768.0f;
    }
    int blockIdx = liveMon.wf.num_blocks;
    monitor_process(&liveMon, dspFrame);
    pushMonitorRowToWaterfalls(&liveMon, blockIdx);
  }

  int decoded = ft8DecodeFromMonitor(&liveMon, true);
  Serial.printf("[FT8] Cycle done: %d messages in %lu ms\r\n", decoded, (unsigned long)ft8LastDurationMs);

  // Reset monitor so next live ADC blocks continue cleanly
  monitor_reset(&liveMon);
  slotDecoded = false;
  drawScreen();
}

void ft8ForceLiveDecode() {
  if (!monInitialized) return;
  ft8AbortDecode();
  if (liveMon.wf.num_blocks >= 20) {
    ft8DecodeFromMonitor(&liveMon, false);
  }
}

void ft8SetViewMode(uint8_t mode) {
  ft8ViewMode = mode % FT8_VIEW_COUNT;
}

uint8_t ft8GetViewMode() {
  return ft8ViewMode;
}

void ft8SetDigitalMode(uint8_t digMode) {
#ifdef BOARD_V3S
  if (digMode > FT8_DIG_WEFAX) digMode = FT8_DIG_OFF;
#else
  if (digMode > FT8_DIG_OFF) digMode = FT8_DIG_OFF;
#endif
  ft8AbortDecode();
  if (ft8DigitalMode == FT8_DIG_OFF && digMode != FT8_DIG_OFF) ft8ViewMode = FT8_VIEW_DEFAULT;
  ft8DigitalMode = digMode;
  if (monInitialized) monitor_reset(&liveMon);
  slotDecoded = false;
  ft8ApplyAudio();
}

uint8_t ft8GetDigitalMode() {
  if (currentMode != USB || autoCalActive()) return FT8_DIG_OFF;
  return ft8DigitalMode;
}

const char* ft8GetDisplayModeDesc() {
  if (currentMode == USB) {
    if (ft8DigitalMode == FT8_DIG_FT8) return "FT8";
    if (ft8DigitalMode == FT8_DIG_FT4) return "FT4";
    if (ft8DigitalMode == FT8_DIG_SSTV) return "SSTV";
    if (ft8DigitalMode == FT8_DIG_CW) return "CW";
    if (ft8DigitalMode == FT8_DIG_RTTY) return "RTTY";
    if (ft8DigitalMode == FT8_DIG_NAVTEX) return "NAVTEX";
    if (ft8DigitalMode == FT8_DIG_WEFAX) return "WEFAX";
    if (bands[bandIdx].bandwidthIdx == 0) return "CW";
  }
  return bandModeDesc[currentMode];
}

static_assert(sizeof(DIGITAL_FREQS) / sizeof(DIGITAL_FREQS[0]) == FT8_LAST_BAND - FT8_FIRST_BAND + 1,
              "one DIGITAL_FREQS row per amateur band");

// Receiver settings used for FT8/FT4 (caller applies them to the chip)
static void setDigitalRxProfile(Band &band) {
  SsbAgcIdx = 0;
  SsbAvcIdx = 84;
  SsbSoftMuteIdx = 0;
  band.bandwidthIdx = 5; // 4.0k wide flat passband for FT8/FT4
}

static void applyDigitalRxProfile() {
  setDigitalRxProfile(bands[bandIdx]);
  doAgc(0);
  doAvc(0);
  doBandwidth(0);
}

void ft8StartTextMode(uint8_t digMode) {
  setDigitalRxProfile(bands[bandIdx]);
  // The CW tone search ends at 1000 Hz: a narrower filter keeps other signals out
  if (digMode == FT8_DIG_CW) bands[bandIdx].bandwidthIdx = 2; // 1.2k
  // NAVTEX sits at 1000 Hz
  if (digMode == FT8_DIG_NAVTEX) bands[bandIdx].bandwidthIdx = 3; // 2.2k
  doAgc(0);
  doAvc(0);
  doBandwidth(0);
  ft8SetDigitalMode(digMode);
}

void ft8CheckFrequencyDigitalMode(uint16_t freqKhz, uint8_t mode) {
  if (mode == USB) {
    if (ft8IsFreeDig(ft8DigitalMode)) return;
    // All FT8 dials are checked before the FT4 ones
    for (const DigitalFreq &d : DIGITAL_FREQS) {
      if (freqKhz == d.ft8Khz) {
        applyDigitalRxProfile();
        // 1840 is in use by both modes: keep FT4 if it is already selected
        bool keepFt4 = freqKhz == d.ft4Khz && ft8GetDigitalMode() == FT8_DIG_FT4;
        ft8SetDigitalMode(keepFt4 ? FT8_DIG_FT4 : FT8_DIG_FT8);
        return;
      }
    }
    for (const DigitalFreq &d : DIGITAL_FREQS) {
      if (freqKhz == d.ft4Khz) {
        applyDigitalRxProfile();
        ft8SetDigitalMode(FT8_DIG_FT4);
        return;
      }
    }
#ifdef BOARD_V3S
    // Tuning never changes the mode: a running decoder stays on
    if (ft8DigitalMode != FT8_DIG_OFF) return;
#endif
  }
  ft8SetDigitalMode(FT8_DIG_OFF);
}

void ft8TuneBandDigitalFreq(int bId, uint8_t digMode) {
  if (bId < FT8_FIRST_BAND || bId > FT8_LAST_BAND) {
    bId = 24; // Default 15M (21.074 MHz) amateur band
  }
  if (digMode == FT8_DIG_SSTV && !sstvDialKhz(bId - FT8_FIRST_BAND)) bId = 22; // 20M
  const DigitalFreq &d = DIGITAL_FREQS[bId - FT8_FIRST_BAND];
  uint16_t khz = (digMode == FT8_DIG_FT4) ? d.ft4Khz : d.ft8Khz;
  if (digMode == FT8_DIG_SSTV) khz = sstvDialKhz(bId - FT8_FIRST_BAND);
  int16_t  bfo = (digMode == FT8_DIG_FT4) ? d.ft4Bfo : 0;
  setDigitalRxProfile(bands[bId]);
  ft8SetDigitalMode(digMode);
  bandIdx = (uint8_t)bId;
  bands[bId].bandMode = USB;
  bands[bId].currentFreq = khz;
  selectBand((uint8_t)bId, false);
  updateFrequency(khz, false);
  updateBFO(bfo, false);
}

void ft8ToggleSpeakerMute() {
  ft8SpeakerMuted = !ft8SpeakerMuted;
  ft8ApplyAudio();
}

void ft8SetSpeakerMuted(bool muted) {
  ft8SpeakerMuted = muted;
  ft8ApplyAudio();
}

int ft8NearestBand(uint32_t khz) {
  int best = FT8_FIRST_BAND;
  uint32_t bestD = 0xFFFFFFFF;
  for (int b = FT8_FIRST_BAND; b <= FT8_LAST_BAND; b++) {
    uint32_t c = (bands[b].minimumFreq + bands[b].maximumFreq) / 2;
    uint32_t d = c > khz ? c - khz : khz - c;
    if (d < bestD) { bestD = d; best = b; }
  }
  return best;
}

// Single place that decides SI4732 volume and speaker amplifier state.
// FT8/FT4 need a fixed, high SI4732 line level on GPIO34 (volume <= 36 is below the ADC noise floor),
// so in digital modes the speaker is silenced with the amplifier instead of the SI4732 volume.
// The SI4732 level for the current use, faded while the Sleep Timer runs out
void ft8ApplyVolume() {
  bool digital = autoCalActive() || ft8GetDigitalMode() != FT8_DIG_OFF;
  if (!autoCalActive() && (muteOn(MUTE_MAIN) || muteOn(MUTE_SQUELCH))) return;
  rx.setVolume(powerFadeVolume(digital ? ft8AdcVolume : ft8SpeakerMuted && webAudRing ? webAudVolume : volume));
}

// The speaker and GPIO34 share the SI4732 line out: with the speaker on, the user volume wins
// (decoding is best near ft8AdcVolume); with it off, the ADC level is used.
void ft8ApplyAudio() {
  // Auto Cal listens like the decoder does: fixed ADC level, speaker off
  bool digital = autoCalActive() || ft8GetDigitalMode() != FT8_DIG_OFF;
  bool speaker = !autoCalActive() && !sleepOn() && !muteOn(MUTE_MAIN) && !muteOn(MUTE_SQUELCH) && !ft8SpeakerMuted && powerSpeakerOn;

  // The SI4732 keeps producing audio for the ADC whatever the speaker does; MUTE_MAIN/SQUELCH are handled by muteOn().
  // In FT8/FT4 the SI4732 level is fixed for the ADC (at volume <= 36 the audio is below the ADC noise and nothing
  // decodes); the amplifier has no gain control, so with the speaker on it plays at that level.
  if (digRunning) {   // Si4732 digital out: 16-bit I2S stereo, rising edge, 48 kHz (DCLK/DFS are already running)
    rx.digitalOutputFormat(0, 0, 0, 0);
    rx.digitalOutputSampleRate(DIG_RATE);
    ft8AddLog("[DIG] fmt=%ld rate=%ld mode=%u", (long)rx.getProperty(0x0102), (long)rx.getProperty(0x0104), (unsigned)currentMode);
  }
#if PIN_AMP_EN >= 0
  if (!speaker) digitalWrite(PIN_AMP_EN, LOW);   // before a level change, so the speaker never gets the high level
#endif
  if (autoCalActive() || (!muteOn(MUTE_MAIN) && !muteOn(MUTE_SQUELCH))) {
    ft8ApplyVolume();
    rx.setAudioMute(false);
  }
#if PIN_AMP_EN >= 0
  digitalWrite(PIN_AMP_EN, speaker ? HIGH : LOW);
#endif
}

void ft8SetAdcVolume(uint8_t v) {
  ft8AdcVolume = v > 63 ? 63 : v;
  ft8ApplyAudio();
}

// Manual level (web slider, LCD knob) turns auto level off, so the chosen value stays put
void ft8SetAdcManual(uint8_t v) {
  ft8AdcAuto = false;
  ft8SetAdcVolume(v < 36 ? 36 : v);
}

void ft8SetAdcAuto(bool on) {
  ft8AdcAuto = on;
}

uint8_t ft8GetAdcVolume() { return ft8AdcVolume; }

void ft8GetAdcLevels(int *mean, int *minV, int *maxV) {
  *mean = (int)lastAdcMean;
  *minV = lastAdcMin;
  *maxV = lastAdcMax;
}
bool ft8GetAdcAuto() { return ft8AdcAuto; }

bool ft8IsSpeakerMuted() {
  return ft8SpeakerMuted;
}

void ft8GetAdcCounters(uint32_t *samples, uint32_t *bad, uint32_t *spikes) {
  *samples = adcRawHead;
#if HAS_FT8_ADC && defined(BOARD_V3S)
  *bad = adcBadReads;
  *spikes = adcSpikeSamples;
#else
  *bad = 0;
  *spikes = 0;
#endif
}

bool ft8ToggleAdcTimer() {
  if (!adcTimer) return false;   // digital input: always running
  if (adcRunning) { adcRunning = false; timerStop(adcTimer); }
  else { timerStart(adcTimer); adcRunning = true; }
  return adcRunning;
}

void ft8ToggleAudioStream() {
  ft8AudioStreamOn = !ft8AudioStreamOn;
  Serial.flush();
  Serial.updateBaudRate(ft8AudioStreamOn ? 921600 : 115200);
  Serial.setCapture(!ft8AudioStreamOn);   // keep the binary stream out of the web log
  ft8AudioStreamSeq = 0;
}

void ft8ClearTraffic() {
  ft8TrafficCount = 0;
  ft8MapClear();
  ft8AddLog("[INFO] FT8 message list cleared");
}

uint8_t ft8GetAudioLevel() { return ft8AudioLevel; }
bool ft8IsDecodingNow() { return ft8IsDecoding; }
uint32_t ft8GetLastDurationMs() { return ft8LastDurationMs; }
// Capture clock check: raw 16 kHz samples between two slot boundaries should be 240000 per 15 s
void ft8GetAdcClock(uint32_t *slot, uint32_t *raw, uint16_t *tail) {
  *slot = adcClkSlot;
  *raw = adcClkRaw;
  *tail = adcClkTail;
}

uint32_t ft8GetTotalDecoded() { return ft8TotalDecoded; }
int ft8GetTrafficCount() { return ft8TrafficCount; }
const FT8MessageEntry* ft8GetTrafficEntry(int idx) {
  if (idx < 0 || idx >= ft8TrafficCount) return NULL;
  return &ft8Traffic[idx];
}
const uint8_t* ft8GetWebWaterfallBuffer() { return webWf; }
uint32_t ft8GetWebWaterfallRowCount() { return webWfRowCount; }
bool ft8HiResOn() { return hrRows != NULL; }
uint32_t ft8GetHiResCount() { return hrStored; }
uint16_t ft8GetHiResBins() { return hrRows ? hrBins : 0; }
// Loop task only (the rows are written and sent from it)
void ft8SetHiResEnabled(bool on) {
  if (on == (hrRows != NULL)) return;
  if (on) {
#ifdef BOARD_V3S
    hrRows = (uint8_t (*)[HR_MAX_BINS / 2])ps_calloc(FT8_HIRES_ROWS, HR_MAX_BINS / 2);
#else
    hrRows = (uint8_t (*)[HR_MAX_BINS / 2])calloc(FT8_HIRES_ROWS, HR_MAX_BINS / 2);
#endif
  } else { free(hrRows); hrRows = NULL; hrBins = hrStored = 0; }
}
const uint8_t *ft8GetHiResRow(uint32_t rowNo) { return hrRows[rowNo % FT8_HIRES_ROWS]; }
const uint8_t *ft8GetHiResMeta(uint32_t rowNo) { return hrMeta[rowNo % FT8_HIRES_ROWS]; }

// Stream WAV audio (960 samples @ 6000 Hz, 16-bit PCM mono = 1964 bytes total) in chunks of any size
#ifdef BOARD_V3S
int ft8AudioDiagJson(char *out, size_t n) {
  return snprintf(out, n, "\"ms\":%lu,\"samples\":%lu,\"bad\":%lu,\"spikes\":%lu,\"overruns\":%lu,"
                  "\"dt_hist_us\":[%lu,%lu,%lu,%lu,%lu,%lu],\"dt_max_us\":%lu",
                  (unsigned long)millis(), (unsigned long)adcRawHead, (unsigned long)adcBadReads,
                  (unsigned long)adcSpikeSamples, (unsigned long)adcOverruns,
                  (unsigned long)adcDtHist[0], (unsigned long)adcDtHist[1], (unsigned long)adcDtHist[2],
                  (unsigned long)adcDtHist[3], (unsigned long)adcDtHist[4], (unsigned long)adcDtHist[5],
                  (unsigned long)adcDtMax);
}
#endif

uint32_t ft8WebAudioBegin(uint32_t from, uint32_t *count) {
  webAudLastReq = millis();
  webAudWanted = true;
  uint32_t head = webAudHead;
  *count = 0;
  if (!webAudRing) return head;   // the loop switches web audio on within a few ms
  const uint32_t maxBack = webAudMask + 1 - 1200;   // keep 200 ms clear of the writer
  uint32_t start = from;
  // First request, or the client fell too far behind: restart 300 ms before now
  if (from == 0 || (int32_t)(head - from) < 0 || head - from > maxBack)
    start = head > 1800 ? head - 1800 : 0;
  *count = head - start;
  return start;
}

size_t ft8WebAudioCopy(uint8_t *dst, uint32_t seq, size_t n) {
  const uint8_t *ring = webAudRing;
  uint32_t mask = webAudMask;
  if (!ring) { memset(dst, 0xFF, n); return n; }
  for (size_t i = 0; i < n; i++) dst[i] = ring[(seq + i) & mask];
  return n;
}

bool ft8WebAudioActive() {
  return webAudRing != NULL;
}

size_t ft8FillWavChunk(uint8_t *buf, size_t maxLen, size_t index) {
  if (!adcBuf) return 0;
  const uint32_t numSamples = FT8_BLOCK_SAMPLES;
  const uint32_t dataBytes = numSamples * 2;
  const uint32_t totalSize = 44 + dataBytes;
  if (index >= totalSize) return 0;

  size_t written = 0;
  if (index < 44) {
    uint8_t hdr[44];
    const uint32_t riffSize = 36 + dataBytes;
    const uint32_t sampleRate = FT8_SAMPLE_RATE;
    const uint32_t byteRate = sampleRate * 2;
    const uint16_t blockAlign = 2;
    const uint16_t bitsPerSample = 16;
    const uint16_t audioFormat = 1;
    const uint16_t numChannels = 1;
    const uint32_t fmtSize = 16;

    memcpy(hdr + 0, "RIFF", 4);
    memcpy(hdr + 4, &riffSize, 4);
    memcpy(hdr + 8, "WAVEfmt ", 8);
    memcpy(hdr + 16, &fmtSize, 4);
    memcpy(hdr + 20, &audioFormat, 2);
    memcpy(hdr + 22, &numChannels, 2);
    memcpy(hdr + 24, &sampleRate, 4);
    memcpy(hdr + 28, &byteRate, 4);
    memcpy(hdr + 32, &blockAlign, 2);
    memcpy(hdr + 34, &bitsPerSample, 2);
    memcpy(hdr + 36, "data", 4);
    memcpy(hdr + 40, &dataBytes, 4);

    size_t hdrCopy = 44 - index;
    if (hdrCopy > maxLen) hdrCopy = maxLen;
    memcpy(buf, hdr + index, hdrCopy);
    written += hdrCopy;
    index += hdrCopy;
  }

  uint8_t rBuf = readyBufIdx;
  int16_t mean = (int16_t)lastAdcMean;
  while (written + 2 <= maxLen && index < totalSize) {
    uint32_t sampleIdx = (index - 44) / 2;
    int32_t s = (blkGet(rBuf, sampleIdx) - mean) * 32;
    if (s < -32767) s = -32767;
    if (s > 32767) s = 32767;
    int16_t pcm = (int16_t)s;
    memcpy(buf + written, &pcm, 2);
    written += 2;
    index += 2;
  }
  return written;
}

void ft8TestAudioRouting() {
  Serial.println("\r\n=== TESTING VOLUME vs WATERFALL & ADC RESPONSE (1.0s per level) ===");
  uint8_t savedVol = volume;
  uint8_t testVols[3] = {0, 20, 36};
  for (int i = 0; i < 3; i++) {
    uint8_t v = testVols[i];
    if (v == 0) {
      rx.setAudioMute(true);
      rx.setVolume(0);
    } else {
      rx.setAudioMute(false);
      rx.setVolume(v);
    }
    delay(250);
    while (adcReadBlock != adcWriteBlock) ft8TickWaterfall();
    int peakVpp = 0, peakAvgMag = 0, peakMaxMag = 0;
    float peakRms = 0.0f;
    int bestAct20 = 0, bestAct100 = 0, bestMaxWf = 0;
    for (int f = 0; f < 5; f++) {
      delay(175);
      while (adcReadBlock != adcWriteBlock) ft8TickWaterfall();
      if (lastAdcVpp > peakVpp) peakVpp = lastAdcVpp;
      if (lastBlockRms > peakRms) peakRms = lastBlockRms;
      if (g_lastRowAvgMag > peakAvgMag) peakAvgMag = g_lastRowAvgMag;
      if (g_lastRowMaxMag > peakMaxMag) peakMaxMag = g_lastRowMaxMag;
      int act20 = 0, act100 = 0, maxWf = 0;
      for (int c = 0; c < 120; c++) {
        if (webWf[c] > 20) act20++;
        if (webWf[c] > 100) act100++;
        if (webWf[c] > maxWf) maxWf = webWf[c];
      }
      if (act20 > bestAct20) bestAct20 = act20;
      if (act100 > bestAct100) bestAct100 = act100;
      if (maxWf > bestMaxWf) bestMaxWf = maxWf;
    }
    Serial.printf("  Vol=%2u (%s) -> Peak Vpp=%4d, RMS=%5.1f | FFT avgMag=%3d, max=%3d (floor=%.1f) | WF row0: >20=%2d/120, >100=%2d/120, max=%3d\r\n",
                  v, v == 0 ? "MUTED" : "AUDIO", peakVpp, peakRms,
                  peakAvgMag, peakMaxMag, g_absNoiseFloor,
                  bestAct20, bestAct100, bestMaxWf);
  }
  volume = savedVol;
  rx.setAudioMute(false);
  rx.setVolume(volume);
  Serial.println("=== VOLUME vs WATERFALL TEST COMPLETE ===");
}


void ft8PrintDiag() {
  rx.getCurrentReceivedSignalQuality();
  uint8_t curRssi = rx.getCurrentRSSI();
  uint8_t curSnr = rx.getCurrentSNR();
  float biasV = (lastAdcMean * 0.95f) / 4095.0f;
  float acVpp = (lastAdcVpp * 0.95f) / 4095.0f;

  int wfAct20 = 0, wfAct100 = 0, wfMax = 0;
  for (int i = 0; i < 120 * 20; i++) {
    if (webWf[i] > 20) wfAct20++;
    if (webWf[i] > 100) wfAct100++;
    if (webWf[i] > wfMax) wfMax = webWf[i];
  }

  Serial.println("\r\n========== HARDWARE & SIGNAL DIAGNOSTICS ==========");
  Serial.printf("Si4732 Radio : %s %u kHz (BFO: %d Hz, Cal: %d Hz, BW: %s, PatchID: 0x%04X)\r\n",
                bandModeDesc[currentMode], currentFrequency, currentBFO,
                ssbOffsetHz(),
                getCurrentBandwidth()->desc, rx.getPatchId());
  Serial.printf("Si4732 Signal: RSSI = %u dBuV | SNR = %u dB | RF_AGC = %s | SSB_AVC = %d dB (Max) | Speaker_Vol = %u/63\r\n",
                curRssi, curSnr, disableAgc ? "ATTN" : "ON(MaxSens)", isSSB() ? SsbAvcIdx : AmAvcIdx, volume);
  Serial.printf("Speaker Audio: %s | GPIO34 ADC Atten: 0dB (0..0.95V Max Hardware Sensitivity)\r\n", ft8SpeakerMuted ? "WHISPER(10/63)" : "QUIET(20/63)");
  Serial.printf("ADC_GPIO34(raw): Avg=%.0f (Bias: %.2fV) | Min=%d Max=%d | Vpp=%d (AC_Vpp: %.3fV, RMS=%.1f, Drop=%lu)\r\n",
                lastAdcMean, biasV, lastAdcMin, lastAdcMax, lastAdcVpp, acVpp, lastBlockRms, (unsigned long)adcDroppedBlocks);
  Serial.printf("Waterfall FFT: BW=200..2900Hz (%d bins) | avgMag=%d (absFloor=%.1f, min=%d, max=%d) | WF(20rows): >20=%d%%, >100=%d%%, max=%d\r\n",
                liveMon.wf.num_bins, g_lastRowAvgMag, g_absNoiseFloor, g_lastRowMinMag, g_lastRowMaxMag,
                (wfAct20 * 100) / 2400, (wfAct100 * 100) / 2400, wfMax);
  if (liveMon.wf.mag && liveMon.wf.num_blocks > 0 && liveMon.wf.num_bins > 0) {
    int nBlk = liveMon.wf.num_blocks;
    int nBin = liveMon.wf.num_bins;
    uint16_t peakBins[5] = {0};
    int peakDiffs[5] = {0};
    for (int b = 2; b < nBin - 2; b++) {
      int sumB = 0, maxB = 0;
      for (int r = 0; r < nBlk; r++) {
        int m = monitor_row_level(&liveMon.wf, r, b) - 100 + g_lastRowAvgMag;   // level above the local floor
        sumB += m;
        if (m > maxB) maxB = m;
      }
      int avgB = sumB / nBlk;
      int diff = maxB - g_lastRowAvgMag;
      int avgDiff = avgB - g_lastRowAvgMag;
      int score = diff + avgDiff * 2;
      for (int k = 0; k < 5; k++) {
        // Keep peaks separated by at least 4 bins (25 Hz)
        if (abs(b - (int)peakBins[k]) < 4 && peakDiffs[k] > 0) {
          if (score > peakDiffs[k]) { peakDiffs[k] = score; peakBins[k] = b; }
          break;
        }
        if (score > peakDiffs[k]) {
          for (int j = 4; j > k; j--) { peakDiffs[j] = peakDiffs[j - 1]; peakBins[j] = peakBins[j - 1]; }
          peakDiffs[k] = score;
          peakBins[k] = b;
          break;
        }
      }
    }
    Serial.printf("Passband Peaks: 1:%uHz(%+.1fdB) 2:%uHz(%+.1fdB) 3:%uHz(%+.1fdB) 4:%uHz(%+.1fdB) 5:%uHz(%+.1fdB)\r\n",
                  (unsigned int)roundf((liveMon.min_bin + peakBins[0]) * 6.25f), peakDiffs[0] * 0.5f,
                  (unsigned int)roundf((liveMon.min_bin + peakBins[1]) * 6.25f), peakDiffs[1] * 0.5f,
                  (unsigned int)roundf((liveMon.min_bin + peakBins[2]) * 6.25f), peakDiffs[2] * 0.5f,
                  (unsigned int)roundf((liveMon.min_bin + peakBins[3]) * 6.25f), peakDiffs[3] * 0.5f,
                  (unsigned int)roundf((liveMon.min_bin + peakBins[4]) * 6.25f), peakDiffs[4] * 0.5f);
  }
  uint8_t utcH = 0, utcM = 0, utcS = 0;
  uint16_t utcMs = 0;
  ft8GetCurrentUTC(&utcH, &utcM, &utcS, &utcMs);
  Serial.printf("FT8 Live Slot: %02us/15s | Blocks=%d/%d | TotalDecoded=%lu | UTC=%02u:%02u:%02u.%03u\r\n",
                ft8GetCurrentSlotSecond(), liveMon.wf.num_blocks, liveMon.wf.max_blocks,
                (unsigned long)ft8TotalDecoded, utcH, utcM, utcS, utcMs);
  Serial.printf("Battery(GPIO35): %.2f V | Heap Free: %u bytes\r\n",
                batteryMonitor(), (unsigned int)ESP.getFreeHeap());
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("WiFi Status  : CONNECTED to '%s' | IP: %s | RSSI: %d dBm\r\n",
                  WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), WiFi.RSSI());
  } else {
    Serial.printf("WiFi Status  : AP Mode ('%s') | IP: %s\r\n",
                  RECEIVER_NAME, WiFi.softAPIP().toString().c_str());
  }
  Serial.println("===================================================");
}


// Classic screen layout and palette
// FT8 screen palette, on the sprite's RGB332 grid
#define FT_BG       C332(0, 0, 0)
#define FT_PANEL    C332(1, 1, 1)
#define FT_STRIPE   C332(0, 0, 1)
#define FT_GRID     C332(1, 2, 1)
#define FT_TEXT     C332(7, 7, 3)
#define FT_MUTED    C332(4, 4, 2)
#define FT_DIM      C332(2, 2, 1)
#define FT_ACCENT   C332(0, 6, 3)
#define FT_CQ       C332(2, 7, 1)
#define FT_CQ_OLD   C332(1, 4, 1)
#define FT_CLOCK    C332(7, 7, 1)
#define FT_SNR_LOW  C332(7, 4, 0)
#define FT_DECODE   C332(7, 2, 3)
#define FT_WARN     C332(7, 1, 0)

#define FT_TOP_H     18   // Header bar
#define FT_ROWS       8   // Message rows
#define FT_BODY_Y    (FT_TOP_H + 3)   // Body starts below the slot progress bar
#define FT_BOT_Y    154   // Footer bar
#define FT_WF_HZ0   200   // Waterfall spans 200..2900 Hz
#define FT_WF_HZ1  2900
#define FT_ROW_H     16

#if defined(BOARD_V3S)

//
// V3S decoder content areas (docs/design/unified-modes.md): y 48..146, or from 41
// to the bottom edge while the radio controls are folded
//

static int ftDy, ftDb;       // Shift of the area's top and bottom from the unfolded one

// Waterfall colours of the current theme: floor -> accent2 -> accent
static uint16_t wfRamp[32];

static void ft8InitRamp() {
  const uint16_t stops[5] = { TH.wf_bg, TH.wf_low, TH.wf_mid, TH.accent2, TH.accent };
  for (int i = 0; i < 32; i++) {
    int pos = i * 4 * 256 / 31;
    int s = pos >> 8, f = pos & 255;
    if (s > 3) { s = 3; f = 256; }
    uint16_t a = stops[s], b = stops[s + 1];
    int r = (a >> 11) + (((b >> 11) - (a >> 11)) * f) / 256;
    int g = ((a >> 5) & 63) + ((((b >> 5) & 63) - ((a >> 5) & 63)) * f) / 256;
    int bl = (a & 31) + (((b & 31) - (a & 31)) * f) / 256;
    wfRamp[i] = (r << 11) | (g << 5) | bl;
  }
}

// webWf rows (newest first) scaled into the w x h box
static void ft8DrawWaterfall(int x0, int y0, int w, int h) {
  ft8InitRamp(); // The theme may have changed
  uint16_t *fb = (uint16_t *)spr.getPointer();
  if (!fb) return;
  uint8_t column[320];
  for (int x = 0; x < w; x++) column[x] = (x * LCD_WF_COLS) / w;

  for (int y = 0; y < h; y++) {
    const uint8_t *row = &webWf[(y * LCD_WF_ROWS / h) * 120];
    uint16_t *line = &fb[(y0 + y) * 320 + x0];
    // Rounded corners
    int inset = (y == 0 || y == h - 1) ? 3 : (y == 1 || y == h - 2) ? 1 : 0;
    for (int x = inset; x < w - inset; x++) line[x] = __builtin_bswap16(wfRamp[row[column[x]] >> 3]);
  }
}

// Newest waterfall row as bars, with markers for the stations of the latest slot
static void ft8DrawSpectrum(int x0, int w, int yTop, int yBase) {
  for (int c = 0; c < LCD_WF_COLS; c++) {
    int barH = (webWf[c] * (yBase - yTop)) / 255;
    int xa = x0 + (c * w) / LCD_WF_COLS;
    int xb = x0 + ((c + 1) * w) / LCD_WF_COLS;
    if (barH > 0) spr.fillRect(xa, yBase - barH, xb > xa ? xb - xa : 1, barH, V3C_LIME);
  }
  spr.drawFastHLine(x0, yBase, w, V3C_LINE);

  for (int i = 0; i < ft8TrafficCount; i++) {
    const FT8MessageEntry &e = ft8Traffic[i];
    if (strcmp(e.timeStr, ft8Traffic[0].timeStr)) break;
    if (e.freq < FT_WF_HZ0 || e.freq >= FT_WF_HZ1) continue;
    int x = x0 + ((e.freq - FT_WF_HZ0) * w) / (FT_WF_HZ1 - FT_WF_HZ0);
    spr.fillTriangle(x - 3, yTop, x + 3, yTop, x, yTop + 4, e.isCQ ? V3C_AMBER : V3C_TEXT);
  }
}

// One decoded message; rows of older slots are dimmed
static void ft8DrawMessageRow(const FT8MessageEntry &e, int baseline, bool withTime) {
  bool fresh = !strcmp(e.timeStr, ft8Traffic[0].timeStr);
  char buf[16];
  int snrEnd = 108, hzEnd = 144, msgX = 154;
  V3sFontId numFont = VF_115B;

  if (withTime) {
    unsigned int uh = 0, um = 0, us = 0;         // timeStr is UTC
    sscanf(e.timeStr, "%u:%u:%u", &uh, &um, &us);
    uint8_t lh = uh, lm = um;
    clockToLocal(&lh, &lm);
    snprintf(buf, sizeof(buf), "%02u:%02u:%02u", lh, lm, us);
    v3sText(4, baseline, buf, VF_105B, V3C_MUTED);
    snrEnd = 82; hzEnd = 118; msgX = 128;
  }

  snprintf(buf, sizeof(buf), "%+d", e.snr);
  v3sText(snrEnd, baseline, buf, numFont, V3C_MUTED, V3_RIGHT);
  snprintf(buf, sizeof(buf), "%u", e.freq);
  v3sText(hzEnd, baseline, buf, numFont, V3C_MUTED, V3_RIGHT);

  int maxW = 318 - msgX;
  V3sFontId font = v3sTextWidth(e.msg, VF_12X) <= maxW ? VF_12X : VF_11B;
  const char *msg = e.msg;
  int x = msgX;
  if (e.isCQ && !strncmp(msg, "CQ ", 3)) {
    x += v3sText(x, baseline, "CQ ", font, fresh ? V3C_LIME : V3C_TICK);
    msg += 3;
  }
  v3sText(x, baseline, msg, font, fresh ? V3C_TEXT : V3C_TICK, V3_LEFT, 318 - x);
}

// Message list under a column header; withTime: the full-width list view
static void ft8DrawMessages(bool withTime) {
  int left = withTime ? 4 : 86;
  if (withTime) v3sText(4, 70 + ftDy, "Time", VF_10B, V3C_MUTED);
  v3sText(withTime ? 82 : 108, 70 + ftDy, "SNR", VF_10B, V3C_MUTED, V3_RIGHT);
  v3sText(withTime ? 118 : 144, 70 + ftDy, "Hz", VF_10B, V3C_MUTED, V3_RIGHT);
  v3sText(withTime ? 128 : 154, 70 + ftDy, "Message", VF_10B, V3C_MUTED);
  spr.drawFastHLine(left, 73 + ftDy, 318 - left, V3C_LINE);

  int rows = (ftDb - ftDy) ? 7 : 5;
  for (int i = 0; i < rows && i < ft8TrafficCount; i++)
    ft8DrawMessageRow(ft8Traffic[i], 85 + ftDy + i * 14, withTime);
}

// Placeholder shown until the first message is decoded
static void ft8DrawIdle(int cx) {
  char buf[40];
  v3sText(cx, 82 + ftDy / 2 + ftDb / 2, ft8GetDigitalMode() == FT8_DIG_FT4 ? "Listening for FT4" : "Listening for FT8", VF_13X, V3C_TEXT, V3_CENTER);
  snprintf(buf, sizeof(buf), "Audio Vpp %d  RMS %.0f", lastAdcVpp, lastBlockRms);
  v3sText(cx, 100 + ftDy / 2 + ftDb / 2, buf, VF_11B, V3C_MUTED, V3_CENTER);
  snprintf(buf, sizeof(buf), "RSSI %u dBuV  SNR %u dB", rssi, snr);
  v3sText(cx, 116 + ftDy / 2 + ftDb / 2, buf, VF_11B, V3C_MUTED, V3_CENTER);
  if (ft8LastDurationMs) {
    snprintf(buf, sizeof(buf), "Last slot: no decode (%lu ms)", (unsigned long)ft8LastDurationMs);
    v3sText(cx, 136 + ftDy / 2 + ftDb / 2, buf, VF_10B, V3C_TICK, V3_CENTER);
  }
}

// Image shown on the SSTV screen: the live one or a saved one picked with the knob
static const uint16_t *sstvShown(SstvImageInfo &info) {
  const uint16_t *pixels = NULL;
  int view = sstvViewIndex();
  if (view && sstvGetImage(view - 1, info, &pixels)) return pixels;
  SstvStatus st;
  sstvGetStatus(st);
  info = st.live;
  return info.mode ? sstvLivePixels() : NULL;
}

// The status row of a content area ends here: the "..." element follows
#define FT_ROW_END 284

// SSTV status row: lines received of the shown image, images saved
static void sstvDrawStatus() {
  char buf[32];
  SstvImageInfo info = {};
  sstvShown(info);
  int height = sstv::modeInfo((sstv::Mode)info.mode).height;
  int lines = info.mode ? info.lines : 0;
  SstvStatus st;
  sstvGetStatus(st);
  v3sIcon(VI_IMAGE14, 3, 48 + ftDy, V3C_LIME);
  v3sText(19, 59 + ftDy, "Line", VF_10B, V3C_MUTED);
  spr.fillRoundRect(42, 52 + ftDy, 130, 7, 3, V3C_BAR_BG);
  int fill = height ? lines * 130 / height : 0;
  if (fill >= 6) spr.fillRoundRect(42, 52 + ftDy, fill, 7, 3, st.receiving && !sstvViewIndex() ? V3C_AMBER : V3C_LIME);
  snprintf(buf, sizeof(buf), "%d/%d", lines, height);
  v3sText(178, 59 + ftDy, buf, VF_11X, V3C_TEXT);
  snprintf(buf, sizeof(buf), "%d saved", sstvImageCount());
  v3sText(FT_ROW_END, 59 + ftDy, buf, VF_105B, V3C_MUTED, V3_RIGHT);
}

// SSTV screen body: thumbnail on the left, mode and reception data on the right
static void sstvDrawBody() {
  char buf[40];
  SstvImageInfo info = {};
  const uint16_t *pixels = sstvShown(info);
  bool big = ftDb - ftDy;                     // Folded controls: the largest image
  int mid = (ftDy + ftDb) / 2;
  if (!pixels || !info.mode) {
    v3sIcon(VI_IMAGE14, 153, 66 + mid, V3C_LIME);
    v3sText(160, 96 + mid, "Listening for SSTV", VF_13X, V3C_TEXT, V3_CENTER);
    v3sText(160, 113 + mid, "Martin M1  Scottie S1  Robot36", VF_11B, V3C_MUTED, V3_CENTER);
    snprintf(buf, sizeof(buf), "Audio Vpp %d  RMS %.0f", lastAdcVpp, lastBlockRms);
    v3sText(160, 130 + mid, buf, VF_11B, V3C_MUTED, V3_CENTER);
    return;
  }

  const sstv::ModeInfo &m = sstv::modeInfo((sstv::Mode)info.mode);
  const int boxY = big ? 41 : 63, boxH = big ? 127 : 82;
  int tw = big ? 180 : 120, th = tw * m.height / m.width;
  if (th > boxH) { th = boxH; tw = th * m.width / m.height; }
  const int ty = boxY + (boxH - th) / 2;
  for (int y = 0; y < th; y++) {
    const uint16_t *row = pixels + (y * m.height / th) * sstv::MAX_WIDTH;
    for (int x = 0; x < tw; x++) spr.drawPixel(3 + x, ty + y, row[x * m.width / tw]);
  }
  spr.drawRect(2, ty - 1, tw + 2, th + 2, V3C_LINE);

  SstvStatus st;
  sstvGetStatus(st);
  int view = sstvViewIndex();
  // Reception data beside the image; below the "..." element when the image is big
  const int tx = big ? tw + 10 : 132;
  int y = big ? 70 : 76;
  v3sText(tx, y, m.name, VF_15X, V3C_TEXT, V3_LEFT, 317 - tx);
  if (view) snprintf(buf, sizeof(buf), "Saved %d/%d", view, sstvImageCount());
  else strcpy(buf, st.receiving ? "Receiving" : "Done");
  uint16_t state = view ? V3C_MUTED : st.receiving ? V3C_AMBER : V3C_GOOD;
  if (big) v3sText(tx, y += 17, buf, VF_11X, state);
  else v3sText(317, y, buf, VF_11X, state, V3_RIGHT);
  if (big) {
    snprintf(buf, sizeof(buf), "Line %d/%d", info.lines, m.height);
    v3sText(tx, y += 16, buf, VF_11B, V3C_TEXT);
  }
  snprintf(buf, sizeof(buf), big ? "%u x %u" : "VIS %u    %u x %u", big ? m.width : m.vis, big ? m.height : m.width, m.height);
  v3sText(tx, y += big ? 16 : 17, buf, VF_11B, V3C_MUTED);
  snprintf(buf, sizeof(buf), "Offset %+d Hz", info.offsetHz);
  v3sText(tx, y += 15, buf, VF_11B, V3C_MUTED);
  snprintf(buf, sizeof(buf), "Slant %+d ppm", info.slantPpm);
  v3sText(tx, y += 15, buf, VF_11B, V3C_MUTED);
  if (info.epoch) {
    uint32_t s = info.epoch % 86400;
    uint8_t h = s / 3600, mi = (s / 60) % 60;
    clockToLocal(&h, &mi);
    snprintf(buf, sizeof(buf), "%02u:%02u:%02u", h, mi, (unsigned)(s % 60));
  } else strcpy(buf, "--:--");
  y += 17;
  v3sIcon(VI_CLOCK12, tx, y - 10, V3C_MUTED);
  v3sText(tx + 16, y, buf, VF_11B, V3C_MUTED);
}

// Text decoder status row: tone or tone pair, speed, sense or NAVTEX header, lock, scroll position
static void textDrawStatus() {
  char buf[40];
  TextRxStatus st;
  textRxGetStatus(st);
  bool cwScreen = ft8GetDigitalMode() == FT8_DIG_CW;
  v3sIcon(VI_RX10, 4, 50 + ftDy, st.locked ? V3C_GOOD : V3C_MUTED);
  bool navtexScreen = ft8GetDigitalMode() == FT8_DIG_NAVTEX;
  v3sText(19, 59 + ftDy, st.locked ? (navtexScreen ? "Sync" : "Locked") : "Search", VF_11X, st.locked ? V3C_GOOD : V3C_MUTED);
  if (cwScreen) {
    spr.fillSmoothCircle(74, 55 + ftDy, 4, st.keyed && st.locked ? V3C_AMBER : V3C_BAR_BG, V3C_BG);
    if (st.locked) snprintf(buf, sizeof(buf), "%u Hz", st.toneHz);
    else strcpy(buf, "400-1000 Hz");
    v3sText(84, 59 + ftDy, buf, VF_11B, V3C_TEXT);
    if (st.locked && st.wpm) snprintf(buf, sizeof(buf), "%u WPM", st.wpm);
    else strcpy(buf, "-- WPM");
    v3sText(160, 59 + ftDy, buf, VF_11X, V3C_AMBER);
  } else if (navtexScreen) {
    // The station and subject of the last header, else the tones the demodulator listens to
    if (st.station) {
      snprintf(buf, sizeof(buf), "Stn %c", st.station);
      v3sText(68, 59 + ftDy, buf, VF_11B, V3C_TEXT);
      const char *name = navtex::typeName(st.type);
      if (name[0]) snprintf(buf, sizeof(buf), "%s #%02u", name, st.serial);
      else snprintf(buf, sizeof(buf), "Type %c #%02u", st.type, st.serial);
    } else {
      v3sText(68, 59 + ftDy, "100 Bd", VF_11B, V3C_TEXT);
      if (st.markHz) snprintf(buf, sizeof(buf), "%u/%u Hz", st.spaceHz, st.markHz);
      else buf[0] = 0;
    }
    v3sText(112, 59 + ftDy, buf, VF_11X, V3C_AMBER);
  } else {
    if (st.locked) snprintf(buf, sizeof(buf), "%u/%u Hz", st.markHz, st.spaceHz);
    else strcpy(buf, "45.45 Bd");
    v3sText(68, 59 + ftDy, buf, VF_11B, V3C_TEXT);
    v3sText(160, 59 + ftDy, st.reverse ? "Reverse" : "Normal", VF_11X, V3C_AMBER);
  }
  int back = textRxScrollPos();
  if (back) snprintf(buf, sizeof(buf), "-%d lines", back);
  else strcpy(buf, "Live");
  v3sText(FT_ROW_END, 59 + ftDy, buf, VF_105X, back ? V3C_AMBER : V3C_TEXT, V3_RIGHT);
}

#define TEXT_LINES  512   // Wrapped lines reachable by scrolling, a power of two

// Text decoder screen body: the decoded text, wrapped, newest line at the bottom
static void textDrawBody() {
  const int rows = (ftDb - ftDy) ? 7 : 5;
  const int mid = (ftDy + ftDb) / 2;
  static char *text = NULL;
  static uint16_t lineStart[TEXT_LINES], lineEnd[TEXT_LINES];
  if (!text) text = (char *)ps_malloc(TEXTRX_TEXT);
  size_t n = text ? textRxCopy(0, text, TEXTRX_TEXT) : 0;

  if (!n) {
    uint8_t dig = ft8GetDigitalMode();
    char buf[40];
    v3sIcon(VI_DOWNLOAD, 152, 66 + mid, V3C_LIME);
    v3sText(160, 98 + mid, dig == FT8_DIG_CW ? "Listening for CW" :
            dig == FT8_DIG_RTTY ? "Listening for RTTY" : "Listening for NAVTEX", VF_13X, V3C_TEXT, V3_CENTER);
    v3sText(160, 115 + mid, dig == FT8_DIG_CW ? "Tune the tone to 400-1000 Hz" :
            dig == FT8_DIG_RTTY ? "Wrong letters: try Reverse" : "USB dial 1 kHz below 518 / 490 kHz",
            VF_11B, V3C_MUTED, V3_CENTER);
    snprintf(buf, sizeof(buf), "Audio Vpp %d  RMS %.0f", lastAdcVpp, lastBlockRms);
    v3sText(160, 132 + mid, buf, VF_11B, V3C_MUTED, V3_CENTER);
    textRxScrollLimit(0);
    return;
  }

  // Word wrap by the glyph widths
  const int maxW = 312;
  int lines = 0, start = 0, space = -1, width = 0;
  auto emit = [&](int end, int next) {
    lineStart[lines & (TEXT_LINES - 1)] = start;
    lineEnd[lines & (TEXT_LINES - 1)] = end;
    lines++;
    start = next;
    space = -1;
  };
  auto widthOf = [&](int from, int to) {
    int w = 0;
    for (int i = from; i < to; i++) { char c[2] = { text[i], 0 }; w += v3sTextWidth(c, VF_12X); }
    return w;
  };
  for (int i = 0; i < (int)n; i++) {
    if (text[i] == '\n') {
      emit(i, i + 1);
      width = 0;
      continue;
    }
    char c[2] = { text[i], 0 };
    int w = v3sTextWidth(c, VF_12X);
    if (width + w > maxW) {
      if (text[i] == ' ') { emit(i, i + 1); width = 0; continue; }
      if (space > start) emit(space, space + 1);
      else emit(i, i);
      width = widthOf(start, i);
    }
    if (text[i] == ' ') space = i;
    width += w;
  }
  if (start < (int)n) emit(n, n);

  int kept = lines < TEXT_LINES ? lines : TEXT_LINES;
  textRxScrollLimit(kept - rows);
  int last = lines - textRxScrollPos();
  int first = last - rows;
  if (first < lines - kept) first = lines - kept;
  for (int l = first, y = 76 + ftDy; l < last; l++, y += 16) {
    char row[96];
    int from = lineStart[l & (TEXT_LINES - 1)], len = lineEnd[l & (TEXT_LINES - 1)] - from;
    if (len > (int)sizeof(row) - 1) len = sizeof(row) - 1;
    memcpy(row, text + from, len);
    row[len] = 0;
    v3sText(4, y, row, VF_12X, V3C_TEXT);
  }
}

// WEFAX status row: receiver state, tuning offset, slant, scroll position
static void wefaxDrawStatus() {
  static const char * const names[] = { "Waiting", "Start tone", "Phasing", "Receiving" };
  char buf[40];
  WefaxStatus st;
  wefaxGetStatus(st);
  uint16_t color = st.state == wefax::IMAGE ? V3C_GOOD : st.state != wefax::WAIT ? V3C_AMBER : V3C_MUTED;
  v3sIcon(VI_RX10, 4, 50 + ftDy, color);
  v3sText(19, 59 + ftDy, names[st.state & 3], VF_11X, color);
  snprintf(buf, sizeof(buf), "Offset %+d Hz", st.offsetHz);
  v3sText(98, 59 + ftDy, buf, VF_11B, V3C_TEXT);
  snprintf(buf, sizeof(buf), "%+d ppm", st.ppm);
  v3sText(196, 59 + ftDy, buf, VF_11X, V3C_AMBER);
  int back = wefaxScrollPos();
  if (back) snprintf(buf, sizeof(buf), "-%d", back);
  else strcpy(buf, "Live");
  v3sText(FT_ROW_END, 59 + ftDy, buf, VF_105X, back ? V3C_AMBER : V3C_TEXT, V3_RIGHT);
}

// WEFAX screen body: the newest picture at a quarter of its size (growing downwards, the newest
// row at the bottom once it fills the box) and its data beside it
static void wefaxDrawBody() {
  const int mid = (ftDy + ftDb) / 2;
  char buf[40];
  WefaxStatus st;
  wefaxGetStatus(st);
  const WefaxImage *image = st.images ? &st.image[st.images - 1] : NULL;

  if (!image || !image->rows) {
    v3sIcon(VI_IMAGE14, 153, 66 + mid, V3C_LIME);
    v3sText(160, 96 + mid, "Listening for WEFAX", VF_13X, V3C_TEXT, V3_CENTER);
    v3sText(160, 113 + mid, "USB, 1.9 kHz below the listed frequency", VF_11B, V3C_MUTED, V3_CENTER);
    snprintf(buf, sizeof(buf), "Audio Vpp %d  RMS %.0f", lastAdcVpp, lastBlockRms);
    v3sText(160, 130 + mid, buf, VF_11B, V3C_MUTED, V3_CENTER);
    wefaxScrollLimit(0);
    return;
  }

  const int tw = wefax::WIDTH / 4, ty = 64 + ftDy, th = 146 + ftDb - ty;
  uint32_t low = image->first > st.oldest ? image->first : st.oldest;
  int kept = image->first + image->rows > low ? image->first + image->rows - low : 0;
  wefaxScrollLimit(kept - th * 4);
  int shown = kept - wefaxScrollPos();            // Rows up to the bottom of the view
  int lines = (shown + 3) / 4;
  int from = lines > th ? lines - th : 0;
  for (int y = 0; y < lines - from; y++) {
    const uint8_t *row = wefaxRow(low + (from + y) * 4);
    if (!row) continue;
    for (int x = 0; x < tw; x++) {
      int g = (row[x * 4] + row[x * 4 + 1] + row[x * 4 + 2] + row[x * 4 + 3]) >> 2;
      spr.drawPixel(3 + x, ty + y, spr.color565(g, g, g));
    }
  }
  spr.drawRect(2, ty - 1, tw + 2, th + 2, V3C_LINE);

  const int tx = tw + 9;
  int y = 78 + ftDy / 2;
  snprintf(buf, sizeof(buf), "Image %lu", (unsigned long)image->id);
  v3sText(tx, y, buf, VF_13X, V3C_TEXT);
  v3sText(tx, y += 16, image->done ? "Done" : "Receiving", VF_11X, image->done ? V3C_GOOD : V3C_AMBER);
  snprintf(buf, sizeof(buf), "%lu rows", (unsigned long)image->rows);
  v3sText(tx, y += 16, buf, VF_11B, V3C_TEXT);
  if (image->epoch) {
    uint32_t s = image->epoch % 86400;
    uint8_t h = s / 3600, mi = (s / 60) % 60;
    clockToLocal(&h, &mi);
    snprintf(buf, sizeof(buf), "%02u:%02u", h, mi);
    v3sIcon(VI_CLOCK12, tx, y + 7, V3C_MUTED);
    v3sText(tx + 16, y += 17, buf, VF_11B, V3C_MUTED);
  }
}

// FT8/FT4 status row: slot progress (amber while the decoder runs), decodes, audio
// level (red when the waveform hits the ADC floor) and PSK Reporter
static void ft8DrawSlotRow() {
  char buf[32];
  uint8_t h = 0, m = 0, s = 0;
  uint16_t utcMs = 0;
  ft8GetSlotTime(&h, &m, &s, &utcMs);
  uint32_t slotLen = ft8GetDigitalMode() == FT8_DIG_FT4 ? 7500 : 15000;
  uint32_t slotMs = (s * 1000UL + utcMs) % slotLen;
  v3sIcon(VI_CLOCK11, 4, 49 + ftDy, V3C_LIME);
  spr.fillRoundRect(18, 52 + ftDy, 40, 7, 3, V3C_BAR_BG);
  int fill = slotMs * 40 / slotLen;
  if (fill >= 6) spr.fillRoundRect(18, 52 + ftDy, fill, 7, 3, ft8IsDecoding ? V3C_AMBER : V3C_LIME);
  snprintf(buf, sizeof(buf), "%u/%s s", (unsigned)(slotMs / 1000), slotLen == 7500 ? "7.5" : "15");
  v3sText(61, 59 + ftDy, buf, VF_11X, V3C_TEXT);

  // Slot sync: how the grid is known, and the DT (while scanning: the offset being tried)
  Ft8SyncState sync = ft8SyncState();
  uint16_t syncColor = sync == FT8_SYNC_SCAN ? V3C_AMBER : V3C_GOOD;
  v3sIcon(sync == FT8_SYNC_SCAN ? VI_SCAN : sync == FT8_SYNC_LOCK ? VI_CHECK : VI_GLOBE, 98, 48 + ftDy, syncColor);
  v3sText(113, 59 + ftDy, ft8SyncText(buf, sizeof(buf)), VF_105B, syncColor);

  v3sIcon(VI_RX10, 168, 50 + ftDy, ft8IsDecoding ? V3C_AMBER : V3C_MUTED);
  snprintf(buf, sizeof(buf), "Rx %d", ft8LastDecodeCount);
  v3sText(180, 59 + ftDy, buf, VF_105X, ft8IsDecoding ? V3C_AMBER : V3C_TEXT);

  int afW = (lastAdcVpp * 20) / 1200;
  if (afW > 20) afW = 20;
  v3sText(210, 59 + ftDy, "AF", VF_10B, V3C_MUTED);
  spr.fillRect(224, 53 + ftDy, 20, 6, V3C_BAR_BG);
  spr.fillRect(224, 53 + ftDy, afW, 6, lastAdcMin < 16 ? V3C_RED : V3C_GOOD);

  if (pskrEnabled()) {
    bool error = pskrHasError();
    if (error) strcpy(buf, "PSK !");
    else snprintf(buf, sizeof(buf), "PSK %lu", (unsigned long)pskrSentCount());
    v3sText(FT_ROW_END, 59 + ftDy, buf, VF_105B, error ? V3C_RED : V3C_GOOD, V3_RIGHT);
  }
}

// The "..." element: the settings of the decoder, the same place in every mode
static void ft8DrawMore() {
  bool focus = currentCmd == CMD_TABS && v3sTabFocus == V3E_MORE;
  spr.fillRoundRect(291, 48 + ftDy, 27, 14, 5, focus ? V3C_LIME : V3C_PANEL);
  spr.drawRoundRect(291, 48 + ftDy, 27, 14, 5, focus ? V3C_TEXT : V3C_LIME);
  for (int i = 0; i < 3; i++) spr.fillSmoothCircle(298 + i * 6, 55 + ftDy, 2, focus ? V3C_BG : V3C_LIME);
}

void ft8DrawContent(const char *statusLine) {
  uint8_t dig = ft8GetDigitalMode();
  bool compact = v3sCompact();
  ftDy = compact ? -7 : 0;
  ftDb = compact ? 23 : 0;
  const int top = 46 + ftDy, bottom = 147 + ftDb;
  bool message = statusLine && statusLine[0];
  bool map = dig != FT8_DIG_SSTV && !ft8IsFreeDig(dig) && ft8ViewMode == FT8_VIEW_MAP;

  if (dig == FT8_DIG_SSTV) {
    // The big image takes the status row too
    if (!message && !compact) sstvDrawStatus();
    sstvDrawBody();
  } else if (ft8IsTextDig(dig)) {
    if (!message) textDrawStatus();
    textDrawBody();
  } else if (dig == FT8_DIG_WEFAX) {
    if (!message) wefaxDrawStatus();
    wefaxDrawBody();
  } else if (map) {
    if (!message) ft8DrawSlotRow();
    ft8MapDraw(63 + ftDy, bottom - 1 - (63 + ftDy));
  } else {
    if (!message) ft8DrawSlotRow();
    if (ft8ViewMode == FT8_VIEW_SPLIT) {
      ft8DrawWaterfall(3, 63 + ftDy, 78, 72 + ftDb - ftDy);
      v3sText(3, 144 + ftDb, "200", VF_10B, V3C_MUTED);
      v3sText(81, 144 + ftDb, "2.9k Hz", VF_10B, V3C_MUTED, V3_RIGHT);
      if (ft8TrafficCount) ft8DrawMessages(false);
      else ft8DrawIdle(202);
    } else if (ft8ViewMode == FT8_VIEW_WATERFALL) {
      ft8DrawSpectrum(3, 314, 63 + ftDy, 82 + ftDy);
      ft8DrawWaterfall(3, 84 + ftDy, 314, 51 + ftDb - ftDy);
      v3sText(3, 144 + ftDb, "200", VF_10B, V3C_MUTED);
      v3sText(317, 144 + ftDb, "2.9k Hz", VF_10B, V3C_MUTED, V3_RIGHT);
    } else {
      if (ft8TrafficCount) ft8DrawMessages(true);
      else ft8DrawIdle(160);
    }
  }
  if (message) v3sText(4, 59 + ftDy, statusLine, VF_11X, V3C_TEXT, V3_LEFT, FT_ROW_END - 4);

  // The content area under the knob: ringed; amber and counting down while it has the knob
  v3sFocusRing(V3E_CONTENT, 0, top, 320, bottom - top);
  if (currentCmd == CMD_CONTENT) {
    spr.drawRoundRect(0, top, 320, bottom - top, 5, V3C_AMBER);
    spr.fillRect(0, bottom - 2, 320 * v3sIdleLeft / 10, 2, V3C_AMBER);
  }
  ft8DrawMore();
}

#else // Classic ESP32 screen

// Waterfall heat map: 16 RGB332 steps, black -> blue -> cyan -> green -> yellow -> red -> white
static const uint8_t wfLut[16] = {
  0x00, 0x01, 0x05, 0x06, 0x0A, 0x0F, 0x17, 0x3A,
  0x7D, 0xBC, 0xFC, 0xF4, 0xEC, 0xE4, 0xF2, 0xFF,
};

static inline uint16_t wfColor(uint8_t v) {
  uint8_t c = wfLut[v >> 4];
  return C332(c >> 5, (c >> 2) & 7, c & 3);
}

// Waterfall block: webWf rows (newest first) scaled into [x0, x0 + w) x [y0, y0 + rows * rowH)
static void ft8DrawWaterfall(int x0, int w, int y0, int rows, int rowH) {
  uint8_t *fb = (spr.getColorDepth() == 8) ? (uint8_t *)spr.getPointer() : NULL;
  for (int r = 0; r < rows && r < LCD_WF_ROWS; r++) {
    const uint8_t *row = &webWf[r * 120];
    for (int c = 0; c < LCD_WF_COLS; c++) {
      uint8_t v = row[c];
      if (v < 32) continue;   // keep the noise floor dark
      int xa = x0 + (c * w) / LCD_WF_COLS;
      int xb = x0 + ((c + 1) * w) / LCD_WF_COLS;
      if (xb <= xa) xb = xa + 1;
      if (fb) {
        uint8_t px = wfLut[v >> 4];
        for (int y = y0 + r * rowH; y < y0 + (r + 1) * rowH; y++) {
          int yb = y - sprBandY;   // Row inside the half-height sprite
          if (yb >= 0 && yb < SPR_BAND_H) memset(fb + yb * 320 + xa, px, xb - xa);
        }
      } else {
        spr.fillRect(xa, y0 + r * rowH, xb - xa, rowH, wfColor(v));
      }
    }
  }
}

// Live spectrum (newest waterfall row) as bars in [x0, x0 + w) with the baseline at yBase
static void ft8DrawSpectrum(int x0, int w, int yTop, int yBase) {
  int h = yBase - yTop;

  // 500 Hz grid with kHz labels
  spr.setTextDatum(TC_DATUM);
  spr.setTextColor(FT_DIM);
  for (int hz = 500; hz < FT_WF_HZ1; hz += 500) {
    int x = x0 + ((hz - FT_WF_HZ0) * w) / (FT_WF_HZ1 - FT_WF_HZ0);
    for (int y = yTop + 9; y < yBase; y += 2) spr.drawPixel(x, y, FT_GRID);
    if (hz % 1000 == 0) {
      char lbl[4];
      snprintf(lbl, sizeof(lbl), "%dk", hz / 1000);
      spr.drawString(lbl, x, yTop, 1);
    }
  }

  for (int c = 0; c < LCD_WF_COLS; c++) {
    uint8_t v = webWf[c];
    int barH = (v * h) / 255;
    if (barH <= 0) continue;
    int xa = x0 + (c * w) / LCD_WF_COLS;
    int xb = x0 + ((c + 1) * w) / LCD_WF_COLS;
    int bw = xb > xa ? xb - xa : 1;
    spr.fillRect(xa, yBase - barH, bw, barH, wfColor(v > 128 ? v : v / 2 + 64));
    spr.drawFastHLine(xa, yBase - barH, bw, FT_TEXT);
  }
  spr.drawFastHLine(x0, yBase, w, FT_GRID);

  // Markers for the stations decoded in the latest slot
  for (int i = 0; i < ft8TrafficCount; i++) {
    const FT8MessageEntry &e = ft8Traffic[i];
    if (strcmp(e.timeStr, ft8Traffic[0].timeStr)) break;
    if (e.freq < FT_WF_HZ0 || e.freq >= FT_WF_HZ1) continue;
    int x = x0 + ((e.freq - FT_WF_HZ0) * w) / (FT_WF_HZ1 - FT_WF_HZ0);
    spr.fillTriangle(x - 3, yBase - 5, x + 3, yBase - 5, x, yBase - 1, e.isCQ ? FT_CQ : FT_TEXT);
  }
}

static uint16_t ft8SnrColor(int snr) {
  if (snr >= -10) return FT_CQ;
  if (snr >= -17) return FT_CLOCK;
  return FT_SNR_LOW;
}

// One decoded message row; fresh rows (latest slot) are bright, older ones dimmed
static void ft8DrawMessageRow(const FT8MessageEntry &e, int x, int y, int w, bool stripe, bool withTime) {
  bool fresh = !strcmp(e.timeStr, ft8Traffic[0].timeStr);
  if (stripe) spr.fillRect(x, y, w, FT_ROW_H, FT_STRIPE);

  char buf[16];
  int tx = x + 2;
  spr.setTextDatum(TL_DATUM);
  if (withTime) {
    spr.setTextColor(FT_DIM);
    unsigned int uh = 0, um = 0, us = 0;         // timeStr is UTC
    sscanf(e.timeStr, "%u:%u:%u", &uh, &um, &us);
    uint8_t lh = uh, lm = um;
    clockToLocal(&lh, &lm);
    snprintf(buf, sizeof(buf), "%02u:%02u:%02u", lh, lm, us);
    spr.drawString(buf, tx, y + 4, 1);           // local HH:MM:SS
    tx += 52;
  }
  snprintf(buf, sizeof(buf), "%+d", e.snr);
  spr.setTextDatum(TR_DATUM);
  spr.setTextColor(fresh ? ft8SnrColor(e.snr) : FT_MUTED);
  spr.drawString(buf, tx + 24, y + 1, 2);
  tx += withTime ? 34 : 30;
  if (withTime) {
    snprintf(buf, sizeof(buf), "%u", e.freq);
    spr.setTextColor(FT_MUTED);
    spr.drawString(buf, tx + 30, y + 1, 2);
    tx += 38;
  }
  spr.setTextDatum(TL_DATUM);
  spr.setTextColor(fresh ? (e.isCQ ? FT_CQ : FT_TEXT) : (e.isCQ ? FT_CQ_OLD : FT_MUTED));
  spr.drawString(e.msg, tx, y + 1, 2);
}

static void ft8DrawMessages(int x, int y, int w, int rows, bool withTime) {
  int n = ft8TrafficCount < rows ? ft8TrafficCount : rows;
  for (int i = 0; i < n; i++)
    ft8DrawMessageRow(ft8Traffic[i], x, y + i * FT_ROW_H, w, i & 1, withTime);
}

// Placeholder shown until the first message is decoded
static void ft8DrawIdle(int cx, int y) {
  char buf[40];
  spr.setTextDatum(TC_DATUM);
  spr.setTextColor(FT_TEXT);
  spr.drawString(ft8GetDigitalMode() == FT8_DIG_FT4 ? "Listening for FT4" : "Listening for FT8", cx, y, 2);
  spr.setTextColor(FT_MUTED);
  snprintf(buf, sizeof(buf), "Audio Vpp %d  RMS %.0f", lastAdcVpp, lastBlockRms);
  spr.drawString(buf, cx, y + 22, 2);
  snprintf(buf, sizeof(buf), "RSSI %u dBuV  SNR %u dB", rssi, snr);
  spr.drawString(buf, cx, y + 40, 2);
  if (ft8LastDurationMs) {
    snprintf(buf, sizeof(buf), "Last slot: no decode (%lu ms)", (unsigned long)ft8LastDurationMs);
    spr.setTextColor(FT_DIM);
    spr.drawString(buf, cx, y + 62, 1);
  }
}

// FT8/FT4 decoder screen on the 320x170 sprite
void drawLayoutFT8(const char *statusLine1, const char *statusLine2) {
  char buf[48];
  spr.fillSprite(FT_BG);
  spr.setTextFont(1);   // numbered fonts below, not the radio layout's free font

  uint32_t fHz = (uint32_t)currentFrequency * 1000UL + currentBFO;
  bool mhz = freqUnitMhz();
  freqUnitFormat(buf, sizeof(buf), fHz, false, mhz);

  uint8_t clockH = 0, clockM = 0, clockS = 0;
  uint16_t utcMs = 0;
  ft8GetCurrentUTC(&clockH, &clockM, &clockS, &utcMs);
  clockToLocal(&clockH, &clockM);

  // Header: mode chip, band, dial frequency, local clock, WiFi, battery
  spr.fillRect(0, 0, 320, FT_TOP_H, FT_PANEL);
  int x = 2;
  bool ft4 = ft8GetDigitalMode() == FT8_DIG_FT4;
  x += drawChip(ft8GetDisplayModeDesc(), x, 1, FT_BG, ft4 ? C332(7, 4, 0) : FT_ACCENT, true) + 4;
  x += drawChip(getCurrentBand()->bandName, x, 1, FT_MUTED, FT_PANEL, false) + 6;

  spr.setTextColor(FT_TEXT);
  // Right-aligned to the width of the band's widest frequency, so the unit stays put
  char widest[16];
  freqUnitFormat(widest, sizeof(widest), getCurrentBand()->maximumFreq * 1000UL, false, mhz);
  for (char *c = widest; *c; c++) if (isdigit((unsigned char)*c)) *c = '0';
  x += spr.textWidth(widest, 2);
  spr.setTextDatum(MR_DATUM);
  spr.drawString(buf, x, 9, 2);
  spr.setTextDatum(ML_DATUM);
  spr.setTextColor(FT_MUTED);
  spr.drawString(mhz ? " MHz" : " kHz", x, 9, 2);

  snprintf(buf, sizeof(buf), "%02u:%02u:%02u", clockH, clockM, clockS);
  spr.setTextDatum(MR_DATUM);
  spr.setTextColor(FT_CLOCK);
  spr.drawString(buf, 218, 9, 2);

  bool hasVoltage = drawBattery(BATT_OFFSET_X, 1);
  drawWiFiIndicator(hasVoltage ? WIFI_OFFSET_X : BATT_OFFSET_X - 13, 1, FT_PANEL);

  // Slot progress (15 s), magenta while the decoder runs
  uint8_t slotH, slotM, slotS;
  uint16_t slotSubMs;
  ft8GetSlotTime(&slotH, &slotM, &slotS, &slotSubMs);
  uint32_t slotMs = (slotS % 15) * 1000UL + slotSubMs;
  spr.fillRect(0, FT_TOP_H, 320, 3, FT_STRIPE);
  spr.fillRect(0, FT_TOP_H, (slotMs * 320) / 15000, 3, ft8IsDecoding ? FT_DECODE : FT_CQ);

  if (ft8ViewMode == FT8_VIEW_SPLIT) {
    // Left: spectrum + waterfall at 1 px per bin; right: decoded messages
    ft8DrawSpectrum(0, 120, FT_BODY_Y, FT_BODY_Y + 24);
    ft8DrawWaterfall(0, 120, FT_BODY_Y + 25, (FT_BOT_Y - FT_BODY_Y - 25) / 3, 3);
    spr.drawFastVLine(121, FT_BODY_Y, FT_BOT_Y - FT_BODY_Y, FT_PANEL);
    if (ft8TrafficCount) ft8DrawMessages(123, FT_BODY_Y + 1, 197, FT_ROWS, false);
    else ft8DrawIdle(221, FT_BODY_Y + 23);
  } else if (ft8ViewMode == FT8_VIEW_MAP) {
    ft8MapDraw(FT_BODY_Y, ft8MapHeight());
  } else if (ft8ViewMode == FT8_VIEW_WATERFALL) {
    ft8DrawSpectrum(0, 320, FT_BODY_Y, FT_BODY_Y + 32);
    ft8DrawWaterfall(0, 320, FT_BODY_Y + 33, (FT_BOT_Y - FT_BODY_Y - 33) / 3, 3);
  } else {
    if (ft8TrafficCount) ft8DrawMessages(0, FT_BODY_Y + 1, 320, FT_ROWS, true);
    else ft8DrawIdle(160, FT_BODY_Y + 23);
  }

  // Footer: decode summary, audio level, speaker, IP (or a status message)
  spr.fillRect(0, FT_BOT_Y, 320, 170 - FT_BOT_Y, FT_PANEL);
  spr.setTextDatum(ML_DATUM);
  if (statusLine1 && statusLine1[0]) {
    spr.setTextColor(FT_TEXT);
    spr.drawString(statusLine1, 4, FT_BOT_Y + 8, 2);
  } else {
    if (ft8IsDecoding) {
      spr.setTextColor(FT_DECODE);
      spr.drawString("Decoding...", 4, FT_BOT_Y + 8, 2);
    } else {
      spr.setTextColor(FT_MUTED);
      snprintf(buf, sizeof(buf), "Rx %d", ft8LastDecodeCount);
      spr.drawString(buf, 4, FT_BOT_Y + 8, 2);
      // Slot sync: a dot (amber while scanning), the state and the DT or scan offset
      uint16_t syncColor = ft8SyncState() == FT8_SYNC_SCAN ? FT_DECODE : FT_CQ;
      spr.fillCircle(46, FT_BOT_Y + 8, 3, syncColor);
      spr.setTextColor(syncColor);
      spr.drawString(ft8SyncText(buf, sizeof(buf)), 52, FT_BOT_Y + 8, 2);
    }

    // Audio level meter: ADC peak-to-peak, red when the waveform hits the ADC floor (clipping)
    int afW = (lastAdcVpp * 32) / 1200;
    if (afW > 32) afW = 32;
    spr.setTextColor(FT_DIM);
    spr.drawString("AF", 112, FT_BOT_Y + 8, 1);
    spr.fillRect(126, FT_BOT_Y + 5, 32, 6, FT_BG);
    spr.fillRect(126, FT_BOT_Y + 5, afW, 6, lastAdcMin < 16 ? FT_WARN : FT_ACCENT);

    // Speaker icon, crossed out when muted
    int sx = 162, sy = FT_BOT_Y + 4;
    uint16_t sc = ft8SpeakerMuted ? FT_MUTED : FT_TEXT;
    spr.fillRect(sx, sy + 2, 3, 4, sc);
    spr.fillTriangle(sx + 2, sy + 4, sx + 6, sy, sx + 6, sy + 8, sc);
    if (ft8SpeakerMuted) {
      spr.drawLine(sx + 8, sy + 1, sx + 13, sy + 7, FT_WARN);
      spr.drawLine(sx + 8, sy + 7, sx + 13, sy + 1, FT_WARN);
    } else {
      spr.drawLine(sx + 9, sy + 2, sx + 9, sy + 6, sc);
      spr.drawLine(sx + 12, sy, sx + 12, sy + 8, sc);
    }

    // PSKReporter upload on: arrow icon + spots sent (red when the last upload failed)
    if (pskrEnabled()) {
      uint16_t pc = pskrHasError() ? FT_WARN : FT_ACCENT;
      spr.fillTriangle(180, FT_BOT_Y + 8, 184, FT_BOT_Y + 3, 188, FT_BOT_Y + 8, pc);
      spr.fillRect(183, FT_BOT_Y + 8, 3, 5, pc);
      snprintf(buf, sizeof(buf), pskrHasError() ? "!" : "%lu", (unsigned long)pskrSentCount());
      spr.setTextDatum(ML_DATUM);
      spr.setTextColor(pc);
      spr.drawString(buf, 191, FT_BOT_Y + 8, 1);
    }

    spr.setTextDatum(MR_DATUM);
    spr.setTextColor(WiFi.status() == WL_CONNECTED ? FT_ACCENT : FT_CLOCK);
    spr.drawString(getWiFiIPAddress(), 318, FT_BOT_Y + 8, 1);
  }

  // Menu/command side bar on top of everything
  if (currentCmd != CMD_NONE) {
    drawSideBar(currentCmd, MENU_OFFSET_X, MENU_OFFSET_Y, MENU_DELTA_X);
  }
}

#endif

// Serial H: H<n> sets the spike threshold (0 = off), HA toggles the on/off A/B test, H prints the tally
void ft8SpikeCommand(const char *args) {
  while (*args == ' ') args++;
  if (*args == 'A' || *args == 'a') {
    spikeAB = !spikeAB;
    abSlots[0] = abSlots[1] = abDecodes[0] = abDecodes[1] = 0;
  } else if (isDigit(*args)) {
    spikeThrSet = (int16_t)atoi(args);
  }
  Serial.printf("[FT8] Spike filter threshold %d%s, A/B %s: off %lu decodes in %lu slots, on (%d) %lu decodes in %lu slots\r\n",
                spikeThrSet, spikeThrSet ? "" : " (off)", spikeAB ? "RUNNING" : "stopped",
                (unsigned long)abDecodes[0], (unsigned long)abSlots[0], spikeThrSet,
                (unsigned long)abDecodes[1], (unsigned long)abSlots[1]);
}
