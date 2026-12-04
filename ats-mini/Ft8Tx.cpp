#include "Ft8Tx.h"
#include "Ft8Sync.h"
#include "Si5351Ctl.h"
#include "Common.h"
#include "Utils.h"
#include "Layout-FT8.h"
#include "Menu.h"
#include "Storage.h"
#include "Wspr.h"

#include <Preferences.h>
#include <ESPAsyncWebServer.h>

#include <math.h>
#include <stdarg.h>
#include <sys/time.h>
#include <WiFi.h>
#include <esp_timer.h>
#include <esp_random.h>
#include <esp_wifi.h>
#include <esp_rom_gpio.h>
#include <driver/gpio.h>
#if HAS_APLL_TX
#include <soc/rtc.h>
#include <soc/i2s_struct.h>
#include <soc/io_mux_reg.h>
#include <soc/gpio_sig_map.h>
#include <soc/regi2c_apll.h>
#include <esp_private/regi2c_ctrl.h>
#include <esp_private/periph_ctrl.h>
#endif
#include <ft8_lib.h>

void ft8GetCurrentUTC(uint8_t *h, uint8_t *m, uint8_t *s, uint16_t *msOut);   // Layout-FT8.cpp

static portMUX_TYPE txWebMux = portMUX_INITIALIZER_UNLOCKED;
// WSPR spots decoded off-radio (tools/wspr_rx.py posts them): newest kept for the web card
#define WSPR_RX_MAX 10
static char wsprRx[WSPR_RX_MAX][60];
static uint8_t wsprRxHead = 0, wsprRxCount = 0;
static void wsprRxAdd(const String &line) {
  char b[60];
  size_t n = 0;
  for (size_t i = 0; i < line.length() && n < sizeof(b) - 1; i++) {
    char c = line[i];
    if (isalnum((unsigned char)c) || c == ' ' || c == '/' || c == '.' || c == ':' || c == '+' || c == '-' || c == '<' || c == '>') b[n++] = c;
  }
  b[n] = 0;
  if (!n) return;
  portENTER_CRITICAL(&txWebMux);
  strlcpy(wsprRx[wsprRxHead], b, sizeof(wsprRx[0]));
  wsprRxHead = (wsprRxHead + 1) % WSPR_RX_MAX;
  if (wsprRxCount < WSPR_RX_MAX) wsprRxCount++;
  portEXIT_CRITICAL(&txWebMux);
}

static void wsprRxJson(String &out) {
  if (wsprRxCount) {
    out += ",\"wspr_rx\":[";
    for (uint8_t i = 0; i < wsprRxCount; i++) {
      uint8_t k = (wsprRxHead + WSPR_RX_MAX - 1 - i) % WSPR_RX_MAX;   // newest first
      out += i ? ",\"" : "\"";
      out += wsprRx[k];
      out += "\"";
    }
    out += "]";
  }
}

// Callsign: 3..10 of A-Z 0-9 /, with a digit; grid: AA00..RR99
static bool validCall(const char *c) {
  size_t n = strlen(c);
  bool digit = false;
  if (n < 3 || n > 10) return false;
  for (size_t i = 0; i < n; i++) {
    if (isdigit((unsigned char)c[i])) digit = true;
    else if (!isupper((unsigned char)c[i]) && c[i] != '/') return false;
  }
  return digit;
}
static bool validGrid(const char *g) {
  return strlen(g) == 4 && g[0] >= 'A' && g[0] <= 'R' && g[1] >= 'A' && g[1] <= 'R' &&
         isdigit((unsigned char)g[2]) && isdigit((unsigned char)g[3]);
}

#if HAS_TX

#define TX_XTAL_HZ   40000000.0
#define TX_VCO_MAX   500e6
#define TX_TONE_HZ   6.25
#define TX_MAX_TONE_ERR 1.5    // Hz at tone 7; decodes were fine at -1.03 (GPIO16 BCK)

// Station and TX settings, saved in NVS ("ft8tx"); set by serial K commands or /api/ft8tx
static char myCall[12] = "";
static char myGrid[5] = "";
static uint8_t txDrv = 0;             // Si5351 CLK2 drive 0..3 = 2/4/6/8 mA
static uint8_t txSrc = 0;             // 0 = Si5351 CLK2 (needs the Si5351 active), 1 = ESP32 APLL on GPIO (txPin)
static int8_t txPin = 0;              // 0 = I2S0 MCLK on GPIO0 (CLK_OUT1), else I2S0 BCK on this GPIO
static uint16_t txAudioHz = 1500;     // tone 0 above the USB dial, as in WSJT-X
static bool txOffsetOn = true;        // "TX offset": new random audio tone for every transmission
static uint16_t txRangeLo = 300, txRangeHi = 2700;   // range of the random FT8 tone 0 (whole signal stays in 200..2900)
static double txPickHz = 0;           // tone 0 chosen for the transmission in hand; 0 = none, use txAudioHz
static int32_t txPpm10 = 0;           // ESP32 crystal error, 0.1 ppm (positive = crystal fast)
// Debug only (not saved)
static double txFreqHz = 0;           // RF frequency of tone 0; 0 = follow the dial (dial + txAudioHz)
static double txVcoMin = 350e6;       // APLL VCO lower limit tried by the search
static bool txLatchSdm = false;       // pulse SDM_STOP after each tone write (as the IDF does)
static bool txWifiOff = false;        // stop WiFi while an FT8 message is sent
static double planForHz = 0;          // RF frequency the current plan was made for
static bool txEnabled = false;        // "Enable TX" (as in WSJT-X): off after every boot, nothing is sent while off
static uint32_t planUs = 0;           // time the last divider search took

// APLL / I2S setup chosen by txPlan()
struct TxPlan {
  uint32_t odiv, mdiv, bdiv;   // APLL output divider, I2S MCLK divider, BCK divider (1 = MCLK pin)
  uint32_t sdm;                // 4 + sdm2 + sdm1/256 + sdm0/65536, scaled by 65536
  uint32_t stepsPerTone;
  double stepHz, baseHz, vcoHz;
};
static TxPlan plan;
static bool planOk = false;

static volatile bool txOn = false;          // RF output running
static volatile bool txAbort = false;
static TaskHandle_t txTask = NULL;
static uint8_t txTones[FT8_NN];
static char txText[40];

bool ft8TxBusy() { return txOn || txTask != NULL; }

// 15 s slot number of the day for the current time, and ms into it
static uint32_t txSlotNow(uint32_t *intoMs) {
  uint8_t h, m, s;
  uint16_t ms;
  ft8GetSlotTime(&h, &m, &s, &ms);
  uint32_t daySec = (uint32_t)h * 3600UL + (uint32_t)m * 60UL + s;
  if (intoMs) *intoMs = (daySec % 15) * 1000UL + ms;
  return daySec / 15;
}
static uint32_t txSlotNo = UINT32_MAX;   // slot of the last queued message
static void txEvent(const char *fmt, ...);   // web page event log, below

// PA safety: the Si5351 gives +4..+10 dBm, the PA modules take 0 dBm max and have no protection.
static bool txPaConfirmed = false;    // owner confirmed "PA has attenuator + LPF + load" since boot (never saved)
static uint8_t txAttDb = 0;           // attenuator between CLK2 and the PA, dB (saved); only used for the warning
#define TX_LIMIT_DEFAULT_MS 30000     // continuous carrier / tone test limit

static int txDrvDbm() { static const int8_t d[4] = {4, 6, 8, 10}; return d[txDrv & 3]; }   // approx. CLK2 into 50 ohm
static int txPaInDbm() { return txDrvDbm() - (int)txAttDb; }

static bool txAllowed() {
  if (!HAS_TX) {
    Serial.println("[TX] No transmitter on this board");
    return false;
  }
  if (!txEnabled) {
    Serial.println("[TX] Transmit is disabled (Ke1 or the Enable TX box on the web page)");
    return false;
  }
  if (!txPaConfirmed) {
    Serial.println("[TX] PA not confirmed this boot: it must have attenuator + LPF + load; then send KY1");
    return false;
  }
  return true;
}

static double xtalHz() { return TX_XTAL_HZ * (1.0 + txPpm10 * 1e-7); }

// Find dividers that put one APLL step (or a whole number of steps) closest to 6.25 Hz at txFreqHz
static double txWantHz() {
  if (txFreqHz > 0) return txFreqHz;
  return currentFrequency * 1000.0 + (txOffsetOn && txPickHz > 0 ? txPickHz : txAudioHz);
}

// Random tone 0 in [lo, hi] on the 6.25 Hz grid, never within 100 Hz of the previous pick and, when possible,
// at least minSep Hz from every signal in avoid[] (decoded stations). rnd() returns a 32-bit random number.
static double pickToneHz(uint16_t lo, uint16_t hi, double prev, double minSep, const uint16_t *avoid, int nAvoid, uint32_t (*rnd)()) {
  uint32_t steps = (uint32_t)((hi - lo) / TX_TONE_HZ) + 1;
  double best = lo, bestScore = -1;
  for (int tries = 0; tries < 40; tries++) {
    double f = lo + (rnd() % steps) * TX_TONE_HZ;
    if (prev > 0 && fabs(f - prev) < 100.0) continue;
    double sep = 1e9;
    for (int i = 0; i < nAvoid; i++) sep = fmin(sep, fabs(f - avoid[i]));
    if (sep >= minSep) return f;
    if (sep > bestScore) { bestScore = sep; best = f; }   // nothing clear: keep the emptiest spot
  }
  return best;
}

// New FT8 tone 0 before a transmission (no-op when TX offset is off)
static void txPickOffset() {
  if (!txOffsetOn) { txPickHz = 0; return; }
  uint16_t seen[FT8_MAX_TRAFFIC];
  int n = ft8RecentFreqs(seen, FT8_MAX_TRAFFIC);
  txPickHz = pickToneHz(txRangeLo, txRangeHi, txPickHz, 60.0, seen, n, esp_random);
  Serial.printf("[TX] offset: audio tone %.2f Hz (%d decoded signals avoided)\r\n", txPickHz, n);
  txEvent("TX offset %.1f Hz", txPickHz);
}

// With the Si5351 on the bus (it is the SI4732 reference) CLK2 makes the tones: any frequency, exact 6.25 Hz steps
static bool txSi() { return txSrc == 0 && extRefActive(); }

// T/R relay module (S = signal, active high): COM = antenna, NO = PA (transmit), NC = SI4732 (receive, relay off)
#define TX_RELAY_SETTLE_MS 15
static void txRelay(bool tx) {
  if (TX_RELAY_PIN < 0) return;
  static bool init = false;
  if (!init) { digitalWrite(TX_RELAY_PIN, LOW); pinMode(TX_RELAY_PIN, OUTPUT); init = true; }
  digitalWrite(TX_RELAY_PIN, tx ? HIGH : LOW);
}

// PA enable (GPIO12 on classic): low at boot and whenever not transmitting
static void txPa(bool on) {
  if (TX_PA_EN_PIN < 0) return;
  digitalWrite(TX_PA_EN_PIN, on ? HIGH : LOW);
  pinMode(TX_PA_EN_PIN, OUTPUT);
}

// Everything that can radiate off: CLK2, APLL GPIO output, then PA, then relay. Safe to call at any time.
static void txForceOff() {
  si5351Enable(SI5351_TX_CLK, false);
#if HAS_APLL_TX
  if (!txSi()) {   // APLL source: GPIO output and APLL off
    gpio_set_direction(GPIO_NUM_0, GPIO_MODE_INPUT);
    if (txPin > 0) {
      esp_rom_gpio_connect_out_signal(txPin, SIG_GPIO_OUT_IDX, false, false);
      gpio_set_direction((gpio_num_t)txPin, GPIO_MODE_INPUT);
    }
    rtc_clk_apll_enable(false);
  }
#endif
  txPa(false);
  if (TX_RELAY_PIN >= 0) { digitalWrite(TX_RELAY_PIN, LOW); pinMode(TX_RELAY_PIN, OUTPUT); }
}

// Earliest boot: PA and relay low before anything else
void ft8TxSafeBoot() {
  if (TX_PA_EN_PIN >= 0) { digitalWrite(TX_PA_EN_PIN, LOW); pinMode(TX_PA_EN_PIN, OUTPUT); }
  if (TX_RELAY_PIN >= 0) { digitalWrite(TX_RELAY_PIN, LOW); pinMode(TX_RELAY_PIN, OUTPUT); }
}
// After the Si5351 init: CLK2 explicitly disabled
void ft8TxSafeBootRf() { if (HAS_TX) si5351Enable(SI5351_TX_CLK, false); }

static bool txPlan() {
  if (!HAS_TX) return false;
  if (txSi()) {
    plan = {};
    plan.baseHz = txWantHz();
    plan.stepHz = TX_TONE_HZ;
    plan.stepsPerTone = 1;
    return plan.baseHz >= 4000.0 && plan.baseHz <= 100e6;
  }
  if (txSrc == 0) return false;   // Si5351 chosen but not active
  const double xt = xtalHz();
  const double wantHz = txWantHz();
  double bestErr = 1e9;
  TxPlan best = {};
  const uint32_t bMin = txPin == 0 ? 1 : 2, bMax = txPin == 0 ? 1 : 63;
  for (uint32_t odiv = 0; odiv <= 31; odiv++) {
    for (uint32_t mdiv = 2; mdiv <= 255; mdiv++) {
      double base = wantHz * 2.0 * (odiv + 2) * mdiv;   // VCO for bdiv = 1
      if (base * bMin > TX_VCO_MAX) break;
      uint32_t bStart = (uint32_t)ceil(txVcoMin / base);
      if (bStart < bMin) bStart = bMin;
      for (uint32_t bdiv = bStart; bdiv <= bMax; bdiv++) {
        double d = 2.0 * (odiv + 2) * mdiv * bdiv;
        double vco = wantHz * d;
        if (vco > TX_VCO_MAX) break;
        double step = xt / 65536.0 / d;
        uint32_t m = (uint32_t)lround(TX_TONE_HZ / step);
        if (m < 1 || m > 30) continue;
        double err = fabs(m * step - TX_TONE_HZ) * 7.0;   // error at tone 7
        // Prefer exact spacing, then the VCO nearest the middle of its range
        err += fabs(vco - 425e6) * 1e-12;
        if (err < bestErr) {
          bestErr = err;
          best = { odiv, mdiv, bdiv, 0, m, step, 0, vco };
        }
      }
    }
  }
  if (bestErr > TX_MAX_TONE_ERR) return false;   // tones too far from 6.25 Hz to decode
  double d = 2.0 * (best.odiv + 2) * best.mdiv * best.bdiv;
  uint32_t sdm = (uint32_t)lround(best.vcoHz / xt * 65536.0);
  // Keep all 8 tones inside the low SDM byte so each tone is one register write
  uint32_t lo = sdm & 0xFF, top = 255 - 7 * best.stepsPerTone;
  if (lo > top) sdm -= lo - top;
  best.sdm = sdm;
  best.vcoHz = sdm * xt / 65536.0;
  best.baseHz = best.vcoHz / d;
  plan = best;
  return (sdm >> 16) >= 4 && (sdm >> 16) <= 4 + 63;
}

static void txPrintPlan() {
  if (txSi()) {
    Serial.printf("[TX] Si5351 CLK%d: tone 0 = %.2f Hz, step %.2f Hz\r\n", SI5351_TX_CLK, plan.baseHz, plan.stepHz);
    return;
  }
  double spacing = plan.stepHz * plan.stepsPerTone;
  Serial.printf("[TX] %s: base %.2f Hz (asked %.0f), VCO %.3f MHz, odiv=%lu mclk/%lu bck/%lu, step %.4f Hz x%lu = %.4f Hz/tone (tone 7 off by %+.2f Hz), sdm=%lu.%lu.%lu, ppm %+.1f\r\n",
                txPin == 0 ? "GPIO0 MCLK" : "BCK pin", plan.baseHz, txWantHz(), plan.vcoHz / 1e6,
                (unsigned long)plan.odiv, (unsigned long)plan.mdiv, (unsigned long)plan.bdiv, plan.stepHz,
                (unsigned long)plan.stepsPerTone, spacing, (spacing - TX_TONE_HZ) * 7.0,
                (unsigned long)((plan.sdm >> 16) - 4), (unsigned long)((plan.sdm >> 8) & 0xFF),
                (unsigned long)(plan.sdm & 0xFF), txPpm10 / 10.0);
  if (txPin > 0) Serial.printf("[TX] Output: I2S0 BCK on GPIO%d\r\n", txPin);
  Serial.printf("[TX] Divider search took %lu ms\r\n", (unsigned long)(planUs / 1000));
}

static inline void txSetTone(uint8_t tone) {
  if (txSi()) {
    si5351SetCentiHz(SI5351_TX_CLK, (uint64_t)llround((plan.baseHz + tone * TX_TONE_HZ) * 100.0));
    return;
  }
#if HAS_APLL_TX
  REGI2C_WRITE_MASK(I2C_APLL, I2C_APLL_DSDM0, (plan.sdm & 0xFF) + tone * plan.stepsPerTone);
  if (txLatchSdm) {
    REGI2C_WRITE_MASK(I2C_APLL, I2C_APLL_SDM_STOP, 1);
    REGI2C_WRITE_MASK(I2C_APLL, I2C_APLL_SDM_STOP, 0);
  }
#endif
}

// Receive is off while transmitting: the SI4732 is held in reset for the whole TX
// and brought back by txRadioOn() from ft8TxPoll() (loop context), never from the TX task
static bool radioDown = false;

static void txRadioOff() {
  if (txSi()) return;   // Si5351 CLK2 makes the tones: the SI4732 keeps receiving (and hears the TX)
  if (radioDown) return;
  digitalWrite(RESET_PIN, LOW);
  radioDown = true;
}

static void txRadioOn() {
  Serial.println("[RX] restart: reset high");
  digitalWrite(RESET_PIN, HIGH);
  Serial.println("[RX] restart: rx.setup");
  rx.setup(RESET_PIN, 0, MW_BAND_TYPE, audioDigitalOn() ? 0b00001011 : SI473X_ANALOG_AUDIO, extRefActive() ? XOSCEN_RCLK : XOSCEN_CRYSTAL, 0);
  delay(250);
  Serial.println("[RX] restart: unloadSSB/ssbPpmLoad");
  unloadSSB();
  ssbPpmLoad();
  Serial.println("[RX] restart: selectBand");
  selectBand(bandIdx, false);
  Serial.println("[RX] restart: ft8ApplyAudio");
  ft8ApplyAudio();
  radioDown = false;
  Serial.println("[TX] SI4732 restarted after TX");
}

// TX time limit: independent esp_timer, forces everything off even if the TX task or loop hangs
#define TX_PA_SETTLE_MS 20
static void txStop();
static esp_timer_handle_t txWdt = NULL;
static void txWdtCb(void *) {
  Serial.println("[TX] TIME LIMIT reached: forced off");
  if (txTask) txAbort = true;
  txStop();
  txForceOff();
}
static void txWdtArm(uint32_t ms) {
  if (!txWdt) {
    esp_timer_create_args_t a = {};
    a.callback = txWdtCb;
    a.name = "txwdt";
    if (esp_timer_create(&a, &txWdt) != ESP_OK) { txWdt = NULL; return; }
  }
  esp_timer_stop(txWdt);
  esp_timer_start_once(txWdt, (uint64_t)ms * 1000);
}
static void txWdtDisarm() { if (txWdt) esp_timer_stop(txWdt); }

// Key order: relay, PA on, settle, then RF. limitMs = longest this transmission may last.
static void txStart(uint32_t limitMs = TX_LIMIT_DEFAULT_MS) {
  if (txOn || !HAS_TX) return;
  if (!txEnabled || !txPaConfirmed) { txForceOff(); return; }
  if (txSi()) {
    txRelay(true);                          // antenna to the PA first, then PA, then RF
    vTaskDelay(pdMS_TO_TICKS(TX_RELAY_SETTLE_MS));
    txPa(true);
    vTaskDelay(pdMS_TO_TICKS(TX_PA_SETTLE_MS));
    if (!si5351Drive(SI5351_TX_CLK, txDrv) || !si5351Enable(SI5351_TX_CLK, true)) {
      Serial.println("[TX] Si5351 not answering: aborted, all off");
      txForceOff();
      return;
    }
    txOn = true;
    txWdtArm(limitMs);
    Serial.printf("[TX] ON: CLK2 drive %u mA (~%+d dBm), attenuator %u dB, est. PA input %+d dBm, limit %lu s\r\n",
                  2 + 2 * txDrv, txDrvDbm(), txAttDb, txPaInDbm(), (unsigned long)(limitMs / 1000));
    if (txPaInDbm() > 0) Serial.println("[TX] WARNING: estimated PA input is above 0 dBm (module limit): add attenuation or lower the drive");
    return;
  }
#if HAS_APLL_TX
  txRadioOff();
  txPa(true);
  vTaskDelay(pdMS_TO_TICKS(TX_PA_SETTLE_MS));
  periph_module_enable(PERIPH_I2S0_MODULE);
  rtc_clk_apll_enable(true);
  rtc_clk_apll_coeff_set(plan.odiv, plan.sdm & 0xFF, (plan.sdm >> 8) & 0xFF, (plan.sdm >> 16) - 4);

  I2S0.conf.tx_reset = 1;
  I2S0.conf.tx_reset = 0;
  I2S0.conf2.val = 0;                      // plain I2S, no LCD/camera mode
  I2S0.clkm_conf.clka_en = 1;              // I2S clock from APLL
  I2S0.clkm_conf.clkm_div_a = 1;
  I2S0.clkm_conf.clkm_div_b = 0;           // integer MCLK divider only (fractions add jitter)
  I2S0.clkm_conf.clkm_div_num = plan.mdiv;
  I2S0.clkm_conf.clk_en = 1;

  if (txPin == 0) {
    PIN_FUNC_SELECT(PERIPHS_IO_MUX_GPIO0_U, FUNC_GPIO0_CLK_OUT1);
    REG_SET_FIELD(PIN_CTRL, CLK_OUT1, 0);  // CLK_OUT1 = I2S0 MCLK
  } else {
    if (txPin == PIN_LCD_BL) ledcDetach(PIN_LCD_BL);
    I2S0.sample_rate_conf.tx_bck_div_num = plan.bdiv;
    I2S0.sample_rate_conf.tx_bits_mod = 16;
    I2S0.conf.tx_slave_mod = 0;
    gpio_set_direction((gpio_num_t)txPin, GPIO_MODE_OUTPUT);
    gpio_set_drive_capability((gpio_num_t)txPin, GPIO_DRIVE_CAP_3);
    esp_rom_gpio_connect_out_signal(txPin, I2S0O_BCK_OUT_IDX, false, false);
    I2S0.conf.tx_start = 1;                // BCK runs while TX is started, even with an empty FIFO
  }
  txOn = true;
  txWdtArm(limitMs);
  Serial.printf("[TX] ON: APLL output, limit %lu s\r\n", (unsigned long)(limitMs / 1000));
#endif
}

static void txStop() {
  txWdtDisarm();
  if (!txOn) { txForceOff(); return; }      // every early return still ends with everything off
  if (txSi()) {
    si5351Enable(SI5351_TX_CLK, false);     // reverse order: CLK2 off, PA off, relay back to the SI4732
    vTaskDelay(pdMS_TO_TICKS(5));
    txPa(false);
    vTaskDelay(pdMS_TO_TICKS(5));
    txRelay(false);
    txOn = false;
    return;
  }
#if HAS_APLL_TX
  if (txPin == 0) {
    PIN_FUNC_SELECT(PERIPHS_IO_MUX_GPIO0_U, FUNC_GPIO0_GPIO0);
    gpio_set_direction(GPIO_NUM_0, GPIO_MODE_INPUT);
  } else {
    I2S0.conf.tx_start = 0;
    esp_rom_gpio_connect_out_signal(txPin, SIG_GPIO_OUT_IDX, false, false);
    gpio_set_direction((gpio_num_t)txPin, GPIO_MODE_INPUT);
    if (txPin == PIN_LCD_BL) {
      ledcAttach(PIN_LCD_BL, 16000, 8);
      ledcWrite(PIN_LCD_BL, screenDark() ? 0 : currentBrt);
    }
  }
  I2S0.clkm_conf.clk_en = 0;
  rtc_clk_apll_enable(false);
  txPa(false);
#endif
  txOn = false;
}

// Sleep until an absolute esp_timer time, busy-waiting the last 2 ms
static void txWaitUntil(int64_t t) {
  for (;;) {
    int64_t left = t - esp_timer_get_time();
    if (left <= 0 || txAbort) return;
    if (left > 3000) vTaskDelay(pdMS_TO_TICKS((left - 2000) / 1000));
  }
}

static void txMessageTask(void *) {
  // Start 0.5 s into the next 15 s slot (DT = 0)
  uint8_t h, m, s;
  uint16_t ms;
  ft8GetSlotTime(&h, &m, &s, &ms);
  uint32_t intoSlot = (s % 15) * 1000UL + ms;
  int64_t t0 = esp_timer_get_time() + (int64_t)(15000UL - intoSlot + 500UL) * 1000;
  if (15000UL - intoSlot + 500UL > 15000UL) t0 -= 15000LL * 1000;   // still before 0.5 s of this slot
  Serial.printf("[TX] '%s' starts in %.1f s\r\n", txText, (t0 - esp_timer_get_time()) / 1e6);

  txWaitUntil(t0 - 300000);
  if (txWifiOff && !txAbort) esp_wifi_stop();
  txWaitUntil(t0);
  if (!txAbort) {
    txSetTone(txTones[0]);
    txStart(16000);
    for (int i = 0; i < FT8_NN && !txAbort; i++) {
      txWaitUntil(t0 + (int64_t)i * 160000);
      txSetTone(txTones[i]);
    }
    txWaitUntil(t0 + (int64_t)FT8_NN * 160000);
    txStop();
    txSetTone(0);
  }
  if (txWifiOff) {
    esp_wifi_start();
    WiFi.reconnect();
  }
  Serial.printf("[TX] '%s' %s\r\n", txText, txAbort ? "aborted" : "sent");
  txStop();   // every exit path ends with CLK2, PA and relay off
  txTask = NULL;
  vTaskDelete(NULL);
}

// ---- WSPR: 162 symbols from the Si5351, started 1 s into an even UTC minute ----
// Band centre: dial 14.0956 MHz USB + 1500 Hz; the four tones span 4.4 Hz around it.
#define WSPR_CENTER_HZ 14097100.0
static uint8_t wsprSym[WSPR_NN];
static int wsprDbm = 10;
static int wsprCount = 1;

static void wsprWaitUntil(int64_t t) { txWaitUntil(t); }

static void txWsprTask(void *) {
  const double base = WSPR_CENTER_HZ - 1.5 * WSPR_TONE_HZ;
  for (int n = 0; n < wsprCount && !txAbort; n++) {
    uint8_t h, m, s;
    uint16_t ms;
    ft8GetCurrentUTC(&h, &m, &s, &ms);
    uint32_t into = ((m % 2) * 60UL + s) * 1000UL + ms;   // ms into this even/odd minute pair
    int64_t wait = 120000LL - into + 1000;
    if (wait > 120000) wait -= 120000;                      // still before 1 s of this even minute
    int64_t t0 = esp_timer_get_time() + wait * 1000;
    Serial.printf("[WSPR] %d/%d '%s %s %d' starts in %.1f s\r\n", n + 1, wsprCount, myCall, myGrid, wsprDbm, wait / 1000.0);
    wsprWaitUntil(t0 - 100000);
    if (txAbort) break;
    // +-60 Hz around the 1500 Hz centre (band is 1400..1600 Hz), new every transmission
    double wsprBase = base;
    if (txOffsetOn) {
      double off = ((int32_t)(esp_random() % 1201) - 600) / 10.0;
      wsprBase += off;
      Serial.printf("[WSPR] offset %+.1f Hz: tone 0 = %.2f Hz (audio %.1f Hz)\r\n", off, wsprBase, 1500.0 - 1.5 * WSPR_TONE_HZ + off);
      txEvent("WSPR offset %+.1f Hz", off);
    }
    plan = {};
    plan.baseHz = wsprBase;
    plan.stepHz = WSPR_TONE_HZ;
    plan.stepsPerTone = 1;
    si5351SetCentiHz(SI5351_TX_CLK, (uint64_t)llround((wsprBase + wsprSym[0] * WSPR_TONE_HZ) * 100.0));
    wsprWaitUntil(t0);
    if (txAbort) break;
    txStart(120000);
    for (int i = 0; i < WSPR_NN && !txAbort; i++) {
      wsprWaitUntil(t0 + llround(i * 682666.6667));
      si5351SetCentiHz(SI5351_TX_CLK, (uint64_t)llround((wsprBase + wsprSym[i] * WSPR_TONE_HZ) * 100.0));
    }
    wsprWaitUntil(t0 + llround(WSPR_NN * 682666.6667));
    txStop();
    planForHz = 0;   // force a re-plan for FT8 afterwards
    if (n + 1 < wsprCount && !txAbort) wsprWaitUntil(esp_timer_get_time() + 100000);
    // skip one slot (about 25 % duty, as is usual for WSPR): next loop starts at the following even minute
    if (n + 1 < wsprCount && !txAbort) {
      int64_t tNext = esp_timer_get_time() + 2LL * 60 * 1000000 - 5000000;
      wsprWaitUntil(tNext);
    }
  }
  Serial.printf("[WSPR] %s\r\n", txAbort ? "aborted" : "done");
  txStop();
  txTask = NULL;
  vTaskDelete(NULL);
}

// Relay only, no RF: 5 x (closed 5 s, open 5 s)
static void txRelayTestTask(void *) {
  for (int i = 1; i <= 5; i++) {
    Serial.printf("[TX] relay test %d/5: closed\r\n", i);
    txRelay(true);
    vTaskDelay(pdMS_TO_TICKS(5000));
    txRelay(false);
    Serial.printf("[TX] relay test %d/5: open\r\n", i);
    vTaskDelay(pdMS_TO_TICKS(5000));
  }
  txTask = NULL;
  vTaskDelete(NULL);
}

static void txToneTestTask(void *) {
  // Tones 0..7 for 2 s each, so a waterfall shows the 8-step ladder
  txSetTone(0);
  txStart(20000);
  for (int k = 0; k < 8 && !txAbort; k++) {
    txSetTone(k);
    Serial.printf("[TX] tone %d = %.2f Hz\r\n", k, plan.baseHz + k * plan.stepsPerTone * plan.stepHz);
    int64_t t = esp_timer_get_time() + 2000000;
    txWaitUntil(t);
  }
  txStop();
  txSetTone(0);
  Serial.println("[TX] tone test done");
  txTask = NULL;
  vTaskDelete(NULL);
}

static bool txReplan() {
  planForHz = txWantHz();
  uint32_t t0 = micros();
  planOk = currentMode == USB && txPlan();
  planUs = micros() - t0;
  if (currentMode != USB) Serial.println("[TX] Radio must be in USB / FT8 mode to transmit");
  else if (!planOk && txSrc == 0) Serial.println("[TX] Si5351 is not active (External reference off or chip missing): choose ESP32 GPIO or enable it");
  else if (!planOk) Serial.printf("[TX] No APLL setting for %.0f Hz (only ~3.5-5 MHz, 80 m FT8 at 3573 kHz)\r\n", planForHz);
  else txPrintPlan();
  return planOk;
}

// Plan again if the dial or the audio offset moved since the last plan
static bool txPlanReady() {
  if (planOk && planForHz == txWantHz() && currentMode == USB) return true;
  return txReplan();
}

static void txSave() {
  Preferences p;
  if (!p.begin("ft8tx", false, STORAGE_PARTITION)) return;
  p.putString("call", myCall);
  p.putString("grid", myGrid);
  p.putChar("pin", txPin);
  p.putUChar("src", txSrc);
  p.putUChar("drv", txDrv);
  p.putUChar("att", txAttDb);
  p.putUShort("audio", txAudioHz);
  p.putBool("off", txOffsetOn);
  p.putUShort("olo", txRangeLo);
  p.putUShort("ohi", txRangeHi);
  p.putInt("ppm10", txPpm10);
  p.end();
}

static void txLoad() {
  static bool loaded = false;
  if (loaded) return;
  loaded = true;
  Preferences p;
  if (!p.begin("ft8tx", true, STORAGE_PARTITION)) return;
  strlcpy(myCall, p.getString("call", "").c_str(), sizeof(myCall));
  strlcpy(myGrid, p.getString("grid", "").c_str(), sizeof(myGrid));
  txPin = p.getChar("pin", 0);
  txSrc = p.getUChar("src", 0);
  txDrv = p.getUChar("drv", 0); if (txDrv > 3) txDrv = 0;
  txAttDb = p.getUChar("att", 0); if (txAttDb > 60) txAttDb = 0;
  txAudioHz = p.getUShort("audio", 1500);
  txOffsetOn = p.getBool("off", true);
  txRangeLo = constrain(p.getUShort("olo", 300), 200, 2850);
  txRangeHi = constrain(p.getUShort("ohi", 2700), txRangeLo, 2850);
  txPpm10 = p.getInt("ppm10", 0);
  p.end();
}

static bool txSetStation(const char *call, const char *grid) {
  char c[sizeof(myCall)], g[sizeof(myGrid)];
  strlcpy(c, call, sizeof(c));
  strlcpy(g, grid, sizeof(g));
  for (char *q = c; *q; q++) *q = toupper((unsigned char)*q);
  g[0] = toupper((unsigned char)g[0]);
  g[1] = toupper((unsigned char)g[1]);
  if (!validCall(c) || !validGrid(g)) {
    Serial.printf("[QSO] Invalid station '%s %s'\r\n", call, grid);
    return false;
  }
  strlcpy(myCall, c, sizeof(myCall));
  strlcpy(myGrid, g, sizeof(myGrid));
  txSave();
  return true;
}

// Encode a message and send it in the next slot (this slot if it is still before 0.5 s)
static bool txQueue(const char *text) {
  if (!txAllowed()) return false;
  if (txTask) {
    Serial.printf("[TX] Busy, '%s' not sent\r\n", text);
    return false;
  }
  if (!myCall[0]) {
    Serial.println("[TX] Set the station callsign first (Kn<call> <grid>)");
    return false;
  }
  txPickOffset();
  if (!txPlanReady()) return false;
  ftx_message_t msg;
  ftx_message_rc_t rc = ftx_message_encode(&msg, NULL, text);
  if (rc != FTX_MESSAGE_RC_OK) {
    Serial.printf("[TX] Cannot encode '%s' (rc=%d)\r\n", text, (int)rc);
    return false;
  }
  ft8_encode(msg.payload, txTones);
  strlcpy(txText, text, sizeof(txText));
  txEvent("TX %s", text);
  uint32_t into;
  uint32_t slot = txSlotNow(&into);
  txSlotNo = into < 500 ? slot : slot + 1;
  txStop();
  xTaskCreatePinnedToCore(txMessageTask, "ft8tx", 4096, NULL, 20, &txTask, 1);
  return true;
}

// Last TX / QSO events for the web page ("HH:MM:SS text")
#define TX_EVENTS 8
static char txEvents[TX_EVENTS][64];
static uint8_t txEventHead = 0, txEventCount = 0;
static uint32_t txEventSeq = 0;
static void txEvent(const char *fmt, ...) {
  uint8_t h, m, sec;
  uint16_t ms;
  ft8GetCurrentUTC(&h, &m, &sec, &ms);
  char *e = txEvents[txEventHead];
  int n = snprintf(e, sizeof(txEvents[0]), "%02u:%02u:%02u ", h, m, sec);
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(e + n, sizeof(txEvents[0]) - n, fmt, ap);
  va_end(ap);
  for (char *q = e; *q; q++) if (*q == '"' || *q == '\\') *q = ' ';
  txEventHead = (txEventHead + 1) % TX_EVENTS;
  if (txEventCount < TX_EVENTS) txEventCount++;
  txEventSeq++;
}

// ---- QSO sequencer: decides each listening slot's reply from what was decoded in it ----
// Caller:   CQ me grid      -> (dx me grid)  -> dx me rpt  -> (me dx Rrpt) -> dx me RR73 -> (me dx 73)
// Answerer: (CQ dx grid)    -> dx me grid    -> (me dx rpt) -> dx me Rrpt  -> (me dx RR73) -> dx me 73
enum QsoState { Q_IDLE, Q_CQ, Q_SENT_RPT, Q_SENT_RR73, Q_ANS_WAIT, Q_SENT_GRID, Q_SENT_RRPT, Q_SENT_73 };
static const char *const qsoNames[] = { "idle", "calling CQ", "sent report", "sent RR73",
                                        "waiting for CQ", "sent grid", "sent R-report", "sent 73" };
#define QSO_MAX_TRIES 4

static QsoState qso = Q_IDLE;
static char dxCall[12] = "";
static char dxWant[12] = "";       // answer only this station's CQ (empty = anyone)
static char rptSent[5] = "", rptRcvd[5] = "";
static uint8_t qsoTries = 0;

// Best message heard this slot for the sequencer
static char heardTo[12], heardDe[12], heardExtra[8];
static int heardSnr;
static bool heardAny = false;

static void qsoSet(QsoState st, const char *why) {
  qso = st;
  qsoTries = 0;
  Serial.printf("[QSO] %s%s%s\r\n", qsoNames[st], why ? ": " : "", why ? why : "");
  txEvent("%s%s%s", qsoNames[st], why ? ": " : "", why ? why : "");
}

static void qsoStart(QsoState st, const char *want) {
  if (!txAllowed()) return;
  if (!myCall[0] || !myGrid[0]) {
    Serial.println("[QSO] Set the station first: Kn<call> <grid>");
    return;
  }
  dxCall[0] = rptSent[0] = rptRcvd[0] = 0;
  strlcpy(dxWant, want ? want : "", sizeof(dxWant));
  heardAny = false;
  qsoSet(st, NULL);
  if (st == Q_CQ) {
    char m[40];
    snprintf(m, sizeof(m), "CQ %s %s", myCall, myGrid);
    txQueue(m);
  }
}

// Auto mode (Kz): restart the sequencer by itself when it returns to idle. Runtime only, so a
// reboot never starts transmitting. Stops after AUTO_MAX_QSO completed QSOs or AUTO_MAX_MS.
#define AUTO_MAX_QSO 10
#define AUTO_MAX_MS (30UL * 60UL * 1000UL)
static uint8_t autoMode = 0;        // 0 off, 1 repeat CQ, 2 answer CQs
static uint8_t autoQsos = 0;
static uint32_t autoStartMs = 0;

static void autoStop(const char *why) {
  autoMode = 0;
  Serial.printf("[AUTO] stopped: %s\r\n", why);
  txEvent("auto stopped: %s", why);
}

// Called at the end of a slot while idle: start the next CQ or listen for one
// Auto mode 2 answers CQs; when nobody has called CQ for AUTO_CQ_IDLE_MS it calls CQ itself once
#define AUTO_CQ_IDLE_MS (2UL * 60UL * 1000UL)
static uint32_t lastCqHeardMs = 0;   // last CQ decoded from anyone, or our own CQ call

static void autoNext() {
  if (autoQsos >= AUTO_MAX_QSO) return autoStop("QSO limit");
  if (millis() - autoStartMs > AUTO_MAX_MS) return autoStop("time limit");
  if (autoMode == 1 || (millis() - lastCqHeardMs > AUTO_CQ_IDLE_MS)) {
    lastCqHeardMs = millis();
    qsoStart(Q_CQ, NULL);
  } else {
    qsoStart(Q_ANS_WAIT, NULL);
  }
}

static bool isReport(const char *s) {
  return (s[0] == '+' || s[0] == '-') && isdigit((unsigned char)s[1]) && isdigit((unsigned char)s[2]) && !s[3];
}
static bool isGrid(const char *s) {
  return strlen(s) == 4 && s[0] >= 'A' && s[0] <= 'R' && s[1] >= 'A' && s[1] <= 'R' &&
         isdigit((unsigned char)s[2]) && isdigit((unsigned char)s[3]) && strcmp(s, "RR73") != 0;
}

void ft8TxOnDecode(const char *text, int snr) {
  if (!strncmp(text, "CQ ", 3)) lastCqHeardMs = millis();
  if (qso == Q_IDLE) return;
  char t[3][12] = { "", "", "" };
  int n = sscanf(text, "%11s %11s %11s", t[0], t[1], t[2]);
  if (n < 2) return;
  bool wanted;
  if (qso == Q_ANS_WAIT) {
    wanted = !strcmp(t[0], "CQ") && strcmp(t[1], myCall) && (!dxWant[0] || !strcmp(t[1], dxWant));
  } else if (qso == Q_CQ) {
    wanted = !strcmp(t[0], myCall) && n == 3 && isGrid(t[2]);
  } else {
    wanted = !strcmp(t[0], myCall) && !strcmp(t[1], dxCall);
  }
  if (!wanted || heardAny) return;
  txEvent("RX %+d %s", snr, text);
  strlcpy(heardTo, t[0], sizeof(heardTo));
  strlcpy(heardDe, t[1], sizeof(heardDe));
  strlcpy(heardExtra, n == 3 ? t[2] : "", sizeof(heardExtra));
  heardSnr = snr;
  heardAny = true;
}

void ft8TxSlotDone() {
  uint32_t slot = txSlotNow(NULL);
  bool heard = heardAny;
  heardAny = false;
  if (qso == Q_IDLE && autoMode && slot != txSlotNo) {
    autoNext();
    return;
  }
  if (qso == Q_IDLE || slot == txSlotNo) return;   // our own transmit slot: nothing to answer

  char m[40] = "";
  const char *x = heard ? heardExtra : "";
  switch (qso) {
    case Q_CQ:
      if (heard) {
        strlcpy(dxCall, heardDe, sizeof(dxCall));
        snprintf(rptSent, sizeof(rptSent), "%+03d", constrain(heardSnr, -24, 24));
        snprintf(m, sizeof(m), "%s %s %s", dxCall, myCall, rptSent);
        qsoSet(Q_SENT_RPT, dxCall);
      } else if (++qsoTries < QSO_MAX_TRIES * 2) {
        snprintf(m, sizeof(m), "CQ %s %s", myCall, myGrid);
      } else qsoSet(Q_IDLE, "no answer to CQ");
      break;
    case Q_SENT_RPT:
      if (heard && x[0] == 'R' && isReport(x + 1)) {
        strlcpy(rptRcvd, x + 1, sizeof(rptRcvd));
        snprintf(m, sizeof(m), "%s %s RR73", dxCall, myCall);
        qsoSet(Q_SENT_RR73, NULL);
      } else if (++qsoTries < QSO_MAX_TRIES) {
        snprintf(m, sizeof(m), "%s %s %s", dxCall, myCall, rptSent);
      } else qsoSet(Q_IDLE, "no R-report");
      break;
    case Q_SENT_RR73:
      if (heard && !strcmp(x, "73")) {
        Serial.printf("[QSO] COMPLETE with %s: sent %s, received %s\r\n", dxCall, rptSent, rptRcvd);
        ft8AddLog("[QSO] complete with %s (sent %s, rcvd %s)", dxCall, rptSent, rptRcvd);
        txEvent("QSO with %s complete (sent %s, rcvd %s)", dxCall, rptSent, rptRcvd);
        autoQsos++;
        qsoSet(Q_IDLE, "73 received");
      } else if (heard && x[0] == 'R' && ++qsoTries < QSO_MAX_TRIES) {
        snprintf(m, sizeof(m), "%s %s RR73", dxCall, myCall);   // they missed our RR73
      } else {
        Serial.printf("[QSO] COMPLETE with %s (no 73): sent %s, received %s\r\n", dxCall, rptSent, rptRcvd);
        txEvent("QSO with %s complete, no 73 (sent %s, rcvd %s)", dxCall, rptSent, rptRcvd);
        autoQsos++;
        qsoSet(Q_IDLE, NULL);
      }
      break;
    case Q_ANS_WAIT:
      if (heard) {
        strlcpy(dxCall, heardDe, sizeof(dxCall));
        snprintf(m, sizeof(m), "%s %s %s", dxCall, myCall, myGrid);
        qsoSet(Q_SENT_GRID, dxCall);
      }
      break;
    case Q_SENT_GRID:
      if (heard && isReport(x)) {
        strlcpy(rptRcvd, x, sizeof(rptRcvd));
        snprintf(rptSent, sizeof(rptSent), "%+03d", constrain(heardSnr, -24, 24));
        snprintf(m, sizeof(m), "%s %s R%s", dxCall, myCall, rptSent);
        qsoSet(Q_SENT_RRPT, NULL);
      } else if (++qsoTries < QSO_MAX_TRIES) {
        snprintf(m, sizeof(m), "%s %s %s", dxCall, myCall, myGrid);
      } else qsoSet(Q_IDLE, "no report");
      break;
    case Q_SENT_RRPT:
      if (heard && (!strcmp(x, "RR73") || !strcmp(x, "RRR"))) {
        snprintf(m, sizeof(m), "%s %s 73", dxCall, myCall);
        Serial.printf("[QSO] COMPLETE with %s: sent %s, received %s\r\n", dxCall, rptSent, rptRcvd);
        ft8AddLog("[QSO] complete with %s (sent %s, rcvd %s)", dxCall, rptSent, rptRcvd);
        txEvent("QSO with %s complete (sent %s, rcvd %s)", dxCall, rptSent, rptRcvd);
        autoQsos++;
        qsoSet(Q_SENT_73, NULL);
      } else if (++qsoTries < QSO_MAX_TRIES) {
        snprintf(m, sizeof(m), "%s %s R%s", dxCall, myCall, rptSent);
      } else qsoSet(Q_IDLE, "no RR73");
      break;
    case Q_SENT_73:
      if (heard && (!strcmp(x, "RR73") || !strcmp(x, "RRR")) && ++qsoTries < QSO_MAX_TRIES) {
        snprintf(m, sizeof(m), "%s %s 73", dxCall, myCall);   // they missed our 73
      } else qsoSet(Q_IDLE, NULL);
      break;
    default:
      break;
  }
  if (m[0]) txQueue(m);
}

// Abort a message or carrier on air now
static void txHalt() {
  txAbort = true;
  for (int i = 0; i < 50 && txTask; i++) delay(10);
  txStop();
  txAbort = false;
}

void ft8TxCommand(const char *args) {
  txLoad();
  while (*args == ' ') args++;
  char op = *args ? *args++ : '?';
  while (*args == ' ') args++;

  if (op != '0' && op != '?' && op != 'e' && op != 'x' && txTask) {
    Serial.println("[TX] Busy (K0 aborts)");
    return;
  }
  switch (op) {
    case '0':   // stop everything
      autoMode = 0;
      txHalt();
      Serial.println("[TX] OFF");
      break;
    case 'e':   // Ke1 / Ke0: enable or disable transmitting; disabling stops the QSO and any TX at once
      txEnabled = atoi(args) != 0;
      if (!txEnabled) {
        autoMode = 0;
        if (qso != Q_IDLE) qsoSet(Q_IDLE, "TX disabled");
        txHalt();
      }
      Serial.printf("[TX] Transmit %s\r\n", txEnabled ? "ENABLED" : "disabled");
      txEvent("TX %s", txEnabled ? "enabled" : "disabled");
      break;
    case 'Y':   // KY1: confirm the PA has attenuator + LPF + load (this boot only, never saved); KY0 withdraws it
      txPaConfirmed = atoi(args) != 0;
      if (!txPaConfirmed) { autoMode = 0; txHalt(); }
      Serial.printf("[TX] PA %s (est. PA input %+d dBm: drive %u mA, attenuator %u dB)\r\n", txPaConfirmed ? "CONFIRMED" : "not confirmed",
                    txPaInDbm(), 2 + 2 * txDrv, txAttDb);
      if (txPaConfirmed && txPaInDbm() > 0) Serial.println("[TX] WARNING: estimated PA input is above 0 dBm: set KA<dB> or lower KD");
      txEvent("PA %s", txPaConfirmed ? "confirmed" : "not confirmed");
      break;
    case 'A':   // KA<dB>: attenuator between CLK2 and the PA (saved); only used to estimate the PA input level
      txAttDb = constrain(atoi(args), 0, 60);
      txSave();
      Serial.printf("[TX] attenuator %u dB, est. PA input %+d dBm%s\r\n", txAttDb, txPaInDbm(), txPaInDbm() > 0 ? "  WARNING: above 0 dBm" : "");
      break;
    case 'f':   // Kf<Hz>: debug, fixed RF frequency of tone 0 (Kf0 = follow the dial again)
      txFreqHz = atof(args);
      txReplan();
      break;
    case 'o':   // Ko<Hz>: audio offset of tone 0 above the dial (saved)
      txAudioHz = constrain(atoi(args), 200, 2900);
      txSave();
      txReplan();
      break;
    case 'O':   // KO<0|1> [lo hi]: random audio offset per transmission, range of FT8 tone 0 (saved)
    {
      int on = 1, lo = txRangeLo, hi = txRangeHi;
      int n = sscanf(args, "%d %d %d", &on, &lo, &hi);
      if (n >= 1) txOffsetOn = on != 0;
      if (n == 3) {
        txRangeLo = constrain(lo, 200, 2850);
        txRangeHi = constrain(hi, txRangeLo, 2850);
      }
      txPickHz = 0;
      txSave();
      txReplan();
      Serial.printf("[TX] offset %s, range %u..%u Hz\r\n", txOffsetOn ? "ON" : "off", txRangeLo, txRangeHi);
      break;
    }
    case 'D':   // KD<0..3>: Si5351 CLK2 drive 2/4/6/8 mA (saved)
      txStop();
      txDrv = constrain(atoi(args), 0, 3);
      txSave();
      break;
    case 'S':   // KS<0|1>: TX source, 0 = Si5351 CLK2, 1 = ESP32 GPIO/APLL (saved)
      txStop();
      txSrc = atoi(args) ? 1 : 0;
      txSave();
      txReplan();
      break;
    case 'p':   // Kp<gpio>: 0 = GPIO0 MCLK, else BCK on that GPIO (saved)
      txStop();
      txPin = (int8_t)atoi(args);
      txSave();
      txReplan();
      break;
    case 'u':   // Ku<0.1 ppm>: ESP32 crystal error (saved)
      txPpm10 = atol(args);
      txSave();
      txReplan();
      break;
    case 'v':   // Kv<MHz>: lowest APLL VCO to allow
      txVcoMin = atof(args) * 1e6;
      txReplan();
      break;
    case 'l':   // Kl<0|1>: pulse SDM_STOP after tone writes
      txLatchSdm = atoi(args) != 0;
      Serial.printf("[TX] SDM latch %s\r\n", txLatchSdm ? "ON" : "OFF");
      break;
    case 'w':   // Kw<0|1>: WiFi off while sending
      txWifiOff = atoi(args) != 0;
      Serial.printf("[TX] WiFi off during TX: %s\r\n", txWifiOff ? "yes" : "no");
      break;
    case 'L':   // KL: relay test, 5 x 5 s closed, no RF
      if (txTask || txOn) { Serial.println("[TX] Busy"); break; }
      xTaskCreatePinnedToCore(txRelayTestTask, "relaytest", 3072, NULL, 5, &txTask, 1);
      break;
    case 'R':   // KR: test the SI4732 off/on cycle used around TX, without transmitting
      txRadioOff();
      delay(2000);
      txRadioOn();
      break;
    case 'c':   // Kc[tone] y: steady carrier on a tone (0..7), needs the explicit "y" every time, stops after 30 s
    {
      if (!strchr(args, 'y')) { Serial.println("[TX] Carrier needs confirmation: Kc<tone> y  (PA has attenuator + LPF + load?)"); break; }
      if (!txAllowed() || !txPlanReady()) break;
      int k = constrain(atoi(args), 0, 7);
      txSetTone(k);
      txStart();
      Serial.printf("[TX] Carrier ON tone %d = %.2f Hz\r\n", k, plan.baseHz + k * plan.stepsPerTone * plan.stepHz);
      break;
    }
    case 't':   // Kt: tone ladder test
      if (!txAllowed() || !txPlanReady()) break;
      txStop();
      xTaskCreatePinnedToCore(txToneTestTask, "ft8tx", 4096, NULL, 20, &txTask, 1);
      break;
    case 'W':   // KW<dBm> [count]: WSPR on 14.0971 MHz centre (dial 14.0956 USB + 1500 Hz), one every 4 minutes
    {
      if (!txAllowed()) break;
      if (!txSi()) { Serial.println("[WSPR] needs the Si5351 on the bus (external reference enabled)"); break; }
      if (!myCall[0] || !myGrid[0]) { Serial.println("[WSPR] set the station first: Kn<call> <grid>"); break; }
      int dbm = 10, cnt = 1;
      sscanf(args, "%d %d", &dbm, &cnt);
      if (!wsprEncode(myCall, myGrid, dbm, wsprSym)) { Serial.println("[WSPR] call/grid/power not valid for a type 1 message"); break; }
      wsprDbm = dbm;
      wsprCount = constrain(cnt, 1, 30);
      txStop();
      txAbort = false;
      xTaskCreatePinnedToCore(txWsprTask, "wspr", 4096, NULL, 20, &txTask, 1);
      break;
    }
    case 'm':   // Km<message>: send one FT8 message in the next slot
      txQueue(args);
      break;
    case 'n':   // Kn<call> <grid>: station callsign and 4-character grid for QSOs
    {
      char call[sizeof(myCall)] = "", grid[sizeof(myGrid)] = "";
      if (sscanf(args, "%11s %4s", call, grid) == 2) txSetStation(call, grid);
      Serial.printf("[QSO] Station %s %s\r\n", myCall[0] ? myCall : "(not set)", myGrid);
      break;
    }
    case 'q':   // Kq: call CQ until someone answers, then run the QSO
      autoMode = 0;
      qsoStart(Q_CQ, NULL);
      break;
    case 'a':   // Ka[call]: wait for a CQ (from call, or anyone) and answer it
      autoMode = 0;
      qsoStart(Q_ANS_WAIT, *args ? args : NULL);
      break;
    case 'z':   // Kz<0|1|2>: auto mode, 1 = repeat CQ, 2 = answer CQs; each QSO ends in the next one
      autoMode = constrain(atoi(args), 0, 2);
      if (autoMode && !txEnabled) {
        autoMode = 0;
        Serial.println("[AUTO] enable TX first (Ke1)");
        break;
      }
      autoQsos = 0;
      autoStartMs = millis();
      lastCqHeardMs = millis();   // listen for two minutes before calling CQ ourselves
      Serial.printf("[AUTO] mode %u\r\n", autoMode);
      if (autoMode && qso == Q_IDLE) autoNext();
      break;
    case 'x':   // Kx: stop the QSO sequencer (a message already on air finishes)
      autoMode = 0;
      qsoSet(Q_IDLE, "stopped");
      break;
    default:
    {
      uint8_t h, m, sec;
      uint16_t ms;
      ft8GetCurrentUTC(&h, &m, &sec, &ms);
      struct timeval tv;
      gettimeofday(&tv, NULL);
      Serial.printf("[TX] UTC %02u:%02u:%02u.%03u (system clock %ld.%03ld)\r\n", h, m, sec, ms,
                    (long)tv.tv_sec, (long)(tv.tv_usec / 1000));
      if (!planOk) txReplan();
      else txPrintPlan();
      Serial.printf("[TX] %s, latch %d, WiFi off %d. Commands: Ke<0|1> Kn<call> <grid> Kq Ka[call] Kx Km<msg> K0 Kc<tone> Kt Ko<audio Hz> KO<0|1> [lo hi] Kp<gpio> Ku<0.1ppm> Kf<Hz> Kv<MHz> Kl Kw\r\n",
                    txOn ? "ON" : "off", txLatchSdm, txWifiOff);
      break;
    }
  }
}

// ---- Web API: GET /api/ft8tx = status; POST action=save|cq|answer|stop|send ----
// The web handler runs in the AsyncTCP task, so it only queues K command lines for ft8TxPoll()
#define TX_WEBQ 4
static char txWebQ[TX_WEBQ][48];
static volatile uint8_t txWebHead = 0, txWebTail = 0;

static void txWebPush(const char *line) {
  portENTER_CRITICAL(&txWebMux);
  uint8_t next = (txWebHead + 1) % TX_WEBQ;
  if (next != txWebTail) {
    strlcpy(txWebQ[txWebHead], line, sizeof(txWebQ[0]));
    txWebHead = next;
  }
  portEXIT_CRITICAL(&txWebMux);
}

const char *ft8TxCallsign() { txLoad(); return myCall; }
bool ft8TxSetStation(const char *call, const char *grid) { txLoad(); return txSetStation(call, grid); }
const char *ft8TxGrid() { txLoad(); return myGrid; }

bool ft8TxRadioDown() { return radioDown; }

void ft8TxPoll() {
  txLoad();
  static bool relayInit = false;
  if (!relayInit && txSi()) { txRelay(false); relayInit = true; }   // relay released (receive) from boot on
  if (!txOn && !txTask) {   // nothing may radiate while idle: re-assert the PA off (cheap, catches any fault path)
    static uint32_t lastIdle = 0;
    if (millis() - lastIdle > 1000) { lastIdle = millis(); txPa(false); }
  }
  if (radioDown && !txOn) txRadioOn();
  // Keep the plan in step with the dial so the web page shows whether this frequency can be sent
  static uint32_t lastCheck = 0;
  if (!txTask && millis() - lastCheck > 1000) {
    lastCheck = millis();
    if (currentMode == USB && planForHz != txWantHz()) {
      planForHz = txWantHz();
      uint32_t t0 = micros();
      planOk = txPlan();
      planUs = micros() - t0;
    }
  }
  while (txWebTail != txWebHead) {
    char line[48];
    portENTER_CRITICAL(&txWebMux);
    strlcpy(line, txWebQ[txWebTail], sizeof(line));
    txWebTail = (txWebTail + 1) % TX_WEBQ;
    portEXIT_CRITICAL(&txWebMux);
    ft8TxCommand(line);
  }
}


static String txStatusJson() {
  char b[260];
  bool here = planOk && planForHz == txWantHz() && currentMode == USB;
  double spacing = plan.stepHz * plan.stepsPerTone;
  snprintf(b, sizeof(b),
           "{\"call\":\"%s\",\"grid\":\"%s\",\"audio\":%u,\"pin\":%d,\"ppm\":%.1f,\"usb\":%s,\"plan\":%s,",
           myCall, myGrid, txAudioHz, txPin, txPpm10 / 10.0, currentMode == USB ? "true" : "false",
           here ? "true" : "false");
  String out;
  out.reserve(160 + TX_EVENTS * 68);   // one allocation: the heap is tight while pages load
  out = b;
  snprintf(b, sizeof(b), "\"rf\":%.1f,\"tone_err\":%.2f,\"si\":%s,\"src\":%u,\"drv\":%u,\"si_ok\":%s,\"relay\":%s,\"enabled\":%s,\"on\":%s,\"busy\":%s,\"text\":\"%s\",",
           here ? plan.baseHz : txWantHz(), here ? (spacing - TX_TONE_HZ) * 7.0 : 0.0,
           txSi() ? "true" : "false", (unsigned)txSrc, (unsigned)txDrv, extRefActive() ? "true" : "false", (TX_RELAY_PIN >= 0 && digitalRead(TX_RELAY_PIN)) ? "true" : "false", txEnabled ? "true" : "false",
           txOn ? "true" : "false",
           txTask ? "true" : "false", txTask ? txText : "");
  out += b;
  snprintf(b, sizeof(b), "\"paok\":%s,\"att\":%u,\"pain\":%d,\"pa\":%s,", txPaConfirmed ? "true" : "false", txAttDb, txPaInDbm(),
           (TX_PA_EN_PIN >= 0 && digitalRead(TX_PA_EN_PIN)) ? "true" : "false");
  out += b;
  snprintf(b, sizeof(b), "\"offset\":%s,\"olo\":%u,\"ohi\":%u,\"pick\":%.2f,", txOffsetOn ? "true" : "false", txRangeLo, txRangeHi, txPickHz);
  out += b;
  snprintf(b, sizeof(b), "\"qso\":\"%s\",\"dx\":\"%s\",\"rpt_sent\":\"%s\",\"rpt_rcvd\":\"%s\",\"auto\":%u,\"auto_qsos\":%u,\"seq\":%lu,\"events\":[",
           qsoNames[qso], dxCall, rptSent, rptRcvd, autoMode, autoQsos, (unsigned long)txEventSeq);
  out += b;
  for (uint8_t i = 0; i < txEventCount; i++) {
    uint8_t k = (txEventHead + TX_EVENTS - 1 - i) % TX_EVENTS;   // newest first
    out += i ? ",\"" : "\"";
    out += txEvents[k];
    out += "\"";
  }
  out += "]";
  wsprRxJson(out);
  out += "}";
  return out;
}

void ft8TxRegisterWeb(AsyncWebServer &server) {
  server.on("/api/ft8tx", HTTP_ANY, [] (AsyncWebServerRequest *request) {
    auto param = [request](const char *name) -> String {
      if (request->hasParam(name, true)) return request->getParam(name, true)->value();
      if (request->hasParam(name)) return request->getParam(name)->value();
      return String();
    };
    String action = param("action");
    char line[48];
    if (action == "save") {
      String call = param("call"), grid = param("grid");
      call.trim();
      grid.trim();
      if (call.length() && grid.length()) {
        snprintf(line, sizeof(line), "n %s %s", call.c_str(), grid.c_str());
        txWebPush(line);
      }
      if (param("off").length()) { snprintf(line, sizeof(line), "O%ld %ld %ld", param("off").toInt() ? 1L : 0L, param("olo").toInt(), param("ohi").toInt()); txWebPush(line); }
      if (param("audio").length()) { snprintf(line, sizeof(line), "o%ld", param("audio").toInt()); txWebPush(line); }
      if (param("att").length()) { snprintf(line, sizeof(line), "A%ld", param("att").toInt()); txWebPush(line); }
      if (param("drv").length()) { snprintf(line, sizeof(line), "D%ld", param("drv").toInt()); txWebPush(line); }
      if (param("src").length()) { snprintf(line, sizeof(line), "S%ld", param("src").toInt()); txWebPush(line); }
      if (param("pin").length()) { snprintf(line, sizeof(line), "p%ld", param("pin").toInt()); txWebPush(line); }
      if (param("ppm").length()) { snprintf(line, sizeof(line), "u%ld", lroundf(param("ppm").toFloat() * 10)); txWebPush(line); }
    } else if (action == "relaytest") {
      txWebPush("L");
    } else if (action == "cq") {
      txWebPush("q");
    } else if (action == "answer") {
      snprintf(line, sizeof(line), "a %s", param("call").c_str());
      txWebPush(line);
    } else if (action == "paconfirm") {
      txWebPush(param("on") == "0" ? "Y0" : "Y1");
    } else if (action == "enable") {
      txWebPush(param("on") == "1" ? "e1" : "e0");
    } else if (action == "auto") {
      snprintf(line, sizeof(line), "z%u", (unsigned)constrain(param("mode").toInt(), 0, 2));
      txWebPush(line);
    } else if (action == "wspr") {
      snprintf(line, sizeof(line), "W%ld %ld", param("dbm").length() ? param("dbm").toInt() : 10, param("count").length() ? param("count").toInt() : 1);
      txWebPush(line);
    } else if (action == "wsprspot") {
      wsprRxAdd(param("s"));
    } else if (action == "stop") {
      txWebPush("x");
      txWebPush("0");
    } else if (action == "send") {
      String msg = param("msg");
      msg.trim();
      msg.toUpperCase();
      if (msg.length()) {
        snprintf(line, sizeof(line), "m %s", msg.c_str());
        txWebPush(line);
      }
    }
    request->send(200, "application/json", txStatusJson());
  });
}

#else   // !HAS_TX: receive-only board. Only the station settings (callsign, grid: PSK reporter, map) and
        // the WSPR spots posted by an off-radio decoder remain; no transmit code is compiled in.

void ft8TxSafeBoot() {}
void ft8TxSafeBootRf() {}

static char myCall[12] = "";
static char myGrid[5] = "";

static void stationLoad() {
  static bool loaded = false;
  if (loaded) return;
  loaded = true;
  Preferences p;
  if (!p.begin("ft8tx", true, STORAGE_PARTITION)) return;
  strlcpy(myCall, p.getString("call", "").c_str(), sizeof(myCall));
  strlcpy(myGrid, p.getString("grid", "").c_str(), sizeof(myGrid));
  p.end();
}

static bool stationSet(String call, String grid) {
  call.trim(); call.toUpperCase();
  grid.trim(); grid.toUpperCase();
  if (call.length() >= sizeof(myCall) || grid.length() >= sizeof(myGrid) ||
      !validCall(call.c_str()) || !validGrid(grid.c_str())) {
    Serial.println("[STATION] Invalid callsign or grid");
    return false;
  }
  stationLoad();
  strlcpy(myCall, call.c_str(), sizeof(myCall));
  strlcpy(myGrid, grid.c_str(), sizeof(myGrid));
  Preferences p;
  if (!p.begin("ft8tx", false, STORAGE_PARTITION)) return false;
  p.putString("call", myCall);
  p.putString("grid", myGrid);
  p.end();
  return true;
}

// Serial Kn<call> <grid>; K alone prints the station
void ft8TxCommand(const char *args) {
  stationLoad();
  while (*args == ' ') args++;
  if (*args == 'n') {
    char call[12] = "", grid[5] = "";
    if (sscanf(args + 1, "%11s %4s", call, grid) == 2) stationSet(call, grid);
  }
  Serial.printf("[STATION] %s %s (receive-only build)\r\n", myCall, myGrid);
}

bool ft8TxBusy() { return false; }
void ft8TxOnDecode(const char *, int) {}
void ft8TxSlotDone() {}
void ft8TxPoll() { stationLoad(); }
bool ft8TxRadioDown() { return false; }
const char *ft8TxCallsign() { stationLoad(); return myCall; }
bool ft8TxSetStation(const char *call, const char *grid) { return stationSet(call, grid); }
const char *ft8TxGrid() { stationLoad(); return myGrid; }

static String stationJson() {
  stationLoad();
  String out;
  out.reserve(96 + WSPR_RX_MAX * 64);
  out = "{\"tx\":false,\"call\":\"";
  out += myCall;
  out += "\",\"grid\":\"";
  out += myGrid;
  out += "\"";
  wsprRxJson(out);
  out += "}";
  return out;
}

void ft8TxRegisterWeb(AsyncWebServer &server) {
  server.on("/api/ft8tx", HTTP_ANY, [] (AsyncWebServerRequest *request) {
    auto param = [request](const char *name) -> String {
      if (request->hasParam(name, true)) return request->getParam(name, true)->value();
      if (request->hasParam(name)) return request->getParam(name)->value();
      return String();
    };
    String action = param("action");
    if (action == "save") {
      if (param("call").length() && param("grid").length()) stationSet(param("call"), param("grid"));
    } else if (action == "wsprspot") {
      wsprRxAdd(param("s"));
    }
    request->send(200, "application/json", stationJson());
  });
}

#endif  // HAS_TX
