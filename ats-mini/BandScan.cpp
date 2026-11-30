#include "Common.h"

#if defined(BOARD_V3S)

#include "Utils.h"
#include "Menu.h"
#include "Draw.h"
#include "AutoCal.h"
#include "Layout-FT8.h"
#include "Ft8Tx.h"
#include "MenuScreen.h"
#include "BandScan.h"
#include "Si5351Ctl.h"
#include "Button.h"
#include "Ota.h"

extern ButtonTracker pb1;
uint32_t consumeEncoderCounts();

#define TUNE_DELAY_FM       60
#define TUNE_DELAY_AM_SSB   80
#define TUNE_TIMEOUT_MS    500
#define REDRAW_MS          300
#define PEAK_ABOVE_FLOOR     6   // dB
// SSB/CW: weak HF signals are only a few dB above a floor that often reads 0
#define PEAK_ABOVE_FLOOR_SSB 2   // dB
#define SSB_SETTLE_MS       30   // wait before each of the two RSSI reads

static uint8_t scanRssi[BANDSCAN_POINTS];
static uint8_t scanSnr[BANDSCAN_POINTS];
static uint16_t scanPeaks[BANDSCAN_PEAKS];
static uint8_t scanPeakCnt = 0;
static BandScanInfo info = {};

static volatile bool pending = false;
static volatile bool running = false;
static volatile bool stopFlag = false;
static uint32_t reqFrom, reqTo;
static bool reqWeb;

const char *bandScanBlocked()
{
  if(autoCalActive()) return("calibration running");
  if(ft8TxRadioDown()) return("transmitting");
  return(nullptr);
}

bool bandScanRequest(uint32_t from, uint32_t to, bool fromWeb)
{
  if(running || pending || bandScanBlocked()) return(false);
  reqFrom = from;
  reqTo = to;
  reqWeb = fromWeb;
  pending = true;
  return(true);
}

void bandScanStop()
{
  pending = false;
  stopFlag = true;
}

bool bandScanRunning() { return(running || pending); }
const BandScanInfo &bandScanInfo() { return(info); }
uint32_t bandScanFreq(int point) { return(info.from + point * info.step); }
uint32_t bandScanTunedHz()
{
  if(currentMode == FM) return((uint32_t)currentFrequency * 10000);
  return((uint32_t)currentFrequency * 1000 + (isSSB() ? currentBFO : 0));
}
uint8_t bandScanRssi(int point) { return(point >= 0 && point < info.done ? scanRssi[point] : 0); }
uint8_t bandScanSnr(int point) { return(point >= 0 && point < info.done ? scanSnr[point] : 0); }
int bandScanPeakCount() { return(scanPeakCnt); }
int bandScanPeak(int i) { return(i >= 0 && i < scanPeakCnt ? scanPeaks[i] : 0); }

bool bandScanCurrent()
{
  return(info.rev && info.band == bandIdx && info.mode == currentMode);
}

// Stations or signals: local maxima well above the noise floor, the strongest ones
static void findPeaks()
{
  scanPeakCnt = 0;
  if(!info.done) return;

  // Noise floor: 25th percentile of the RSSI values
  uint16_t hist[256] = {};
  for(int i = 0; i < info.done; i++) hist[scanRssi[i]]++;
  int floor = 0;
  for(int sum = 0; floor < 255; floor++)
    if((sum += hist[floor]) * 4 >= info.done) break;

  // FM stations are wider than one step
  int span = info.mode == FM ? 2 : 1;
  bool ssb = info.mode == LSB || info.mode == USB;
  int above = ssb ? PEAK_ABOVE_FLOOR_SSB : PEAK_ABOVE_FLOOR;
  for(int i = 0; i < info.done; i++)
  {
    uint8_t v = scanRssi[i];
    if(v < floor + above) continue;

    bool top = true;
    for(int d = 1; top && d <= span; d++)
    {
      if(i - d >= 0 && scanRssi[i - d] >= v) top = false;
      if(i + d < info.done && scanRssi[i + d] > v) top = false;
    }
    if(!top) continue;

    if(scanPeakCnt < BANDSCAN_PEAKS) scanPeaks[scanPeakCnt++] = i;
    else
    {
      int weak = 0;
      for(int k = 1; k < scanPeakCnt; k++)
        if(scanRssi[scanPeaks[k]] < scanRssi[scanPeaks[weak]]) weak = k;
      if(v <= scanRssi[scanPeaks[weak]]) continue;
      // Drop the weakest, keep the frequency order
      memmove(&scanPeaks[weak], &scanPeaks[weak + 1], (scanPeakCnt - weak - 1) * sizeof(scanPeaks[0]));
      scanPeaks[scanPeakCnt - 1] = i;
    }
  }
}

static void scanRange(uint32_t from, uint32_t to)
{
  const Band *band = getCurrentBand();
  uint32_t unit = currentMode == FM ? 10000 : 1000;   // band limits are in chip units
  uint32_t step;

  if(currentMode == FM) step = 100000;
  else if(isSSB()) step = 1000;   // SSB and CW, measured in AM: whole kHz only
  else if(band->bandType == MW_BAND_TYPE || band->bandType == LW_BAND_TYPE)
    step = getCurrentStep()->step == 10 ? 10000 : 9000;
  else step = 5000;

  uint32_t lo = band->minimumFreq * unit, hi = band->maximumFreq * unit;
  if(from && to && from < to && to > lo && from < hi)
  {
    lo = from > lo ? from : lo;
    hi = to < hi ? to : hi;
  }

  uint32_t first = (lo + step - 1) / step * step;
  int count = first <= hi ? (hi - first) / step + 1 : 1;

  // Too wide for the table: a window around the tuned frequency
  if(count > BANDSCAN_POINTS)
  {
    int32_t start = (int32_t)(bandScanTunedHz() / step - BANDSCAN_POINTS / 2) * (int32_t)step;
    int32_t last = (int32_t)(hi / step - BANDSCAN_POINTS + 1) * (int32_t)step;
    if(start > last) start = last;
    if(start > (int32_t)first) first = start;
    count = BANDSCAN_POINTS;
  }

  info.from = first;
  info.step = step;
  info.count = count;
  info.done = 0;
  info.band = bandIdx;
  info.mode = currentMode;
}

// A push on the knob or a stop from the web ends the sweep
static bool scanAborted()
{
  otaLoopAlive();   // the sweep blocks loop()
  if(pb1.update(digitalRead(ENCODER_PUSH_BUTTON) == LOW, 0).isPressed)
  {
    // Wait for the release, so that loop() does not see a click
    while(pb1.update(digitalRead(ENCODER_PUSH_BUTTON) == LOW).isPressed) delay(20);
    return(true);
  }
  return(stopFlag);
}

static void scanSweep()
{
  rx.setMaxDelaySetFrequency(currentMode == FM ? TUNE_DELAY_FM : TUNE_DELAY_AM_SSB);
  muteOn(MUTE_TEMP, true);
  uint16_t savedFreq = rxGetFrequency();
  // SSB and CW: the SI4732 SSB RSSI hardly follows the tuning, so the sweep
  // runs in AM with the 1 kHz filter, where it does
  bool ssb = isSSB();
  uint16_t savedDial = currentFrequency;
  int savedBfo = currentBFO;
  if(ssb)
  {
    const Band *band = getCurrentBand();
    unloadSSB();
    rx.setAM(band->minimumFreq, band->maximumFreq, savedDial, 1);
    rx.setRefClock(rxRefClockHz());
    rx.setGpioCtl(1, 0, 0);   // same antenna switching as useBand()
    rx.setGpio(1, 0, 0);
    rx.setBandwidth(4, 1);    // 1.0 kHz, power line filter on
    rx.setAmSoftMuteMaxAttenuation(0);
    rx.setAutomaticGainControl(0, 0);   // AGC on, no attenuation
    rx.setTuneFrequencyFast(0);         // left on by SSB: RSSI would not be valid
    muteOn(MUTE_TEMP, true);  // the power up may have unmuted
  }

  uint32_t start = millis(), drawn = start;
  drawScreen();

  while(info.done < info.count)
  {
    uint32_t hz = bandScanFreq(info.done);
    uint16_t freq = currentMode == FM ? hz / 10000 : hz / 1000;

    rxSetFrequency(freq);
    uint32_t tuned = millis();
    do
    {
      delay(10);
      rx.getStatus(0, 0);
    }
    while(!rx.getTuneCompleteTriggered() && millis() - tuned < TUNE_TIMEOUT_MS);

    // SSB and CW: let the detector settle and keep the better of two reads
    uint8_t level = 0, quality = 0;
    for(int i = ssb ? 2 : 1; i; i--)
    {
      if(ssb) delay(SSB_SETTLE_MS);
      rx.getCurrentReceivedSignalQuality();
      level = max(level, rx.getCurrentRSSI());
      quality = max(quality, rx.getCurrentSNR());
    }
    // On HF a weak signal often reads RSSI 0 here while its SNR does not
    if(ssb) level = max(level, quality);
    scanRssi[info.done] = level;
    scanSnr[info.done] = quality;
    info.done++;
    info.ms = millis() - start;

    if(scanAborted()) break;

    if(millis() - drawn >= REDRAW_MS)
    {
      drawScreen();
      drawn = millis();
    }
  }

  info.cancelled = info.done < info.count;
  info.ms = millis() - start;

  if(ssb)
  {
    // Back to SSB: patch, filter, AGC and the dial as they were
    bands[bandIdx].currentFreq = savedDial;
    selectBand(bandIdx, false);
    currentBFO = savedBfo;
    applySSBBfo();
  }
  else rxSetFrequency(savedFreq);
  muteOn(MUTE_TEMP, false);
  rx.setMaxDelaySetFrequency(TUNE_DELAY_DEFAULT);
}

// The decoder paused for the sweep, and its speaker switch
static uint8_t pausedDig = FT8_DIG_OFF;
static bool pausedMuted;

static void resumeDecoder()
{
  if(pausedDig == FT8_DIG_OFF) return;
  ft8SetDigitalMode(pausedDig);
  ft8SetSpeakerMuted(pausedMuted);
  pausedDig = FT8_DIG_OFF;
}

bool bandScanTick()
{
  if(!pending) return(false);
  if(bandScanBlocked()) { pending = false; resumeDecoder(); return(false); }
  // A decoder pauses first. The sweep starts on the next pass, once the
  // decoders have let go of the audio
  if(ft8GetDigitalMode() != FT8_DIG_OFF)
  {
    pausedDig = ft8GetDigitalMode();
    pausedMuted = ft8IsSpeakerMuted();
    ft8SetDigitalMode(FT8_DIG_OFF);
    return(false);
  }

  uint16_t prevCmd = currentCmd;

  stopFlag = false;
  scanPeakCnt = 0;
  scanRange(reqFrom, reqTo);
  info.cancelled = false;
  info.ms = 0;
  info.rev++;
  running = true;
  pending = false;
  currentCmd = CMD_SCAN;

  scanSweep();
  findPeaks();
  info.rev++;
  running = false;
  resumeDecoder();

  // Knob turns made during the sweep are dropped
  consumeEncoderCounts();
  webEncDelta = 0;
  webBtnEvent = 0;
  seekStop = false;

  v3sScanDone();
  // A sweep stopped by a push stays on the page, with what it has found
  if(reqWeb) currentCmd = prevCmd;

  drawScreen();
  return(true);
}

#endif
