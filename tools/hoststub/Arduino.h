// The little of Arduino.h the host tests need
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <algorithm>

using std::abs;
using std::min;
using std::max;
#define constrain(x, lo, hi) ((x) < (lo) ? (lo) : (x) > (hi) ? (hi) : (x))

uint32_t millis();   // the test supplies it

struct String {
  std::string s;
  long toInt() const { return atol(s.c_str()); }
};
