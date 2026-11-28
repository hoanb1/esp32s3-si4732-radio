#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include "PerfMon.h"

#define PERF_MAX_TASKS 32

static volatile uint32_t count[PERF_SLOTS], total[PERF_SLOTS], peak[PERF_SLOTS];
static volatile uint32_t inputAt = 0;
static uint32_t windowStart = 0;

// Run time of every task at the start of the window
static struct { UBaseType_t id; uint32_t runtime; } base[PERF_MAX_TASKS];
static int baseCount = 0;

void perfAdd(PerfSlot slot, uint32_t us)
{
  count[slot] = count[slot] + 1;
  total[slot] = total[slot] + us;
  if(us > peak[slot]) peak[slot] = us;
}

void IRAM_ATTR perfInput()
{
  if(!inputAt) inputAt = (uint32_t)esp_timer_get_time() | 1;
}

void perfDrawn()
{
  uint32_t at = inputAt;
  if(!at) return;
  inputAt = 0;
  perfAdd(PERF_INPUT, (uint32_t)esp_timer_get_time() - at);
}

static int taskStates(TaskStatus_t **list)
{
  *list = (TaskStatus_t *)malloc(PERF_MAX_TASKS * sizeof(TaskStatus_t));
  return *list ? uxTaskGetSystemState(*list, PERF_MAX_TASKS, NULL) : 0;
}

void perfReset()
{
  TaskStatus_t *list;
  int n = taskStates(&list);
  for(int i = 0 ; i < n ; i++)
    base[i] = { list[i].xTaskNumber, (uint32_t)list[i].ulRunTimeCounter };
  baseCount = n;
  free(list);

  for(int i = 0 ; i < PERF_SLOTS ; i++) count[i] = total[i] = peak[i] = 0;
  inputAt = 0;
  windowStart = (uint32_t)esp_timer_get_time();
}

size_t perfJson(char *buf, size_t len)
{
  static const char *names[PERF_SLOTS] = { "loop", "ft8", "draw", "push", "input" };
  uint32_t window = (uint32_t)esp_timer_get_time() - windowStart;
  size_t n = snprintf(buf, len, "{\"window_ms\":%lu", (unsigned long)(window / 1000));

  for(int i = 0 ; i < PERF_SLOTS && n < len ; i++)
    n += snprintf(buf + n, len - n, ",\"%s\":{\"n\":%lu,\"avg_us\":%lu,\"max_us\":%lu}", names[i],
                  (unsigned long)count[i], (unsigned long)(count[i] ? total[i] / count[i] : 0),
                  (unsigned long)peak[i]);

  if(n < len)
    n += snprintf(buf + n, len - n,
                  ",\"heap\":{\"free\":%u,\"min\":%u,\"largest\":%u},\"psram\":{\"free\":%u,\"min\":%u},\"tasks\":[",
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM));

  // CPU time in tenths of a percent of one core; interrupts count for the task they interrupt
  TaskStatus_t *list;
  int tasks = taskStates(&list);
  for(int i = 0 ; i < tasks && n < len ; i++)
  {
    uint32_t before = 0;
    for(int j = 0 ; j < baseCount ; j++)
      if(base[j].id == list[i].xTaskNumber) { before = base[j].runtime; break; }
    uint32_t used = (uint32_t)list[i].ulRunTimeCounter - before;
    int core = list[i].xCoreID == tskNO_AFFINITY ? -1 : (int)list[i].xCoreID;
    n += snprintf(buf + n, len - n, "%s[\"%s\",%d,%u,%lu,%u]", i ? "," : "", list[i].pcTaskName, core,
                  (unsigned)list[i].uxCurrentPriority,
                  (unsigned long)(window ? (uint64_t)used * 1000 / window : 0),
                  (unsigned)list[i].usStackHighWaterMark);
  }
  free(list);

  if(n < len) n += snprintf(buf + n, len - n, "]}");
  return n < len ? n : len - 1;
}
