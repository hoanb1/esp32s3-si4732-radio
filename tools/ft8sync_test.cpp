// Host test of the FT8/FT4 slot grid taken from the decodes (ats-mini/Ft8Sync.cpp) on a stub clock:
// phase scan, auto-DT, the network time path and the debug-only offset hook. Build and run (leave
// out -DDEBUG=1 to check that a release build ignores ?offset=):
//   g++ -O2 -std=c++17 -Wall -DDEBUG=1 -Itools/hoststub -Iats-mini tools/ft8sync_test.cpp -o /tmp/ft8sync_test

// Ft8Sync.cpp needs only a few declarations of these headers: keep the real ones out
#define COMMON_H
#define LAYOUT_FT8_H
#define FT8_TX_H
#include <Arduino.h>

static uint32_t fakeMillis = 1000;
static int32_t clockMs = 12 * 3600000;   // time of day, 12:00:00.000
static uint32_t syncCount = 0;
static bool txBusy = false;

uint32_t millis() { return fakeMillis; }
uint32_t ntpSyncCount() { return syncCount; }
bool ft8TxBusy() { return txBusy; }
uint32_t ft8GetTotalDecoded() { return 0; }
void ft8AddLog(const char *, ...) {}

#include "../ats-mini/Ft8Sync.cpp"

void ft8GetCurrentUTC(uint8_t *h, uint8_t *m, uint8_t *s, uint16_t *ms) {
  *h = clockMs / 3600000;
  *m = (clockMs / 60000) % 60;
  *s = (clockMs / 1000) % 60;
  if (ms) *ms = clockMs % 1000;
}

static int checks = 0, failed = 0;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("  FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void test(const char *name) { printf("%s\n", name); }

// A fresh start, 7 s into a slot
static void boot() {
  clockMs = 12 * 3600000 + 7000;
  syncCount = 0;
  ntpSeen = ntpSeenMs = 0;
  ntpDistrusted = false;
  injectPending = false;
  txBusy = false;
  pooled = 0;
  ft8SyncReset();
}

static void pass(uint32_t ms) { fakeMillis += ms; }

static void emptySlots(int n, bool ft4 = false) {
  while (n--) {
    pass(ft4 ? 7500 : 15000);
    ft8SyncSlotDone(ft4, ft8SyncGen(), 0, nullptr, 0);
  }
}

static void slot(std::initializer_list<float> dt, bool ft4 = false) {
  pass(ft4 ? 7500 : 15000);
  ft8SyncSlotDone(ft4, ft8SyncGen(), (int)dt.size(), dt.begin(), (int)dt.size());
}

static void ntpSync() { syncCount++; ft8SyncPoll(); }

static std::string text() { char b[16]; return ft8SyncText(b, sizeof(b)); }

int main() {
  test("phase scan: -3.75 s per 2 empty slots, wrapped to half a slot");
  boot();
  CHECK(ft8SyncState() == FT8_SYNC_SCAN);
  const int32_t scan[] = { -3750, -7500, 3750, 0, -3750 };
  for (int32_t want : scan) {
    int32_t before = phaseMs;
    uint8_t g = ft8SyncGen();
    emptySlots(1);
    CHECK(phaseMs == before && ft8SyncGen() == g);
    emptySlots(1);
    CHECK(phaseMs == want && ft8SyncGen() != g);
  }
  CHECK(text() == "Scan -3.8");
  uint8_t h, m, s;
  uint16_t ms;
  ft8GetSlotTime(&h, &m, &s, &ms);
  CHECK(h == 12 && m == 0 && s == 3 && ms == 250);

  test("phase scan in FT4: a quarter of 7.5 s");
  boot();
  emptySlots(2, true);
  CHECK(phaseMs == -1875);

  test("the slot clock wraps around midnight");
  boot();
  clockMs = 1000;
  emptySlots(2);
  ft8GetSlotTime(&h, &m, &s, &ms);
  CHECK(h == 23 && m == 59 && s == 57 && ms == 250);

  test("old grid and transmitting slots are ignored");
  boot();
  ft8SyncSlotDone(false, ft8SyncGen() - 1, 0, nullptr, 0);
  ft8SyncSlotDone(false, ft8SyncGen() - 1, 0, nullptr, 0);
  CHECK(phaseMs == 0 && empty == 0);
  txBusy = true;
  emptySlots(4);
  float late[] = { 1.0f, 1.0f };
  ft8SyncSlotDone(false, ft8SyncGen(), 2, late, 2);
  CHECK(phaseMs == 0 && !locked);

  test("auto-DT: median of a slot, half of it, towards 0");
  boot();
  slot({ 0.9f, -2.0f, 1.0f });          // median 0.9: our slots are early
  CHECK(locked && ft8SyncState() == FT8_SYNC_LOCK);
  CHECK(phaseMs == -450);
  CHECK(text() == "Sync +0.9");
  slot({ -0.4f, -0.8f });               // even count: mean of the middle two
  CHECK(phaseMs == -150);

  test("auto-DT: gathers over slots until two decodes");
  boot();
  uint8_t g = ft8SyncGen();
  slot({ -1.2f });
  CHECK(locked && phaseMs == 0 && ft8SyncGen() == g);
  emptySlots(3);
  slot({ -1.4f });
  CHECK(phaseMs == 650);

  test("auto-DT: DTs of an older grid are dropped");
  boot();
  slot({ 1.0f });
  setPhase(100, 15000);
  slot({ -1.0f });
  CHECK(phaseMs == 100);
  slot({ -1.0f });
  CHECK(phaseMs == 600);

  test("auto-DT: small medians are noise");
  boot();
  g = ft8SyncGen();
  slot({ 0.04f, 0.04f });
  CHECK(phaseMs == 0 && ft8SyncGen() == g);

  test("auto-DT: never moves the time across a slot boundary");
  boot();
  clockMs = 12 * 3600000 + 200;         // 200 ms into a slot: may go back 100 ms
  slot({ 1.0f, 1.0f });
  CHECK(phaseMs == -100);
  boot();
  clockMs = 12 * 3600000 + 14800;
  slot({ -1.0f, -1.0f });
  CHECK(phaseMs == 100);

  test("a lock holds for 8 empty slots, then scans again");
  boot();
  emptySlots(2);
  slot({ 0.0f, 0.0f });
  CHECK(locked && step == 0 && phaseMs == -3750);
  emptySlots(7);
  CHECK(locked && phaseMs == -3750);
  emptySlots(1);
  CHECK(!locked && phaseMs == -7500);
  emptySlots(2);
  CHECK(phaseMs == 3750);

  test("network time: trusted for 20 empty slots");
  boot();
  emptySlots(4);
  CHECK(phaseMs == -7500);
  ntpSync();                            // the first sync drops the correction
  CHECK(phaseMs == 0 && ft8SyncState() == FT8_SYNC_NTP);
  CHECK(text() == "NTP");
  emptySlots(19);
  CHECK(phaseMs == 0 && ft8SyncState() == FT8_SYNC_NTP);
  emptySlots(1);
  CHECK(phaseMs == -3750 && ft8SyncState() == FT8_SYNC_SCAN);
  emptySlots(2);                        // once scanning, the normal pace
  CHECK(phaseMs == -7500);

  test("network time: auto-DT still runs, a new sync resets it");
  boot();
  ntpSync();
  slot({ 0.4f, 0.4f });
  CHECK(phaseMs == -200 && ft8SyncState() == FT8_SYNC_NTP);
  CHECK(text() == "NTP +0.4");
  pass(3600000);
  ntpSync();
  CHECK(phaseMs == 0 && ft8SyncState() == FT8_SYNC_NTP);

  test("network time: trust expires after 2 h 5 min");
  boot();
  ntpSync();
  pass(NTP_TRUST_MS - 1);
  CHECK(ft8SyncState() == FT8_SYNC_NTP);
  pass(1);
  CHECK(ft8SyncState() == FT8_SYNC_SCAN);
  emptySlots(2);
  CHECK(phaseMs == -3750);

  test("/api/ft8sync?offset=");
  boot();
  ntpSync();
  AsyncWebServer server;
  ft8SyncRegisterWeb(server);
  AsyncWebServerRequest request;
  request.params["offset"].v.s = "6000";
  server.handler(&request);
  ft8SyncPoll();
  CHECK(request.body.find("\"state\":") != std::string::npos);
#if defined(DEBUG) && DEBUG > 0
  CHECK(phaseMs == 6000 && ft8SyncState() == FT8_SYNC_SCAN);
  emptySlots(2);                        // network time is not trusted any more
  CHECK(phaseMs == 2250);
  ntpSync();
  CHECK(phaseMs == 0 && ft8SyncState() == FT8_SYNC_NTP);
#else
  CHECK(phaseMs == 0 && ft8SyncState() == FT8_SYNC_NTP);
#endif

  printf("%d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
