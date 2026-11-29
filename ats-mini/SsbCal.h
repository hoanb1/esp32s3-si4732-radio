#ifndef SSBCAL_H
#define SSBCAL_H

// Pure SSB calibration arithmetic, no Arduino dependencies

// BFO shift in Hz on top of which the radio is tuned: user BFO + sideband offset - the part of
// the crystal correction that is not already in the tune frequency. The chip gets the negative.
static inline int ssbBfoHz(int bfo, int offsetHz, int ppmHz, int tuneShiftKhz)
{
  return bfo + offsetHz - (ppmHz - tuneShiftKhz * 1000);
}

// Running average of the non-zero values, rounded to the nearest Hz
struct SsbCalAverage
{
  long sum = 0;
  int count = 0;
  void add(int v) { if(v) { sum += v; count++; } }
  int value() const
  {
    if(!count) return 0;
    return (int)((sum + (sum < 0 ? -count : count) / 2) / count);
  }
};

#endif // SSBCAL_H
