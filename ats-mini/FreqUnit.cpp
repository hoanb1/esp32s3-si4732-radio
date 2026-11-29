#include "Common.h"
#include "Menu.h"
#include "Storage.h"
#include "FreqUnit.h"

uint64_t freqUnits = 0;

uint8_t freqUnitChoice(int band)
{
  if(band<0 || band>=getTotalBands() || band>=32) return(FREQ_UNIT_AUTO);
  return((freqUnits >> (band * 2)) & 3);
}

bool freqUnitIsMhz(int band, uint32_t khz)
{
  uint8_t choice = freqUnitChoice(band);
  if(choice==FREQ_UNIT_KHZ) return(false);
  if(choice==FREQ_UNIT_MHZ) return(true);
  if(band<0 || band>=getTotalBands()) return(khz>=1800);
  if(bands[band].bandType==FM_BAND_TYPE) return(true);
  // MW3 reaches past 1800 kHz but is still medium wave
  return(khz>=1800 && strncmp(bands[band].bandName, "MW", 2));
}

bool freqUnitMhz()
{
  return(freqUnitIsMhz(bandIdx, currentMode==FM ? currentFrequency * 10UL : currentFrequency));
}

const char *freqUnitName()
{
  return(freqUnitMhz() ? "MHz" : "kHz");
}

void freqUnitSet(int band, uint8_t choice)
{
  if(band<0 || band>=getTotalBands() || band>=32 || choice>FREQ_UNIT_MHZ) return;
  freqUnits &= ~(3ULL << (band * 2));
  freqUnits |= (uint64_t)choice << (band * 2);
  prefsRequestSave(SAVE_SETTINGS);
}

void freqUnitToggle()
{
  freqUnitSet(bandIdx, freqUnitMhz() ? FREQ_UNIT_KHZ : FREQ_UNIT_MHZ);
}

void freqUnitFormat(char *out, size_t size, uint32_t hz, bool isFm, bool mhz)
{
  if(!mhz && hz>=1800000)  // Thousands set apart: 7 074
    snprintf(out, size, "%lu %03lu", (unsigned long)(hz / 1000000), (unsigned long)(hz % 1000000 / 1000));
  else if(!mhz)
    snprintf(out, size, "%lu", (unsigned long)(hz / 1000));
  else if(isFm)
    snprintf(out, size, "%lu.%02lu", (unsigned long)(hz / 1000000), (unsigned long)(hz % 1000000 / 10000));
  else
    snprintf(out, size, "%lu.%03lu", (unsigned long)(hz / 1000000), (unsigned long)(hz % 1000000 / 1000));
}
