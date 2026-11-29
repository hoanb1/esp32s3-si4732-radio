#ifndef AUTOCAL_H
#define AUTOCAL_H

// Auto Cal: measures a reference carrier in USB and proposes a new Calibration > PPM value, which is only
// stored when the user confirms. All calls except autoCalStatusJson() belong to the main loop.

#include <stddef.h>
#include <stdint.h>

enum AutoCalState { AUTOCAL_IDLE, AUTOCAL_RUNNING, AUTOCAL_DONE, AUTOCAL_FAILED };

struct AutoCalInfo
{
  AutoCalState state;
  uint16_t refKhz;
  int progress;              // percent
  const char *error;         // AUTOCAL_FAILED
  float freqHz, stdHz, snrDb;
  int16_t oldPpm10, newPpm10;
  bool good;                 // quality of an AUTOCAL_DONE result
};

// refKhz 0 = the AM/SSB station tuned now. lcd = cancel when the LCD menu is left.
void autoCalStart(uint16_t refKhz, bool lcd = false);
void autoCalSave();
void autoCalCancel();
bool autoCalActive();        // measuring: the radio is borrowed
bool autoCalTick();          // true = redraw
void autoCalFeed(const float *samples, int n, uint32_t block);   // one 6 kHz ADC block
AutoCalInfo autoCalInfo();
void autoCalStatusJson(char *buf, size_t len);

// LCD menu
#define AUTOCAL_CHOICES 4
const char *autoCalChoiceName(int idx);
int  autoCalChoice();
bool autoCalSaveSelected();
void autoCalMenuOpen();
void autoCalMenuRotate(int dir);
void autoCalMenuClick();
int  autoCalMenuCursor();    // V3S: -1 Back, 0 a reference, 1 Exit

#endif
