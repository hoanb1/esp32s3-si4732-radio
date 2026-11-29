#ifndef BAND_SCAN_H
#define BAND_SCAN_H

#include "Common.h"

#if defined(BOARD_V3S)

// Band scan: sweeps a band once, keeps RSSI/SNR per step and the strongest
// stations, then goes back to the frequency it started from.

#define BANDSCAN_POINTS 450
#define BANDSCAN_PEAKS    8

struct BandScanInfo
{
  uint16_t from, step;    // chip units: FM 10 kHz, AM/SSB 1 kHz
  uint16_t count, done;   // points of the range, points measured
  uint8_t  band, mode;    // what was scanned
  bool     cancelled;
  uint32_t ms;            // duration of the sweep
  uint32_t rev;           // changes when a sweep starts or ends, 0: never scanned
};

const char *bandScanBlocked();      // why a sweep may not run now, nullptr if it may
// Ask for a sweep of from..to (chip units, 0: the whole band); loop() runs it
bool bandScanRequest(uint16_t from, uint16_t to, bool fromWeb);
void bandScanStop();
bool bandScanTick();                // call from loop(): true if a sweep ran
bool bandScanRunning();
const BandScanInfo &bandScanInfo();
uint16_t bandScanFreq(int point);
uint8_t bandScanRssi(int point);
uint8_t bandScanSnr(int point);
int bandScanPeakCount();
int bandScanPeak(int i);            // point of the i-th station, in frequency order
bool bandScanCurrent();             // the results belong to the band now tuned

#endif
#endif // BAND_SCAN_H
