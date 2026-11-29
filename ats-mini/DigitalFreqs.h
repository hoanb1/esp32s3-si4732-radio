#ifndef DIGITAL_FREQS_H
#define DIGITAL_FREQS_H

#include <stdint.h>

// FT8/FT4 USB dial frequencies, one row per amateur band from 160M to 10M
// (same order as bands[FT8_FIRST_BAND..FT8_LAST_BAND])
struct DigitalFreq
{
  uint16_t ft8Khz;
  uint16_t ft4Khz;
  int16_t  ft4Bfo;  // Hz added to ft4Khz when tuning from the band menu
};

static constexpr DigitalFreq DIGITAL_FREQS[] =
{
  {  1840,  1840,   0 },
  {  3573,  3575,   0 },
  {  7074,  7047, 500 },
  { 10136, 10140,   0 },
  { 14074, 14080,   0 },
  { 18100, 18104,   0 },
  { 21074, 21140,   0 },
  { 24915, 24919,   0 },
  { 28074, 28180,   0 },
};

// Usual SSTV calling frequencies (USB) of a row, 0: none
static inline uint16_t sstvDialKhz(int row)
{
  return row == 2 ? 7171 : row == 4 ? 14230 : 0;
}

// True if khz is an FT8 or FT4 dial frequency
static inline bool isDigitalDial(uint16_t khz)
{
  for(const DigitalFreq &d : DIGITAL_FREQS)
    if(khz == d.ft8Khz || khz == d.ft4Khz) return(true);
  return(false);
}

#endif // DIGITAL_FREQS_H
