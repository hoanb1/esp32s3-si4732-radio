#include "Ft8Sync.h"
#include "Common.h"
#include "Layout-FT8.h"
#include "Ft8Tx.h"
#include <ESPAsyncWebServer.h>
#include <algorithm>

#define SCAN_EMPTY       2    // empty slots before the next scan step
#define LOCK_EMPTY       8    // the same after a lock: a short fade must not lose it
#define NTP_EMPTY        20   // the same on network time, before leaving it
#define NTP_TRUST_MS     (2 * 3600000UL + 300000UL)   // SNTP asks every hour
#define DT_IGNORE        0.05f   // DT comes in 0.1 s units: smaller medians are noise
#define DT_GAIN          0.5f
#define DT_MIN_DECODES   2    // from one slot, or gathered over several on a quiet band
#define DT_MAX           32
#define BOUNDARY_MARGIN  100  // ms: a DT correction never moves the time across a slot boundary

void ft8GetCurrentUTC(uint8_t *h, uint8_t *m, uint8_t *s, uint16_t *msOut);   // Layout-FT8.cpp

static volatile int32_t phaseMs = 0;     // added to the clock; read by the capture and TX tasks
static volatile uint8_t gen = 0;
static bool locked = false;
static uint8_t step = 0;                 // quarter slots rotated since the last lock or clock sync
static uint8_t empty = 0;
static bool haveDt = false;
static float lastDt = 0.0f;
static int lastDecodes = 0;
static float pool[DT_MAX];               // DTs waiting for a correction, all on grid generation poolGen
static int pooled = 0;
static uint8_t poolGen = 0;
static uint32_t ntpSeen = 0, ntpSeenMs = 0;
static bool ntpDistrusted = false;       // test offset injected: behave as without network time
static uint32_t searchStartMs = 0, lockTookMs = 0;
static volatile bool injectPending = false;
static volatile int32_t injectMs = 0;

static bool ntpTrusted() {
  return !ntpDistrusted && ntpSeen && millis() - ntpSeenMs < NTP_TRUST_MS;
}

void ft8GetSlotTime(uint8_t *h, uint8_t *m, uint8_t *s, uint16_t *ms) {
  uint8_t ch = 0, cm = 0, cs = 0;
  uint16_t cms = 0;
  ft8GetCurrentUTC(&ch, &cm, &cs, &cms);
  int32_t t = ((int32_t)ch * 3600 + cm * 60 + cs) * 1000 + cms + phaseMs;
  t = (t + 86400000) % 86400000;
  *h = t / 3600000;
  *m = (t / 60000) % 60;
  *s = (t / 1000) % 60;
  if (ms) *ms = t % 1000;
}

static float median(const float *dt, int n) {
  float v[DT_MAX];
  memcpy(v, dt, n * sizeof(float));
  std::sort(v, v + n);
  return (n & 1) ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0f;
}

// Set the correction, kept within half a slot either way
static void setPhase(int32_t p, int32_t slotLen) {
  p %= slotLen;
  if (p >= slotLen / 2) p -= slotLen;
  if (p < -slotLen / 2) p += slotLen;
  phaseMs = p;
  gen = gen + 1;
}

static void restart() {
  locked = false;
  haveDt = false;
  step = 0;
  empty = 0;
  searchStartMs = millis();
  lockTookMs = 0;
}

void ft8SyncReset() {
  restart();
  setPhase(0, 15000);
}

uint8_t ft8SyncGen() { return gen; }

void ft8SyncPoll() {
  uint32_t count = ntpSyncCount();
  if (count != ntpSeen) {   // the clock now is network time
    bool first = !ntpTrusted();
    ntpSeen = count;
    ntpSeenMs = millis();
    ntpDistrusted = false;
    if (first || phaseMs) ft8SyncReset();
  }
  if (injectPending) {
    injectPending = false;
    ntpDistrusted = true;
    restart();
    setPhase(injectMs, 15000);
    ft8AddLog("[SYNC] test offset %+ld ms", (long)phaseMs);
  }
}

void ft8SyncSlotDone(bool ft4, uint8_t slotGen, int decodes, const float *dt, int dtCount) {
  // A slot captured on an older grid says nothing about this one; while transmitting, hold the grid
  if (slotGen != gen || ft8TxBusy()) return;
  const int32_t slotLen = ft4 ? 7500 : 15000;
  lastDecodes = decodes;

  if (decodes <= 0) {
    int limit = (ntpTrusted() && step == 0) ? NTP_EMPTY : locked ? LOCK_EMPTY : SCAN_EMPTY;
    if (++empty < limit) return;
    if (locked) searchStartMs = millis();
    locked = false;
    haveDt = false;
    empty = 0;
    step = (step + 1) % 4;
    // Later slot starts: at the end of a slot this keeps the slot number, so no slot is lost
    setPhase(phaseMs - slotLen / 4, slotLen);
    ft8AddLog("[SYNC] no decodes: scan, offset %+ld ms", (long)phaseMs);
    return;
  }

  if (!locked) {
    lockTookMs = millis() - searchStartMs;
    ft8AddLog("[SYNC] locked after %lu s, offset %+ld ms", (unsigned long)(lockTookMs / 1000), (long)phaseMs);
  }
  locked = true;
  step = 0;
  empty = 0;
  if (dtCount <= 0) return;

  dtCount = min(dtCount, DT_MAX);
  lastDt = median(dt, dtCount);
  haveDt = true;
  if (poolGen != gen) pooled = 0;
  poolGen = gen;
  for (int i = 0; i < dtCount && pooled < DT_MAX; i++) pool[pooled++] = dt[i];
  if (pooled < DT_MIN_DECODES) return;
  const int n = pooled;
  const float mid = median(pool, n);
  pooled = 0;
  if (fabsf(mid) < DT_IGNORE) return;

  // Late signals (DT > 0) mean our slots start early: move them later (less correction)
  int32_t d = -(int32_t)lroundf(mid * DT_GAIN * 1000.0f);
  uint8_t h, m, s;
  uint16_t ms;
  ft8GetSlotTime(&h, &m, &s, &ms);
  int32_t into = (s % 15) * 1000 + ms;
  d = constrain(d, min((int32_t)0, BOUNDARY_MARGIN - into), max((int32_t)0, 15000 - BOUNDARY_MARGIN - into));
  if (!d) return;
  setPhase(phaseMs + d, slotLen);
  ft8AddLog("[SYNC] DT %+.2f s (%d): offset %+ld ms", mid, n, (long)phaseMs);
}

Ft8SyncState ft8SyncState() {
  if (ntpTrusted() && step == 0 && abs((int)phaseMs) < 1000) return FT8_SYNC_NTP;
  return locked ? FT8_SYNC_LOCK : FT8_SYNC_SCAN;
}

const char *ft8SyncText(char *buf, size_t len) {
  Ft8SyncState state = ft8SyncState();
  const char *word = state == FT8_SYNC_NTP ? "NTP" : state == FT8_SYNC_LOCK ? "Sync" : "Scan";
  if (state == FT8_SYNC_SCAN) snprintf(buf, len, "%s %+.1f", word, phaseMs / 1000.0f);   // offset being tried
  else if (haveDt) snprintf(buf, len, "%s %+.1f", word, lastDt);                          // median DT
  else snprintf(buf, len, "%s", word);
  return buf;
}

void ft8SyncRegisterWeb(AsyncWebServer &server) {
  // GET /api/ft8sync: state. In debug builds only (make DEBUG_LEVEL=1), ?offset=<ms> starts from a
  // wrong grid, ignoring network time
  server.on("/api/ft8sync", HTTP_GET, [] (AsyncWebServerRequest *request) {
#if defined(DEBUG) && DEBUG > 0
    if (request->hasParam("offset")) {
      injectMs = request->getParam("offset")->value().toInt();
      injectPending = true;
    }
#endif
    char text[16], json[220];
    snprintf(json, sizeof(json),
             "{\"state\":\"%s\",\"offset_ms\":%ld,\"dt\":%.2f,\"decodes\":%d,\"empty\":%u,\"step\":%u,"
             "\"locked\":%s,\"lock_s\":%lu,\"search_s\":%lu,\"ntp\":%s,\"total\":%lu}",
             ft8SyncText(text, sizeof(text)), (long)phaseMs, haveDt ? lastDt : 0.0f, lastDecodes, empty, step,
             locked ? "true" : "false", (unsigned long)(lockTookMs / 1000),
             (unsigned long)((millis() - searchStartMs) / 1000), ntpTrusted() ? "true" : "false",
             (unsigned long)ft8GetTotalDecoded());
    request->send(200, "application/json", json);
  });
}
