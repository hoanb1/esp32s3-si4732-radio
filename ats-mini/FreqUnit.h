#ifndef FREQUNIT_H
#define FREQUNIT_H

#include <stddef.h>
#include <stdint.h>

//
// Frequency display unit (kHz or MHz), chosen per band.
// Only the display changes: tuning and stored frequencies stay as before.
//

// Per-band choice, two bits each, saved in NVS
#define FREQ_UNIT_AUTO 0  // FM and SW/ham: MHz, LW/MW: kHz
#define FREQ_UNIT_KHZ  1
#define FREQ_UNIT_MHZ  2

extern uint64_t freqUnits;

uint8_t freqUnitChoice(int band);                 // FREQ_UNIT_* of a band
bool freqUnitIsMhz(int band, uint32_t khz);       // Unit of a frequency on a band
bool freqUnitMhz();                               // Unit of the tuned frequency
const char *freqUnitName();                       // "kHz" or "MHz", tuned frequency
void freqUnitSet(int band, uint8_t choice);       // Set and save
void freqUnitToggle();                            // Flip the current band and save
void freqUnitFormat(char *out, size_t size, uint32_t hz, bool isFm, bool mhz);  // No unit text

#endif // FREQUNIT_H
