#include "Common.h"
#include "Menu.h"
#include "Utils.h"
#include "Layout-FT8.h"
#if HAS_TX
#include "Ft8Tx.h"
#endif
#include <ft8_lib.h>
#include "AutoCalMath.h"
#include "AutoCal.h"
#include "Presets.h"
#include <atomic>

#ifdef BOARD_V3S
#define CAL_BLOCKS     4       // ADC blocks per FFT frame (160 ms each)
#define CAL_NFFT    4096
#define CAL_FRAMES    20
#else
#define CAL_BLOCKS     1       // less heap on the classic ESP32
#define CAL_NFFT    1024
#define CAL_FRAMES    80
#endif
#define CAL_SAMPLES (CAL_BLOCKS * FT8_BLOCK_SAMPLES)
#define CAL_SETTLE    10       // blocks skipped after tuning
#define CAL_TIMEOUT 40000      // ms

#define CAL_BAND       1       // "ALL": 150..30000 kHz, borrowed during the measurement
#define CAL_BW_IDX     5       // SSB 4.0 kHz

static_assert(CAL_FRAMES <= acal::MAX_FRAMES && CAL_SAMPLES <= CAL_NFFT, "Auto Cal frame setup");

static std::atomic<AutoCalState> state{AUTOCAL_IDLE};
static std::atomic<bool> feeding{false};   // the decode task is inside autoCalFeed()
static const char *error = "";
static uint16_t refKhz = 0;
static bool lcdOwned = false;
static int16_t oldPpm10 = 0, resultPpm10 = 0;
static acal::Result result = {};

// Radio state to return to
static Band savedBand;
static int savedBandIdx;
static uint16_t savedFreq;
static int16_t savedBfo;
static uint16_t tunedFreq;

// Measurement
static kiss_fftr_cfg cfg = NULL;
static float *timeBuf = NULL, *mag = NULL;
static kiss_fft_cpx *spec = NULL;
static acal::Collector collector;
static int settle, fill;
static uint32_t nextBlock, startTime;
static int shownProgress;

// LCD menu
static int choice = 1;
static bool saveSelected = true;

// Called from loop() after the state has left AUTOCAL_RUNNING (or before it enters it)
static void freeBuffers()
{
  // Let a feed that started while running finish with the buffers
  while(feeding) delay(1);
  free(cfg);     cfg = NULL;
  free(timeBuf); timeBuf = NULL;
  free(spec);    spec = NULL;
  free(mag);     mag = NULL;
}

static void fail(const char *why)
{
  error = why;
  state = AUTOCAL_FAILED;
}

static bool radioUntouched()
{
  return bandIdx == CAL_BAND && currentMode == USB && currentFrequency == tunedFreq &&
         currentBFO == 0 && ssbPpmCal10 == oldPpm10;
}

// Give the radio back. The caller has already left AUTOCAL_RUNNING.
static void restoreRadio()
{
  freeBuffers();
  if(radioUntouched())
  {
    bands[CAL_BAND] = savedBand;
    selectBand(savedBandIdx, false);
    updateFrequency(savedFreq);
    if(isSSB()) updateBFO(savedBfo);
  }
  else
  {
    // The user retuned during the measurement: keep that, only return what was borrowed
    if(bandIdx == CAL_BAND)
    {
      bands[CAL_BAND].bandwidthIdx = savedBand.bandwidthIdx;
      setBandwidth();
    }
    else
      bands[CAL_BAND] = savedBand;
    // The offset was left out during the measurement
    if(isSSB()) applySSBBfo();
    ft8ApplyAudio();
  }
  if(muteOn(MUTE_MAIN) || muteOn(MUTE_SQUELCH))
    if(ft8GetDigitalMode() == FT8_DIG_OFF) rx.setAudioMute(true);
}

void autoCalStart(uint16_t ref, bool lcd)
{
  if(state == AUTOCAL_RUNNING) return;
  lcdOwned = lcd;
  refKhz = ref;
  error = "";
  result = {};
  oldPpm10 = resultPpm10 = ssbPpmCal10;

  if(!ref)
  {
    if(currentMode == FM) { fail("not in FM"); return; }
    refKhz = (currentFrequency * 1000L + currentBFO + 500) / 1000;
  }
  if(refKhz < bands[CAL_BAND].minimumFreq + 1 || refKhz > bands[CAL_BAND].maximumFreq)
  {
    fail("out of range");
    return;
  }
#if HAS_TX
  if(ft8TxBusy()) { fail("TX busy"); return; }
#endif

  cfg     = kiss_fftr_alloc(CAL_NFFT, 0, NULL, NULL);
  timeBuf = (float *)malloc(CAL_NFFT * sizeof(float));
  spec    = (kiss_fft_cpx *)malloc((CAL_NFFT / 2 + 1) * sizeof(kiss_fft_cpx));
  mag     = (float *)malloc((CAL_NFFT / 2 + 1) * sizeof(float));
  if(!cfg || !timeBuf || !spec || !mag)
  {
    freeBuffers();
    fail("no memory");
    return;
  }

  savedBandIdx = bandIdx;
  savedFreq = currentFrequency;
  savedBfo = currentBFO;
  savedBand = bands[CAL_BAND];

  collector.reset();
  settle = CAL_SETTLE;
  fill = 0;
  shownProgress = -1;
  startTime = millis();

  // From here on the speaker is off, the decoder is paused and settings are not saved
  state = AUTOCAL_RUNNING;
  bands[CAL_BAND].bandMode = USB;
  bands[CAL_BAND].currentFreq = refKhz - 1;
  bands[CAL_BAND].bandwidthIdx = CAL_BW_IDX;
  selectBand(CAL_BAND, false);
  tunedFreq = currentFrequency;
}

static void feedFrame(const float *samples, int n, uint32_t block)
{
  if(state != AUTOCAL_RUNNING || collector.total >= CAL_FRAMES) return;
  if(settle > 0) { settle--; return; }
  if(fill && block != nextBlock) fill = 0;   // a gap would break the frame's phase
  nextBlock = block + 1;
  if(fill + n > CAL_SAMPLES) return;

  memcpy(timeBuf + fill, samples, n * sizeof(float));
  fill += n;
  if(fill < CAL_SAMPLES) return;

  float freq = 0.0f, snr = 0.0f;
  bool found = acal::analyzeFrame(cfg, timeBuf, CAL_SAMPLES, CAL_NFFT, spec, mag, &freq, &snr);
  collector.add(found, freq, snr);
  fill = 0;
}

void autoCalFeed(const float *samples, int n, uint32_t block)
{
  // Raised before the state check in feedFrame(), so freeBuffers() cannot miss this call
  feeding = true;
  feedFrame(samples, n, block);
  feeding = false;
}

void autoCalSave()
{
  if(state != AUTOCAL_DONE) return;
  ssbPpmCal10 = resultPpm10;
  ssbPpmSave();
  rxSetFrequency(currentFrequency);
  if(isSSB()) applySSBBfo();
  state = AUTOCAL_IDLE;
}

void autoCalCancel()
{
  bool running = state == AUTOCAL_RUNNING;
  state = AUTOCAL_IDLE;
  if(running) restoreRadio();
}

bool autoCalActive()
{
  return state == AUTOCAL_RUNNING;
}

static int progressPercent()
{
  if(state != AUTOCAL_RUNNING) return state == AUTOCAL_DONE ? 100 : 0;
  return collector.total * 100 / CAL_FRAMES;
}

bool autoCalTick()
{
  if(state != AUTOCAL_RUNNING) return false;

  if(lcdOwned && currentCmd != CMD_AUTOCAL)
  {
    autoCalCancel();
    return true;
  }

  if(!radioUntouched())
    fail("radio changed");
  else if(collector.total >= CAL_FRAMES)
  {
    result = collector.result();
    if(result.verdict == acal::VERDICT_NO_CARRIER)
      fail("no carrier");
    else if(result.verdict == acal::VERDICT_UNSTABLE)
      fail("unstable signal");
    else
    {
      resultPpm10 = acal::newPpm10(oldPpm10, acal::deltaPpm(result.freqHz, refKhz));
      saveSelected = true;
      state = AUTOCAL_DONE;
    }
  }
  else if(millis() - startTime > CAL_TIMEOUT)
    fail("no audio");

  if(state != AUTOCAL_RUNNING)
  {
    restoreRadio();
    return true;
  }

  int progress = progressPercent();
  if(progress == shownProgress) return false;
  shownProgress = progress;
  return true;
}

AutoCalInfo autoCalInfo()
{
  AutoCalInfo i;
  i.state = state;
  i.refKhz = refKhz;
  i.progress = progressPercent();
  i.error = error;
  i.freqHz = result.freqHz;
  i.stdHz = result.stdHz;
  i.snrDb = result.snrDb;
  i.oldPpm10 = oldPpm10;
  i.newPpm10 = resultPpm10;
  i.good = result.stdHz < 0.5f && result.snrDb > 25.0f;
  return i;
}

void autoCalStatusJson(char *buf, size_t len)
{
  static const char *names[] = { "idle", "measuring", "done", "failed" };
  AutoCalInfo i = autoCalInfo();
  snprintf(buf, len,
           "{\"state\":\"%s\",\"ref\":%u,\"progress\":%d,\"error\":\"%s\",\"hz\":%.2f,\"std\":%.2f,"
           "\"snr\":%.1f,\"old_ppm\":%.1f,\"new_ppm\":%.1f,\"quality\":\"%s\",\"ppm\":%.1f}",
           names[i.state], i.refKhz, i.progress, i.error, i.freqHz, i.stdHz, i.snrDb,
           i.oldPpm10 / 10.0f, i.newPpm10 / 10.0f, i.good ? "good" : "fair", ssbPpmCal10 / 10.0f);
}

//
// LCD menu
//

static const uint16_t choiceKhz[AUTOCAL_CHOICES] = { CAL_REF_KHZ[0], CAL_REF_KHZ[1], CAL_REF_KHZ[2], 0 };

const char *autoCalChoiceName(int idx)
{
  static const char *names[AUTOCAL_CHOICES] = { "5 MHz", "10 MHz", "15 MHz", "Current" };
  return names[idx];
}

int autoCalChoice() { return choice; }
bool autoCalSaveSelected() { return saveSelected; }

#if defined(BOARD_V3S)
static int8_t menuCursor;   // choosing the reference: -1 Back, 0 a reference, 1 Exit
int autoCalMenuCursor() { return menuCursor; }
#endif

void autoCalMenuOpen()
{
  // A result that was neither saved nor cancelled is offered again
  if(state == AUTOCAL_FAILED) state = AUTOCAL_IDLE;
  saveSelected = true;
#if defined(BOARD_V3S)
  menuCursor = 0;
#endif
}

void autoCalMenuRotate(int dir)
{
#if defined(BOARD_V3S)
  if(state == AUTOCAL_IDLE)
  {
    // Back, the references, Exit
    int pos = menuCursor < 0 ? 0 : menuCursor > 0 ? AUTOCAL_CHOICES + 1 : choice + 1;
    pos = (pos + (dir > 0 ? 1 : AUTOCAL_CHOICES + 1)) % (AUTOCAL_CHOICES + 2);
    menuCursor = !pos ? -1 : pos > AUTOCAL_CHOICES ? 1 : 0;
    if(!menuCursor) choice = pos - 1;
  }
#else               // V3S: push saves, hold cancels
  if(state == AUTOCAL_IDLE)
    choice = (choice + (dir > 0 ? 1 : AUTOCAL_CHOICES - 1)) % AUTOCAL_CHOICES;
  else if(state == AUTOCAL_DONE)
    saveSelected = dir < 0;   // Save is the upper row: extra detents must not flip back and forth
#endif
}

void autoCalMenuClick()
{
  switch(state)
  {
    case AUTOCAL_IDLE:
#if defined(BOARD_V3S)
      if(menuCursor) { currentCmd = menuCursor < 0 ? CMD_CALMENU : CMD_NONE; return; }
#endif
      autoCalStart(choiceKhz[choice], true);
      return;
    case AUTOCAL_DONE:
      if(saveSelected) autoCalSave(); else autoCalCancel();
      break;
#if defined(BOARD_V3S)
    case AUTOCAL_RUNNING:
      return;   // "Hold: cancel" only
    case AUTOCAL_FAILED:
      autoCalStart(choiceKhz[choice], true);   // push: retry
      return;
#endif
    default:
      autoCalCancel();
      break;
  }
  currentCmd = CMD_CALMENU;
}
