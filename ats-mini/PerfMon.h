#ifndef PERFMON_H
#define PERFMON_H

// Run-time statistics, read through /api/perf: main loop timings, input-to-screen latency, CPU time
// per task and free memory. The counters cover the window since the last reset.

#include <stddef.h>
#include <stdint.h>

enum PerfSlot { PERF_LOOP, PERF_FT8, PERF_DRAW, PERF_PUSH, PERF_INPUT, PERF_BAND, PERF_SLOTS };

void perfAdd(PerfSlot slot, uint32_t us);
void perfInput();                // user input arrived (ISR safe)
void perfDrawn();                // the screen shows it
void perfReset();                // start a new window
size_t perfJson(char *buf, size_t len);

#endif
