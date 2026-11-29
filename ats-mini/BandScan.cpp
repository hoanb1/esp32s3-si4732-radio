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
#include "Button.h"

extern ButtonTracker pb1;
uint32_t consumeEncoderCounts();

#define TUNE_DELAY_FM       60
#define TUNE_DELAY_AM_SSB   80
#define TUNE_TIMEOUT_MS    500
#define REDRAW_MS          300
#define PEAK_ABOVE_FLOOR     6   // dB

static uint8_t scanRssi[BANDSCAN_POINTS];
static uint8_t scanSnr[BANDSCAN_POINTS];
static uint16_t scanPeaks[BANDSCAN_PEAKS];
static uint8_t scanPeakCnt = 0;
static BandScanInfo info = {};

static volatile bool pending = false;
static volatile bool running = false;
static volatile bool stopFlag = false;
static uint16_t reqFrom, reqTo;
static bool reqWeb;

const char *bandScanBlocked()
{
  if(ft8GetDigitalMode() != FT8_DIG_OFF) return("stop the decoder first");
  if(autoCalActive()) return("calibration running");
  if(ft8TxRadioDown()) return("transmitting");
  return(nullptr);
}

bool bandScanRequest(uint16_t from, uint16_t to, bool fromWeb)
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
uint16_t bandScanFreq(int point) { return(info.from + point * info.step); }
uint8_t bandScanRssi(int point) { return(point >= 0 && point < info.done ? scanRssi[point] : 0); }
uint8_t bandScanSnr(int point) { return(point >= 0 && point < info.done ? scanSnr[point] : 0); }
int bandScanPeakCount() { return(scanPeakCnt); }
int bandScanPeak(int i) { return(i >= 0 && i < scanPeakCnt ? scanPeaks[i] : 0); }

bool bandScanCurrent()
{
  return(info.rev && info.band == bandIdx && info.mode == currentMode);
}

// Stations: local maxima well above the noise floor, the strongest ones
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

  // FM stations are about two 100 kHz steps wide
  int span = info.mode == FM ? 2 : 1;
  for(int i = 0; i < info.done; i++)
  {
    uint8_t v = scanRssi[i];
    if(v < floor + PEAK_ABOVE_FLOOR) continue;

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

static void scanRange(uint16_t from, uint16_t to)
{
  const Band *band = getCurrentBand();
  int step;

  if(currentMode == FM) step = 10;
  else if(isSSB()) step = 3;
  else if(band->bandType == MW_BAND_TYPE || band->bandType == LW_BAND_TYPE)
    step = getCurrentStep()->step == 10 ? 10 : 9;
  else step = 5;

  int lo = band->minimumFreq, hi = band->maximumFreq;
  if(from && to && from < to && to > lo && from < hi)
  {
    lo = from > lo ? from : lo;
    hi = to < hi ? to : hi;
  }

  int first = (lo + step - 1) / step * step;
  int count = first <= hi ? (hi - first) / step + 1 : 1;

  // Too wide for the table: a window around the tuned frequency
  if(count > BANDSCAN_POINTS)
  {
    int start = (currentFrequency / step - BANDSCAN_POINTS / 2) * step;
    if(start + (BANDSCAN_POINTS - 1) * step > hi) start = (hi / step - BANDSCAN_POINTS + 1) * step;
    if(start > first) first = start;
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
static bool scanAborted(bool &byButton)
{
  if(pb1.update(digitalRead(ENCODER_PUSH_BUTTON) == LOW, 0).isPressed)
  {
    // Wait for the release, so that loop() does not see a click
    while(pb1.update(digitalRead(ENCODER_PUSH_BUTTON) == LOW).isPressed) delay(20);
    byButton = true;
    return(true);
  }
  return(stopFlag);
}

static void scanSweep(bool &byButton)
{
  rx.setMaxDelaySetFrequency(currentMode == FM ? TUNE_DELAY_FM : TUNE_DELAY_AM_SSB);
  muteOn(MUTE_TEMP, true);
  uint16_t savedFreq = rxGetFrequency();

  uint32_t start = millis(), drawn = start;
  drawScreen();

  while(info.done < info.count)
  {
    rxSetFrequency(bandScanFreq(info.done));

    uint32_t tuned = millis();
    do
    {
      delay(10);
      rx.getStatus(0, 0);
    }
    while(!rx.getTuneCompleteTriggered() && millis() - tuned < TUNE_TIMEOUT_MS);

    rx.getCurrentReceivedSignalQuality();
    scanRssi[info.done] = rx.getCurrentRSSI();
    scanSnr[info.done] = rx.getCurrentSNR();
    info.done++;
    info.ms = millis() - start;

    if(scanAborted(byButton)) break;

    if(millis() - drawn >= REDRAW_MS)
    {
      drawScreen();
      drawn = millis();
    }
  }

  info.cancelled = info.done < info.count;
  info.ms = millis() - start;

  rxSetFrequency(savedFreq);
  if(isSSB()) applySSBBfo();
  muteOn(MUTE_TEMP, false);
  rx.setMaxDelaySetFrequency(TUNE_DELAY_DEFAULT);
}

bool bandScanTick()
{
  if(!pending) return(false);
  if(bandScanBlocked()) { pending = false; return(false); }

  uint16_t prevCmd = currentCmd;
  bool byButton = false;

  stopFlag = false;
  scanPeakCnt = 0;
  scanRange(reqFrom, reqTo);
  info.cancelled = false;
  info.ms = 0;
  info.rev++;
  running = true;
  pending = false;
  currentCmd = CMD_SCAN;

  scanSweep(byButton);
  findPeaks();
  info.rev++;
  running = false;

  // Knob turns made during the sweep are dropped
  consumeEncoderCounts();
  webEncDelta = 0;
  webBtnEvent = 0;
  seekStop = false;

  v3sScanDone();
  if(reqWeb) currentCmd = prevCmd;
  else if(byButton) v3sBack();

  drawScreen();
  return(true);
}

#endif
