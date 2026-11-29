#ifndef BAND_SCAN_H
#define BAND_SCAN_H

#include "Common.h"

#if defined(BOARD_V3S)

// Band scan: sweeps a band once, keeps RSSI/SNR per step and the strongest
// stations (SSB/CW: signals), then goes back to the frequency it started from.
// FM steps 100 kHz, MW/LW 9 or 10 kHz, SW AM 5 kHz, SSB and CW 1 kHz
// (measured with the AM detector and its 1 kHz filter).

#define BANDSCAN_POINTS 450
#define BANDSCAN_PEAKS    8

struct BandScanInfo
{
  uint32_t from, step;    // Hz
  uint16_t count, done;   // points of the range, points measured
  uint8_t  band, mode;    // what was scanned
  bool     cancelled;
  uint32_t ms;            // duration of the sweep
  uint32_t rev;           // changes when a sweep starts or ends, 0: never scanned
};

const char *bandScanBlocked();      // why a sweep may not run now, nullptr if it may
// Ask for a sweep of from..to (Hz, 0: the whole band); loop() runs it
bool bandScanRequest(uint32_t from, uint32_t to, bool fromWeb);
void bandScanStop();
bool bandScanTick();                // call from loop(): true if a sweep ran
bool bandScanRunning();
const BandScanInfo &bandScanInfo();
uint32_t bandScanFreq(int point);   // Hz
uint32_t bandScanTunedHz();         // the dial frequency now, Hz
uint8_t bandScanRssi(int point);
uint8_t bandScanSnr(int point);
int bandScanPeakCount();
int bandScanPeak(int i);            // point of the i-th peak, in frequency order
bool bandScanCurrent();             // the results belong to the band now tuned

#endif
#endif // BAND_SCAN_H
