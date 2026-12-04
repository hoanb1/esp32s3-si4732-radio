// =================================
// INCLUDE FILES
// =================================

#include "Common.h"
#include "Ota.h"
#include "SsbCal.h"
#include "Si5351Ctl.h"
#include <Wire.h>
#include "Rotary.h"
#include "Button.h"
#include "Menu.h"
#include "Draw.h"
#include "PerfMon.h"
#include "Storage.h"
#include "Presets.h"
#include "Themes.h"
#include "Utils.h"
#include "EIBI.h"
#include "Options.h"
#include "Ft8Tx.h"
#include "OnlineUpdate.h"
#include "PskReporter.h"
#include "StationEdit.h"
#include "Layout-FT8.h"
#include "SstvRx.h"
#include "DecodeRx.h"
#include "esp_bt.h"
#include "AutoCal.h"
#include "V3sUi.h"
#include "WifiPage.h"
#include "UpdatePage.h"
#include "MenuScreen.h"
#include "BandScan.h"
#include "PowerSave.h"

SET_LOOP_TASK_STACK_SIZE(6144);

// SI473/5 and UI
#define MIN_ELAPSED_RSSI_TIME  200  // RSSI check uses IN_ELAPSED_RSSI_TIME * 6 = 1.2s
#define ELAPSED_COMMAND      10000  // time to turn off the last command controlled by encoder. Time to goes back to the VFO control // G8PTN: Increased time and corrected comment
#define DEFAULT_VOLUME          35  // change it for your favorite sound volume
#define DEFAULT_SLEEP            0  // Default sleep interval, range = 0 (off) to 255 in steps of 5
#define RDS_CHECK_TIME         250  // Increased from 90
#define SEEK_TIMEOUT        600000  // Max seek timeout (ms)
#define NTP_CHECK_TIME       60000  // NTP time refresh period (ms)
#define SCHEDULE_CHECK_TIME   2000  // How often to identify the same frequency (ms)
#define BACKGROUND_REFRESH_TIME 5000    // Background screen refresh time. Covers the situation where there are no other events causing a refresh
#if defined(BOARD_V3S)
#define V3S_VOLUME_TIMEOUT   2000  // Idle time before Volume or Tune gives the knob back to the tabs (ms)
#define V3S_LIST_TIMEOUT     5000  // Idle time before the Mode or Band list closes, unchanged (ms)
#define V3S_TABS_TIMEOUT     3000 // Idle time before the tab focus returns to the last tab (ms)
#endif

// =================================
// CONSTANTS AND VARIABLES
// =================================

int8_t agcIdx = 0;
uint8_t disableAgc = 0;
int8_t agcNdx = 0;
int8_t softMuteMaxAttIdx = 4;

bool seekStop = false;        // G8PTN: Added flag to abort seeking on rotary encoder detection
bool pushAndRotate = false;   // Push and rotate is active, ignore the long press
volatile bool g_si4732Busy = false;
volatile int16_t webEncDelta = 0;
volatile uint8_t webBtnEvent = 0;

long elapsedRSSI = millis();

long lastRDSCheck = millis();
long lastNTPCheck = millis();
long lastScheduleCheck = millis();

long elapsedCommand = millis();
volatile int16_t encoderCount = 0;
volatile int16_t encoderCountAccel = 0;
uint16_t currentFrequency;

// AGC/ATTN index per mode (FM/AM/SSB)
int8_t FmAgcIdx = 0;                    // Default FM  AGGON  : Range = 0 to 37, 0 = AGCON, 1 - 27 = ATTN 0 to 26
int8_t AmAgcIdx = 0;                    // Default AM  AGCON  : Range = 0 to 37, 0 = AGCON, 1 - 37 = ATTN 0 to 36
int8_t SsbAgcIdx = 0;                   // Default SSB AGCON  : Range = 0 to 1,  0 = AGCON,      1 = ATTN 0

// AVC index per mode (AM/SSB)
int8_t AmAvcIdx = 48;                   // Default AM  = 48 (as per AN332), range = 12 to 90 in steps of 2
int8_t SsbAvcIdx = 84;                  // Default SSB = 84 dB (optimal 15h05 FT8 gain without op-amp saturation), range = 12 to 90 in steps of 2

// SoftMute index per mode (AM/SSB)
int8_t AmSoftMuteIdx = 4;               // Default AM  = 4, range = 0 to 32
int8_t SsbSoftMuteIdx = 0;              // Default SSB = 0, range = 0 to 32

// Menu options
uint8_t volume = DEFAULT_VOLUME;        // Volume, range = 0 (muted) - 63
uint8_t currentSquelch = 0;             // Squelch, range = 0 (disabled) - 127
uint8_t FmRegionIdx = 0;                // FM Region

uint16_t currentBrt = 200;              // Display brightness, range = 10 to 255 in steps of 5
uint16_t currentSleep = DEFAULT_SLEEP;  // Display sleep timeout, range = 0 to 255 in steps of 5
long elapsedSleep = millis();           // Display sleep timer
bool zoomMenu = false;                  // Display zoomed menu item
int8_t scrollDirection = 1;             // Menu scroll direction

// Background screen refresh
uint32_t background_timer = millis();   // Background screen refresh timer.

//
// Current parameters
//
uint16_t currentCmd  = CMD_NONE;
uint8_t  currentMode = FM;
int16_t  currentBFO  = 0;

uint8_t  rssi = 0;
uint8_t  snr  = 0;

//
// Devices
//
Rotary encoder  = Rotary(ENCODER_PIN_B, ENCODER_PIN_A);
ButtonTracker pb1 = ButtonTracker();
TFT_eSPI tft    = TFT_eSPI();
TFT_eSprite spr = TFT_eSprite(&tft);
SI4735_fixed rx;

//
// Hardware initialization and setup
//
#define SPLASH_MIN_MS 600
static uint32_t splashAt = 0;

void setup()
{
  ft8TxSafeBoot();   // PA enable and T/R relay low before anything else (Si5351 CLK2 is forced off right after its init)
  // Enable serial port
  Serial.begin(115200);
  webLogSetEnabled(true);   // optionsLoad() applies the saved choice later in setup
  delay(50);
  Serial.println("\r\n[BOOT] Starting Amberwave ESP32 + SI4732 Receiver...");
  Serial.printf("[BOOT] reset reason %d\r\n", (int)esp_reset_reason());   // esp_reset_reason_t: 4 panic, 6/7 wdt, 9 brownout
  otaBootGuard();

  // Release unused Bluetooth controller DRAM (~36 KB) back to the heap
  esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);

  // Encoder pins. Enable internal pull-ups
  pinMode(ENCODER_PUSH_BUTTON, INPUT_PULLUP);
  pinMode(ENCODER_PIN_A, INPUT_PULLUP);
  pinMode(ENCODER_PIN_B, INPUT_PULLUP);

  // Enable audio amplifier
  // Initally disable the audio amplifier until the SI4732 has been setup
#if PIN_AMP_EN >= 0
  pinMode(PIN_AMP_EN, OUTPUT);
  digitalWrite(PIN_AMP_EN, LOW);
#endif

  // Enable SI4732 VDD
#if PIN_POWER_ON >= 0
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);
#endif

  // TFT display brightness control (PWM)
  // Note: At brightness levels below 100%, switching from the PWM may cause power spikes and/or RFI
  ledcAttach(PIN_LCD_BL, 16000, 8);  // Pin assignment, 16kHz, 8-bit
  ledcWrite(PIN_LCD_BL, 0);          // Backlight stays off until the first complete frame is in the panel

  displayInit();

  tft.fillScreen(TH.bg);
  // V3S: full 16-bit screen sprite in PSRAM. Classic ESP32: 8-bit sprite of half the screen (27 KB),
  // rendered twice per frame (see drawBands()), as there is no PSRAM
  spr.setColorDepth(SPR_DEPTH);
  void *sprPtr = spr.createSprite(320, SPR_BAND_H);
  Serial.printf("[BOOT] TFT Sprite %u-bit (320x%d): %p, free_heap=%u (8bit=%u, max_alloc=%u)\r\n",
                SPR_DEPTH, SPR_BAND_H, sprPtr, (unsigned int)ESP.getFreeHeap(),
                (unsigned int)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                (unsigned int)ESP.getMaxAllocHeap());
  spr.setTextDatum(MC_DATUM);
  spr.setSwapBytes(true);
  spr.setFreeFont(&Orbitron_Light_24);
  spr.setTextColor(TH.text, TH.bg);

  // Splash and backlight right away (default brightness; saved brightness applies after prefs load)
  drawSplash("Starting...", 5);
  splashAt = millis();
  ledcWrite(PIN_LCD_BL, currentBrt);
  Serial.printf("[BOOT] backlight on at %u ms\r\n", (unsigned int)splashAt);

  delay(100);

  // The line below may be necessary to setup I2C pins on ESP32
  Wire.begin(ESP32_I2C_SDA, ESP32_I2C_SCL);

  // Optional Si5351 reference clock for the SI4732 (must run before its reset)
  extRefBegin();
  ft8TxSafeBootRf();   // Si5351 CLK2 explicitly off

#if defined(BOARD_V3S)
  // Install the GPIO ISR service before the audio timer starts. It is set up through the 1 KB IPC
  // task stack, and a 16 kHz interrupt arriving there overflows it (boot panic in attachInterrupt).
  gpio_install_isr_service((int)ARDUINO_ISR_FLAG);
#endif

  // Initialize real-time FT8 ADC capture & DSP waterfall on GPIO34 right after 16-bit TFT sprite
  ft8Init();

  // Press and hold Encoder button to force an preferences reset
  // Note: preferences reset is recommended after firmware updates
  if(digitalRead(ENCODER_PUSH_BUTTON)==LOW)
  {
    nvsErase();
    diskInit(true);

    ledcWrite(PIN_LCD_BL, 255);       // Default value 255 = 100%
    tft.setTextSize(2);
    tft.setTextColor(TH.text, TH.bg);
    tft.println(getVersion(true));
    tft.println();
    tft.setTextColor(TH.text_warn, TH.bg);
    tft.print("Resetting Preferences");
    while(digitalRead(ENCODER_PUSH_BUTTON) == LOW) delay(100);
  }

  // Initialize flash file system
  diskInit();
  eibiReleaseFsIfUnused();
  optionsLoad();
  drawSplash("Storage ready", 25);

  // Check for SI4732 connected on I2C interface
  // If the SI4732 is not detected, then halt with no further processing
  rx.setI2CFastModeCustom(400000UL);

  // Looks for the I2C bus address and set it.  Returns 0 if error
  int16_t si4735Addr = rx.getDeviceI2CAddress(RESET_PIN);
  if(!si4735Addr)
  {
    ledcWrite(PIN_LCD_BL, 255);       // Default value 255 = 100%
    tft.setTextSize(2);
    tft.setTextColor(TH.text_warn, TH.bg);
    tft.println("Si4732 not detected");
    if(extRefActive())
    {
      extRefEnable(false);   // external reference did not work: retry on the crystal
      delay(1500);
      ESP.restart();
    }
    while(1) delay(100);
  }

  drawSplash("Tuner...", 40);
  rx.setup(RESET_PIN, 0, MW_BAND_TYPE, audioDigitalOn() ? 0b00001011 : SI473X_ANALOG_AUDIO, extRefActive() ? XOSCEN_RCLK : XOSCEN_CRYSTAL, 0);
  delay(250);
  extRefDone();
  rx.setMaxDelaySetFrequency(TUNE_DELAY_DEFAULT);

  // Attached pin to allows SI4732 library to mute audio as required to minimise loud clicks
#if AUDIO_MUTE >= 0
  rx.setAudioMuteMcuPin(AUDIO_MUTE);
#endif

  // If loading preferences fails, save default preferences
  if(!prefsLoad(SAVE_SETTINGS|SAVE_VERIFY))
  {
    prefsSave(SAVE_SETTINGS);
  }

  // If loading memories fails, save default memories
  if(!prefsLoad(SAVE_MEMORIES|SAVE_VERIFY)) prefsSave(SAVE_MEMORIES);

  // The user's changes to the built-in presets
  presetOverridesLoad();

  // If loading bands fails, save default bands
  if(!prefsLoad(SAVE_BANDS|SAVE_VERIFY)) prefsSave(SAVE_BANDS);

  // Once: fold the old per-band SSB calibration into the global USB/LSB offsets
  prefsMigrateSsbCal();

  // Ensure optimal SI4732 SSB AGC=ON (0), AVC=84 dB (clean non-saturating FT8 gain), and SoftMute=0
  // Wi-Fi comes back at power on (the Power > Wi-Fi switch can still keep it off)
  if((wifiModeIdx == NET_OFF || wifiModeIdx == NET_SYNC))
    wifiModeIdx = NET_AP_CONNECT;
  SsbSoftMuteIdx = 0;
  SsbAvcIdx = 84;
  SsbAgcIdx = 0;

  // Audio Amplifier Enable. G8PTN: Added
  // After the SI4732 has been setup, enable the audio amplifier
#if PIN_AMP_EN >= 0
  if(powerSpeakerOn) digitalWrite(PIN_AMP_EN, HIGH);
#endif

  // Prefs are in: apply the saved brightness, or switch off if the user left the screen off
  ledcWrite(PIN_LCD_BL, powerScreenOn ? currentBrt : 0);
  drawSplash("Starting radio...", 70);

  // SI4732 STARTUP!
  ssbPpmLoad();
  drawSplash("Tuning...", 90);
  selectBand(bandIdx, false);
  ft8CheckFrequencyDigitalMode(currentFrequency, currentMode);
  delay(50);
  ft8ApplyAudio();
  rx.setMaxSeekTime(SEEK_TIMEOUT);

  // Draw display for the first time: keep the splash for at least SPLASH_MIN_MS, then switch to the
  // main UI in one push (the backlight is already on, so no blank or white frame shows)
  while(powerScreenOn && millis() - splashAt < SPLASH_MIN_MS) delay(10);
  drawSplash("Ready", 100);
  drawScreen();
  if(powerScreenOn) ledcWrite(PIN_LCD_BL, currentBrt);

  // Interrupt actions for Rotary encoder
  // Note: Moved to end of setup to avoid inital interrupt actions
  // ICACHE_RAM_ATTR void rotaryEncoder(); see rotaryEncoder implementation below.
  attachInterrupt(digitalPinToInterrupt(ENCODER_PIN_A), rotaryEncoder, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ENCODER_PIN_B), rotaryEncoder, CHANGE);

  // Connect WiFi, if necessary
  netInit(wifiModeIdx);

  Serial.printf("[BOOT] Setup complete! Free heap: %u (8bit=%u, max_alloc=%u)\r\n",
                (unsigned int)ESP.getFreeHeap(),
                (unsigned int)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                (unsigned int)ESP.getMaxAllocHeap());
}


int16_t accelerateEncoder(int8_t dir)
{
  const uint32_t speedThresholds[] = {350, 60, 45, 35, 25}; // ms between clicks
  const uint16_t accelFactors[] =      {1,  2,  4,  8, 16}; // corresponding multipliers
  static uint32_t lastEncoderTime = 0;
  static uint32_t lastSpeed = speedThresholds[0];
  static uint16_t lastAccelFactor = accelFactors[0];
  static int8_t lastEncoderDir = 0;

  uint32_t currentTime = millis();
  lastSpeed = ((currentTime - lastEncoderTime) * 7 + lastSpeed * 3) / 10;

  // Reset acceleration on timeout or direction change
  if (lastSpeed > speedThresholds[0] || lastEncoderDir != dir) {
    lastSpeed = speedThresholds[0];
    lastAccelFactor = accelFactors[0];
  } else {
    // Lookup acceleration factor
    for (int8_t i = LAST_ITEM(speedThresholds); i >= 0; i--) {
      if (lastSpeed <= speedThresholds[i] && lastAccelFactor < accelFactors[i]) {
        lastAccelFactor = accelFactors[i];
        break;
      }
    }
  }
  lastEncoderTime = currentTime;
  lastEncoderDir = dir;

  // Apply acceleration with direction
  return(dir * lastAccelFactor);
}

//
// Reads encoder via interrupt
// Uses Rotary.h and Rotary.cpp implementation to process encoder via
// interrupt. If you do not add ICACHE_RAM_ATTR declaration, the system
// will reboot during attachInterrupt call. The ICACHE_RAM_ATTR macro
// places this function into RAM.
//
ICACHE_RAM_ATTR void rotaryEncoder()
{
  // Rotary encoder events
  uint8_t encoderStatus = encoder.process();
  if(encoderStatus)
  {
    int8_t delta = encoderStatus==DIR_CW? 1 : -1;
    int16_t accelDelta = accelerateEncoder(delta);

    // Do not accumulate too many encoder steps if event loop doesn't consume them
    if(abs(encoderCount) < 5)
    {
      encoderCount += delta;
      encoderCountAccel += accelDelta;
    }

    // Reset the seek flag
    seekStop = true;
    perfInput();
  }
}

uint32_t consumeEncoderCounts()
{
  int16_t encCount, encCountAccel;
  noInterrupts();
  encCount = encoderCount;
  encCountAccel = encoderCountAccel;
  encoderCount = 0;
  encoderCountAccel = 0;
  interrupts();
  return ((uint32_t)encCountAccel << 16) | ((uint16_t)encCount & 0xFFFF);
}

//
// Switch radio to given band
//
// SI4732 reference crystal error in 0.1 ppm (+ = receiver tunes high), corrected in AM and SSB.
// Measured 2026-10-18 with the 10.000 MHz test carrier (serial Q10000): dial 9991 kHz USB gave a 683 Hz tone
// with +61.2 ppm applied -> +892.9 ppm (21 kHz at 12m). Serial J<0.1ppm> sets it, saved to NVS.
int16_t ssbPpmCal10 = RX_PPM_CAL10_DEFAULT;
bool ssbPpmDirty = false;   // Changed in the menu, not saved yet

// Whole kHz of the crystal correction go into the SI4732 tune frequency, because the SSB BFO only reaches
// about +-16 kHz; the BFO takes the remainder (applySSBBfo)
static int16_t rxTuneShiftKhz = 0;

static int ppmCorrectionHz(uint16_t khz)
{
  return (int)lroundf((float)khz * (float)ssbPpmCal10 / 10000.0f);
}

// Tune the SI4732 to a dial frequency in kHz, crystal error included (AM and SSB; FM is left as is)
void rxSetFrequency(uint16_t khz)
{
  rxTuneShiftKhz = (currentMode == FM) ? 0 : (int16_t)lroundf(ppmCorrectionHz(khz) / 1000.0f);
  rx.setFrequency(khz - rxTuneShiftKhz);
}

// Dial frequency in kHz the SI4732 is tuned to
uint16_t rxGetFrequency()
{
  return rx.getFrequency() + rxTuneShiftKhz;
}

// Same, from the last status read (no I2C traffic)
uint16_t rxTunedKhz()
{
  return rx.getCurrentFrequency() + rxTuneShiftKhz;
}

void ssbPpmLoad()
{
  // With the Si5351 reference the crystal's ~893 ppm error is gone: own calibration key, default 0
  const bool ext = extRefActive();
  if(ext) ssbPpmCal10 = 0;
  Preferences p;
  if(p.begin("radiocal", true))
  {
    ssbPpmCal10 = p.getShort(ext ? "ssbppm10x" : "ssbppm10", ssbPpmCal10);
    p.end();
  }
}

void ssbPpmSave()
{
  Preferences p;
  if(p.begin("radiocal", false))
  {
    p.putShort(extRefActive() ? "ssbppm10x" : "ssbppm10", ssbPpmCal10);
    p.end();
  }
}

//
// Program the SSB BFO: user BFO + sideband offset + crystal ppm correction
//
int16_t usbOffsetHz = 0;
int16_t lsbOffsetHz = 0;

int ssbOffsetHz()
{
  return (currentMode == USB) ? usbOffsetHz : (currentMode == LSB) ? lsbOffsetHz : 0;
}

void applySSBBfo()
{
  int bfo = currentBFO;
  if(currentMode == USB || currentMode == LSB)
  {
    // Auto Cal measures the crystal error alone, so the offsets stay out while it runs
    int offset = autoCalActive() ? 0 : ssbOffsetHz();
    bfo = ssbBfoHz(currentBFO, offset, ppmCorrectionHz(currentFrequency), rxTuneShiftKhz);
  }
  // To move frequency forward, need to move the BFO backwards
  rx.setSSBBfo(-bfo);
}

void setSsbOffset(bool lsb, int hz)
{
  (lsb ? lsbOffsetHz : usbOffsetHz) = constrain(hz, -MAX_CAL, MAX_CAL);
  if(isSSB()) applySSBBfo();
}

void useBand(const Band *band)
{
  // Set current frequency and mode, reset BFO
  currentFrequency = band->currentFreq;
  currentMode = band->bandMode;
  currentBFO = 0;

  if(band->bandMode==FM)
  {
    rx.setFM(band->minimumFreq, band->maximumFreq, band->currentFreq, 1);
    rx.setRefClock(rxRefClockHz());
    rxSetFrequency(band->currentFreq);
    rx.setSeekFmLimits(band->minimumFreq, band->maximumFreq);

    // More sensitive seek thresholds
    // https://github.com/pu2clr/SI4735/issues/7#issuecomment-810963604
    rx.setSeekFmRssiThreshold(5); // default is 20
    rx.setSeekFmSNRThreshold(2); // default is 3

    rx.setFMDeEmphasis(fmRegions[FmRegionIdx].value);
    rx.RdsInit();
    rx.setRdsConfig(1, 2, 2, 2, 2);
    rx.setGpioCtl(1, 0, 0);   // G8PTN: Enable GPIO1 as output
    rx.setGpio(0, 0, 0);      // G8PTN: Set GPIO1 = 0
  }
  else
  {
    if(band->bandMode==AM)
    {
      rx.setAM(band->minimumFreq, band->maximumFreq, band->currentFreq, 1);
      rx.setRefClock(rxRefClockHz());
      rxSetFrequency(band->currentFreq);
      // More sensitive seek thresholds
      // https://github.com/pu2clr/SI4735/issues/7#issuecomment-810963604
      rx.setSeekAmRssiThreshold(10); // default is 25
      rx.setSeekAmSNRThreshold(3); // default is 5
    }
    else
    {
      // Configure SI4732 for SSB (SI4732 step not used, set to 0)
      rx.setSSB(band->minimumFreq, band->maximumFreq, band->currentFreq, 0, currentMode);
      rx.setRefClock(rxRefClockHz());
      rxSetFrequency(band->currentFreq);
      // Ensure wide 4.0 kHz audio passband (300..2500 Hz flat) and true SSB mode (DSP_AFCDIS=1, AVC_DIVIDER=0) for FT8
      rx.setSSBDspAfc(1);
      rx.setSSBAvcDivider(0);
      rx.setSSBAudioBandwidth(3);
      rx.setSSBSidebandCutoffFilter(1);
      // Enable AVC and completely disable SSB SoftMute attenuation (since SSB RSQ SNR reports 0)
      rx.setSSBAutomaticVolumeControl(1);
      rx.setSsbSoftMuteMaxAttenuation(0);
      rx.setAmSoftMuteMaxAttenuation(0);
      rx.setAvcAmMaxGain(SsbAvcIdx);
      applySSBBfo();
    }

    // Set the tuning capacitor for SW or MW/LW

    // G8PTN: Enable GPIO1 as output
    rx.setGpioCtl(1, 0, 0);
    // G8PTN: Set GPIO1 = 1
    rx.setGpio(1, 0, 0);
    // Consider the range all defined current band
    rx.setSeekAmLimits(band->minimumFreq, band->maximumFreq);
  }

  // Seek moves in channels, coarser than the tuning step
  if(currentMode == FM) rx.setSeekFmSpacing(10);   // 100 kHz
  else rx.setSeekAmSpacing(band->spacingKhz);
  // Set softMuteMaxAttIdx based on mode (AM, SSB)
  doSoftMute(0);
  // Set disableAgc and agcNdx values based on mode (FM, AM , SSB)
  doAgc(0);
  // Set currentAVC values based on mode (AM, SSB)
  doAvc(0);
  if (currentMode != FM) {
    rx.setSsbSoftMuteMaxAttenuation(0);
    rx.setAmSoftMuteMaxAttenuation(0);
  }
  ft8ApplyAudio();
  // Wait a bit for things to calm down
  delay(BAND_SETTLE_MS);
  // Clear signal strength readings
  rssi = 0;
  snr  = 0;
}

//
// Tune using BFO, using algorithm from Goshante's ATS-20_EX firmware
//
bool updateBFO(int newBFO, bool wrap)
{
  Band *band = getCurrentBand();
  int newFreq = currentFrequency;

  // No BFO outside SSB modes
  if(!isSSB()) newBFO = 0;

  // If new BFO exceeds allowed bounds...
  if(newBFO > MAX_BFO || newBFO < -MAX_BFO)
  {
    // Compute correction
    int fCorrect = (newBFO / MAX_BFO) * MAX_BFO;
    // Correct new frequency and BFO
    newFreq += fCorrect / 1000;
    newBFO  -= fCorrect;
  }

  // Do not let new frequency exceed band limits
  int f = newFreq * 1000 + newBFO;
  if(f < band->minimumFreq * 1000)
  {
    if(!wrap) return false;
    newFreq = band->maximumFreq;
    newBFO  = 0;
  }
  else if(f > band->maximumFreq * 1000)
  {
    if(!wrap) return false;
    newFreq = band->minimumFreq;
    newBFO  = 0;
  }

  // If need to change frequency...
  if(newFreq != currentFrequency)
  {
    // Apply new frequency
    rxSetFrequency(newFreq);

    // Re-apply to remove noise
    doAgc(0);
    // Not read back from the chip: it reports the old frequency until the tune completes
    currentFrequency = newFreq;
  }

  // Update current BFO
  currentBFO = newBFO;

  applySSBBfo();

  // Save current band frequency, w.r.t. new BFO value
  band->currentFreq = currentFrequency + currentBFO / 1000;
  return true;
}

//
// Tune to a new frequency, resetting BFO if present
//
bool updateFrequency(int newFreq, bool wrap)
{
  Band *band = getCurrentBand();

  // Do not let new frequency exceed band limits
  if(newFreq < band->minimumFreq)
  {
    if(!wrap) return false; else newFreq = band->maximumFreq;
  }
  else if(newFreq > band->maximumFreq)
  {
    if(!wrap) return false; else newFreq = band->minimumFreq;
  }

  // Set new frequency
  rxSetFrequency(newFreq);

  // Not read back from the chip: it reports the old frequency until the tune completes
  currentFrequency = newFreq;

  // Clear BFO, if present; the ppm correction depends on frequency so re-apply it either way
  if(currentBFO) updateBFO(0, true);
  else if(isSSB()) applySSBBfo();

  // Save current band frequency
  band->currentFreq = currentFrequency + currentBFO / 1000;
  return true;
}

// This function is called by the seek function process.
bool checkStopSeeking()
{
  otaLoopAlive();   // a seek blocks loop()

  // Returns true if the user rotates the encoder or triggers a web event
  if(seekStop || webEncDelta != 0 || webBtnEvent != 0) {
    webEncDelta = 0;
    webBtnEvent = 0;
    return true;
  }

  // Checking isPressed without debouncing because this callback
  // is not invoked often enough to register a click
  if(pb1.update(digitalRead(ENCODER_PUSH_BUTTON) == LOW, 0).isPressed)
  {
    // Wait till the button is released, otherwise the main loop will register a click
    while(pb1.update(digitalRead(ENCODER_PUSH_BUTTON) == LOW).isPressed)
      delay(100);
    return true;
  }

  return false;
}

// This function is called by the seek function process.
void showFrequencySeek(uint16_t freq)
{
  currentFrequency = freq;
  drawScreen();
}

//
// Handle encoder rotation in seek mode
//
bool doSeek(int16_t enc, int16_t enca)
{
  // disable amp to avoid sound artifacts
  muteOn(MUTE_TEMP, true);
  if(seekMode() == SEEK_DEFAULT)
  {
    if(isSSB())
    {
      updateBFO(currentBFO + enca * getTuningStep(), true);
    }
    else
    {
      // Clear stale parameters
      clearStationInfo();
      rssi = snr = 0;

      // Flag is set by rotary encoder and cleared on seek/scan entry
      seekStop = false;
      rx.seekStationProgress(showFrequencySeek, checkStopSeeking, enc>0? 1 : 0);
      updateFrequency(rxGetFrequency(), true);
    }
  }
  else if(seekMode() == SEEK_SCHEDULE && enc)
  {
    uint8_t hour, minute;
    // Clock is valid because the above seekMode() call checks that
    clockGetHM(&hour, &minute);

    size_t offset = -1;
    const StationSchedule *schedule = enc > 0 ?
      eibiNext(currentFrequency + currentBFO / 1000, hour, minute, &offset) :
      eibiPrev(currentFrequency + currentBFO / 1000, hour, minute, &offset);

    if(schedule) updateFrequency(schedule->freq, false);
  }

  // Clear current station name and information
  clearStationInfo();
  // Check for named frequencies
  identifyFrequency(currentFrequency + currentBFO / 1000);
  // Will need a redraw
  // enable amp
  muteOn(MUTE_TEMP, false);
  return(true);
}

//
// Handle tuning
//
bool doTune(int16_t enc)
{
  //
  // SSB tuning
  //
  if(isSSB())
  {
    uint32_t step = getTuningStep();
    uint32_t stepAdjust = (currentFrequency * 1000 + currentBFO) % step;
    step = !stepAdjust? step : enc>0? step - stepAdjust : stepAdjust;

    updateBFO(currentBFO + enc * step, true);
  }

  //
  // Normal tuning
  //
  else
  {
    // Tune to a new frequency
    updateFrequency(currentFrequency + enc, true);
  }

  // Clear current station name and information
  clearStationInfo();
  // Check for named frequencies
  identifyFrequency(currentFrequency + currentBFO / 1000);
  // Will need a redraw
  return(true);
}

//
// Rotate digit
//
bool doDigit(int16_t enc)
{
  bool updated = false;

  // SSB tuning
  if(isSSB())
  {
    updated = updateBFO(currentBFO + enc * getFreqInputStep(), false);
  }

  //
  // Normal tuning
  //
  else
  {
    // Tune to a new frequency
    updated = updateFrequency(currentFrequency + enc * getFreqInputStep(), false);
  }

  if (updated) {
    // Clear current station name and information
    clearStationInfo();
    // Check for named frequencies
    identifyFrequency(currentFrequency + currentBFO / 1000);
  }

  // Will need a redraw
  return(updated);
}


bool clickFreq(bool shortPress)
{
  if (shortPress) {
    bool updated = false;

     // SSB tuning
     if(isSSB()) {
       updated = updateBFO(currentBFO - (currentFrequency * 1000 + currentBFO) % getFreqInputStep(), false);
     } else {
       // Normal tuning
       updated = updateFrequency(currentFrequency - currentFrequency % getFreqInputStep(), false);
     }

     if (updated) {
       // Clear current station name and information
       clearStationInfo();
       // Check for named frequencies
       identifyFrequency(currentFrequency + currentBFO / 1000);
     }
     return true;
  }
  return false;
}

bool processRssiSnr()
{
  if (g_si4732Busy) return false;
  static uint32_t updateCounter = 0;
  bool needRedraw = false;

  rx.getCurrentReceivedSignalQuality();
  int newRSSI = rx.getCurrentRSSI();
  int newSNR = rx.getCurrentSNR();

  // Apply squelch if the volume is not muted
  if(currentSquelch && currentSquelch <= SQUELCH_MAX)
  {
    if(newRSSI >= currentSquelch && muteOn(MUTE_SQUELCH))
    {
      muteOn(MUTE_SQUELCH, false);
    }
    else if(newRSSI < currentSquelch && !muteOn(MUTE_SQUELCH))
    {
      muteOn(MUTE_SQUELCH, true);
    }
  }
  else if(muteOn(MUTE_SQUELCH))
  {
    muteOn(MUTE_SQUELCH, false);
  }

  // G8PTN: Based on 1.2s interval, update RSSI & SNR
  if(!(updateCounter++ & 7))
  {
#if defined(BOARD_V3S)
    v3sSignalSample(newRSSI);
#endif
    // Show RSSI status only if this condition has changed
    if(newRSSI != rssi)
    {
      rssi = newRSSI;
      needRedraw = true;
    }
    // Show SNR status only if this condition has changed
    if(newSNR != snr)
    {
      snr = newSNR;
      needRedraw = true;
    }
  }
  return needRedraw;
}

#if defined(BOARD_V3S)
// On the radio screen the knob rests on the bottom tabs: nothing tunes unless Tune
// is open. The dark screen of sleep shows no focus, so it keeps none
static bool v3sRestSync()
{
  if(sleepOn() && currentCmd == CMD_TABS) currentCmd = CMD_NONE;
  else if(!sleepOn() && currentCmd == CMD_NONE) v3sTabsFocus();
  else return false;
  return true;
}
#endif

//
// Main event loop
//
#if defined(BOARD_V3S)
// While an update installs the radio only keeps Wi-Fi up and shows the progress: everything that
// needs internal RAM or competes with the download stops, until the restart that ends the install
static bool updModeTick()
{
  if(!updInstalling()) return(false);
  if(!updQuiet())
  {
    if(!v3sEditDirty()) prefsSave(SAVE_ALL);
    muteOn(MUTE_FORCE, true);
    currentCmd = CMD_UPDATE;
    netUpdateMode();
    updSetQuiet();
    ft8StopForUpdate();
    drawScreen();
  }
  netTickTime();
  if(updPageTick()) drawScreen();
  delay(20);
  return(true);
}
#endif

void loop()
{
  otaLoopAlive();
#if defined(BOARD_V3S)
  if(updModeTick()) return;
#endif
  uint32_t currentTime = millis();
  uint32_t loopStart = micros();
  bool needRedraw = false;

  uint32_t encCounts = consumeEncoderCounts();
  int16_t encCount = (int16_t)(encCounts & 0xFFFF);
  int16_t encCountAccel = (int16_t)(encCounts >> 16);

  ButtonTracker::State pb1st = pb1.update(digitalRead(ENCODER_PUSH_BUTTON) == LOW);

  // The real knob, before serial and web commands join in: only it restarts all Power timers
  bool knobPush = pb1st.wasClicked || pb1st.wasShortPressed || pb1st.isLongPressed;
  if(encCount || pb1st.isPressed || knobPush) powerKnob();

  // Periodically print status to serial
  remoteTickTime();
  ft8TxPoll();
  if(ft8TxRadioDown()) return;   // SI4732 is in reset for TX: no I2C access until it is restarted
  pskrPoll();

  // Set when a click comes from remote control (serial or web), not the knob
  bool remoteClick = false;

  // Receive and execute serial command
  if(Serial.available()>0)
  {
    int revent = remoteDoCommand(Serial.read());
    needRedraw |= !!(revent & REMOTE_CHANGED);
    pb1st.wasClicked |= !!(revent & REMOTE_CLICK);
    remoteClick |= !!(revent & REMOTE_CLICK);
    int direction = revent >> REMOTE_DIRECTION;
    encCount = direction? direction : encCount;
    encCountAccel = direction? direction : encCountAccel;
    if(revent & REMOTE_PREFS) prefsRequestSave(SAVE_ALL);
  }

  // Process virtual encoder/button/seek commands from Web UI on main thread
  if(webEncDelta != 0)
  {
    int16_t d = webEncDelta;
    webEncDelta = 0;
    encCount = d;
    encCountAccel = d;
  }
  if(webBtnEvent != 0)
  {
    uint8_t ev = webBtnEvent;
    webBtnEvent = 0;
#if defined(BOARD_V3S)
    if(ev == 4 || ev == 5) v3sEditExternal();   // web seek
#endif
    if(ev == 1) pb1st.wasClicked = remoteClick = true;
    else if(ev == 2) pb1st.wasShortPressed = true;
    else if(ev == 3) pb1st.isLongPressed = true;
    else if(ev == 4) { seekStop = false; needRedraw |= doSeek(1, 1); currentTime = millis(); prefsRequestSave(SAVE_CUR_BAND); }
    else if(ev == 5) { seekStop = false; needRedraw |= doSeek(-1, -1); currentTime = millis(); prefsRequestSave(SAVE_CUR_BAND); }
  }

  // A long press that was used up (saving the station) must not toggle sleep until released
  static bool longPressUsed = false;
  if(!pb1st.isLongPressed) longPressUsed = false;

#if defined(BOARD_V3S)
  // A click is a click, however it was sent
  if(pb1st.wasShortPressed) { pb1st.wasClicked = true; pb1st.wasShortPressed = false; }

  needRedraw |= v3sRestSync();
#endif

  // A knob push turns back on what a timer turned off. With the screen off a push, remote
  // ones too, only brings the screen back
  bool pushed = pb1st.wasClicked || pb1st.wasShortPressed || (pb1st.isLongPressed && !longPressUsed);
  if(pushed && !sleepOn() && (knobPush || !powerScreenOn) && powerKnobPush())
  {
    if(pb1st.isLongPressed) longPressUsed = true;
    pb1st.wasClicked = pb1st.wasShortPressed = false;
    elapsedSleep = elapsedCommand = millis();
  }

  // Block encoder rotation when in the locked sleep mode
  if(encCount && sleepOn() && sleepModeIdx==SLEEP_LOCKED) encCount = encCountAccel = 0;

  // Activate push and rotate mode (can span multiple loop iterations until the button is released)
  if (encCount && pb1st.isPressed) pushAndRotate = true;

  // If push and rotate mode is active...
  if(pushAndRotate)
  {
    // If encoder has been rotated
    if(encCount)
    {
      switch(currentCmd)
      {
#if !defined(BOARD_V3S)
        case CMD_NONE:
          // Activate frequency input mode
          currentCmd = CMD_FREQ;
          needRedraw = true;
          break;
#endif
        case CMD_FREQ:
          // Select digit
          doSelectDigit(encCount);
          needRedraw = true;
          break;
        case CMD_SEEK:
          // Normal tuning in seek mode
          needRedraw |= doTune(encCount);
          // Current frequency may have changed
          prefsRequestSave(SAVE_CUR_BAND);
          break;
      }
    }
    // Reset timeouts while push and rotate is active
    elapsedSleep = elapsedCommand = currentTime;
  }
  else
  {
    // If encoder has been rotated
    if(encCount)
    {
      switch(currentCmd)
      {
        case CMD_NONE:
#if defined(BOARD_V3S)
          // The knob only changes what has the focus: it never tunes from here
          break;
        case CMD_CONTENT:
          v3sContentTurn(encCount > 0 ? 1 : -1);
          v3sIdleLeft = 10;
          needRedraw = true;
          break;
        case CMD_SCAN:
          // Moves in the list of the stations found
          v3sScanMove(encCount);
          needRedraw = true;
          break;
#else
          // FT8/FT4 sit on a fixed dial frequency: the knob flips between the decoder views
          if(ft8GetDigitalMode() != FT8_DIG_OFF)
          {
            ft8SetViewMode(ft8GetViewMode() + (encCount > 0 ? 1 : FT8_VIEW_COUNT - 1));
            needRedraw = true;
            break;
          }
          // fall through
        case CMD_SCAN:
#endif
          // Tuning
          needRedraw |= doTune(encCountAccel);
          // Current frequency may have changed
          prefsRequestSave(SAVE_CUR_BAND);
          break;
        case CMD_FREQ:
#if defined(BOARD_V3S)
          if(v3sDigitSel)
          {
            doSelectDigit(encCount);
            needRedraw = true;
            break;
          }
#endif
          // Digit tuning
          needRedraw |= doDigit(encCount);
          // Current frequency may have changed
          prefsRequestSave(SAVE_CUR_BAND);
          break;
        case CMD_SEEK:
          // Seek mode
#if defined(BOARD_V3S)
          v3sSeek(encCount > 0 ? 1 : -1);
          v3sIdleLeft = 10;
          needRedraw = true;
#else
          needRedraw |= doSeek(encCount, encCountAccel);
#endif
          // Seek can take long time, renew the timestamp
          currentTime = millis();
          // Current frequency may have changed
          prefsRequestSave(SAVE_CUR_BAND);
          break;
#if defined(BOARD_V3S)
        case CMD_TABS:
        {
          // Move the focus ring over the elements of the screen
          v3sTabFocus = v3sFocusStep(v3sTabFocus, encCount > 0 ? 1 : -1);
          v3sKnobMoved();
          needRedraw = true;
          break;
        }
#endif
        default:
          // Side bar menus / settings
          needRedraw |= doSideBar(currentCmd, encCount, encCountAccel);
#if defined(BOARD_V3S)
          v3sEditTurned();
          // Changing mode or band takes a while: the idle time starts after it
          if(v3sTileEditing()) currentTime = millis();
          // A previewed value is only saved when pushed
          if(!v3sEditing())
#endif
          // Current settings, etc. may have changed
          prefsRequestSave(SAVE_ALL);
          break;
      }

      // Reset timeouts
      elapsedSleep = elapsedCommand = currentTime;
    }
#if defined(BOARD_V3S)
    // Hold: back, one level, nothing saved. The radio tabs are the top level. Asleep, it wakes
    else if(pb1st.isLongPressed)
    {
      if(!longPressUsed)
      {
        longPressUsed = true;
        if(sleepOn()) sleepOn(false);
        else if(currentCmd != CMD_NONE && currentCmd != CMD_TABS)
          v3sBack();
        needRedraw = true;
        elapsedSleep = elapsedCommand = currentTime = millis();
      }
    }
#else
    else if(pb1st.isLongPressed && (longPressUsed || currentCmd==CMD_STATION ||
            (!sleepOn() && (currentCmd==CMD_CALMENU || currentCmd==CMD_PPM || currentCmd==CMD_CAL || currentCmd==CMD_AUTOCAL))))
    {
      if(!longPressUsed)
      {
        // Calibration menus go one level up; the station editor saves (stays open when invalid)
        if(!calibrationBack() && stationEditSave()) currentCmd = CMD_NONE;
        longPressUsed = true;
        needRedraw = true;
        elapsedSleep = elapsedCommand = currentTime = millis();
      }
    }
    else if(pb1st.isLongPressed)
    {
      // Encoder is being LONG PRESSED: TOGGLE DISPLAY
      if(!sleepOn()) Serial.println("[SLEEP] on: long press");
      sleepOn(!sleepOn());
      // CPU sleep can take long time, renew the timestamps
      elapsedSleep = elapsedCommand = currentTime = millis();

    }
#endif
    else if(pb1st.wasClicked || pb1st.wasShortPressed)
    {
      // Encoder click or short press
      // Reset timeouts
      elapsedSleep = elapsedCommand = currentTime;

      // If in locked/unlocked sleep mode
      if(sleepOn())
      {
        // Exit sleep via a button press of any duration, so users don't need to figure out that a
        // long press is required. Unlocked sleep without a timeout keeps the click for the volume
#if defined(BOARD_V3S)
        if(true)
#else
        if(currentSleep || sleepModeIdx != SLEEP_UNLOCKED)
#endif
        {
          sleepOn(false);
          needRedraw = true;
        }
        else if(sleepModeIdx == SLEEP_UNLOCKED)
        {
          // Allow to adjust the volume in sleep mode
#if defined(BOARD_V3S)
          if(pb1st.wasClicked && currentCmd==CMD_NONE)
#else
          if(pb1st.wasShortPressed && currentCmd==CMD_NONE)
#endif
            currentCmd = CMD_VOLUME;
          else if(currentCmd==CMD_VOLUME)
            clickHandler(currentCmd, pb1st.wasShortPressed);

          needRedraw = true;
        }
      }
      else if(clickHandler(currentCmd, pb1st.wasShortPressed))
      {
        // Command handled, redraw screen
        needRedraw = true;

        // EiBi can take long time, renew the timestamps
        elapsedSleep = elapsedCommand = currentTime = millis();
      }
      else if(currentCmd != CMD_NONE)
      {
#if !defined(BOARD_V3S)
        // Deactivate modal mode (on the V3S a click never leaves: that is the hold)
        currentCmd = CMD_NONE;
        needRedraw = true;
#endif
      }
#if defined(BOARD_V3S)
      else if(!remoteClick)
      {
        // Idle: a push moves the knob to the bottom tabs. A remote click opens the menu directly
        v3sTabsFocus();
        needRedraw = true;
      }
#endif
      else if(pb1st.wasShortPressed)
      {
        // Volume shortcut (only active in VFO mode)
        currentCmd = CMD_VOLUME;
        needRedraw = true;
      }
      else
      {
        // Activate menu
        currentCmd = CMD_MENU;
        needRedraw = true;
      }
    }
  }

  // Deactivate push and rotate mode
  if(!pb1st.isPressed && pushAndRotate)
  {
    pushAndRotate = false;
    needRedraw = true;
  }

#if defined(BOARD_V3S)
  needRedraw |= v3sRestSync();
  v3sEditSync();
  if(currentCmd != CMD_FREQ) v3sDigitSel = false;
  if(v3sToastExpired()) needRedraw = true;
  needRedraw |= wifiPageTick();
  needRedraw |= updPageTick();
  // The radio controls of a decoder mode unfold under a resting knob, and fold unused
  if(!pb1st.isPressed)
  {
    int fold = v3sExpandTick(max((long)(currentTime - elapsedCommand), 0L));
    if(fold > 0) elapsedCommand = currentTime;
    needRedraw |= fold != 0;
  }

  // Unused focus returns to the last used element
  if(currentCmd == CMD_TABS && !pb1st.isPressed && (long)(currentTime - elapsedCommand) >= V3S_TABS_TIMEOUT)
  {
    uint8_t focus = v3sTabFocus;
    v3sTabsFocus();
    needRedraw |= v3sTabFocus != focus;
  }

  // A decoder stopped from elsewhere (web, serial) takes its content area with it
  if(currentCmd == CMD_CONTENT && ft8GetDigitalMode() == FT8_DIG_OFF) v3sContentDone();

  // The seek and content modes end after the same idle time as the focus
  if(currentCmd == CMD_SEEK || currentCmd == CMD_CONTENT)
  {
    long idle = max((long)(currentTime - elapsedCommand), 0L);
    if(idle >= V3S_TABS_TIMEOUT && !pb1st.isPressed)
    {
      if(currentCmd == CMD_SEEK) v3sSeekDone(); else v3sContentDone();
      elapsedCommand = currentTime;
      needRedraw = true;
    }
    else
    {
      uint8_t left = idle < V3S_TABS_TIMEOUT ? 10 - idle * 10 / V3S_TABS_TIMEOUT : 0;
      needRedraw |= left != v3sIdleLeft;
      v3sIdleLeft = left;
    }
  }

  // Volume, Tune and the values edited in place close by themselves, keeping the
  // value and counting down on their element; the focus stays there. The Mode and
  // Band lists wait longer and cancel instead
  if(currentCmd == CMD_VOLUME || currentCmd == CMD_FREQ || v3sTileEditing())
  {
    long idle = max((long)(currentTime - elapsedCommand), 0L);
    long timeout = v3sDropOpen() ? V3S_LIST_TIMEOUT : V3S_VOLUME_TIMEOUT;
    if(idle >= timeout && !pb1st.isPressed)
    {
      if(v3sTileEditing())
      {
        if(v3sDropOpen()) v3sBack(); else v3sTileConfirm();
        if(!sleepOn()) v3sTabsFocus();
      }
      else
      {
        v3sTabFocus = currentCmd == CMD_VOLUME ? V3E_VOLUME : V3E_FREQ;
        currentCmd = sleepOn() ? CMD_NONE : CMD_TABS;
      }
      elapsedCommand = currentTime;
      needRedraw = true;
    }
    else
    {
      uint8_t left = idle < timeout ? 10 - idle * 10 / timeout : 0;
      needRedraw |= left != v3sIdleLeft;
      v3sIdleLeft = left;
    }
  }
#endif

  // One NVS write after leaving the PPM menu, not one per encoder detent
  if(ssbPpmDirty && currentCmd != CMD_PPM)
  {
    ssbPpmDirty = false;
    ssbPpmSave();
  }

  // Disable commands control
  if((currentTime - elapsedCommand) > ELAPSED_COMMAND)
  {
#if defined(BOARD_V3S)
    // An editor with an unsaved value stays open until pushed or held;
    // Volume and Tune have their own, shorter timeout above
    if(currentCmd != CMD_VOLUME && currentCmd != CMD_FREQ && !v3sEditDirty() && !(currentCmd == CMD_STATION && stationEditDirty()))
#endif
    if(currentCmd != CMD_NONE && currentCmd != CMD_SEEK && currentCmd != CMD_CONTENT && currentCmd != CMD_SCAN && currentCmd != CMD_MEMORY && currentCmd != CMD_STATION && currentCmd != CMD_RENAME && currentCmd != CMD_AUTOCAL)
#if defined(BOARD_V3S)
    if(currentCmd != CMD_WIFI && currentCmd != CMD_UPDATE)
#endif
    {
      currentCmd = CMD_NONE;
      needRedraw = true;
    }

    elapsedCommand = currentTime;
  }

#if !defined(BOARD_V3S)
  // Display sleep timeout (the V3S has Power > Screen instead)
  if(currentSleep && powerScreenOn && !sleepOn() && ((currentTime - elapsedSleep) > currentSleep * 1000))
  {
    Serial.println("[SLEEP] on: timeout");
    sleepOn(true);
    // CPU sleep can take long time, renew the timestamps
    elapsedSleep = elapsedCommand = currentTime = millis();
  }
#endif

  // Tick real-time FT8 ADC waterfall & automatic 15s slot decoder
  uint32_t ft8Start = micros();
  needRedraw |= ft8TickWaterfall();
  perfAdd(PERF_FT8, micros() - ft8Start);
  needRedraw |= autoCalTick();

  if((currentTime - elapsedRSSI) > MIN_ELAPSED_RSSI_TIME)
  {
    needRedraw |= processRssiSnr();
    elapsedRSSI = currentTime;
  }

  // Periodically check received RDS information
  if((currentTime - lastRDSCheck) > RDS_CHECK_TIME)
  {
    needRedraw |= !g_si4732Busy && (currentMode == FM) && (snr >= 12) && checkRds();
    lastRDSCheck = currentTime;
  }

  // Periodically check schedule
  if((currentTime - lastScheduleCheck) > SCHEDULE_CHECK_TIME)
  {
    needRedraw |= identifyFrequency(currentFrequency + currentBFO / 1000, true);
    lastScheduleCheck = currentTime;
  }

  // Synchronize time via NTP: as soon as a sync arrives, then periodically
  if(ntpSyncArrived() || (currentTime - lastNTPCheck) > NTP_CHECK_TIME)
  {
    needRedraw |= ntpSyncTime();
    lastNTPCheck = currentTime;
  }

  // Tick preferences time, saving changes when there has
  // been no activity for a while
#if defined(BOARD_V3S)
  if(!v3sEditDirty())
#endif
  prefsTickTime();

  // Tick NETWORK time, connecting to WiFi if requested
  netTickTime();

  // Power timers, Sleep Timer and deferred Screen and Wi-Fi changes
  needRedraw |= powerTick();

#if defined(BOARD_V3S)
  // Runs a band scan asked for by the menu or the web (blocks until it ends)
  if(bandScanTick()) elapsedSleep = elapsedCommand = currentTime = millis();
#endif

  // Run clock and battery monitor
  needRedraw |= clockTickTime();
  needRedraw |= ipTickTime();
  needRedraw |= batteryTick();

  // Periodically refresh the main screen
  // This covers the case where there is nothing else triggering a refresh
  if(needRedraw) background_timer = currentTime;
  if((currentTime - background_timer) > BACKGROUND_REFRESH_TIME)
  {
    if(currentCmd == CMD_NONE || currentCmd == CMD_TABS) needRedraw = true;
    background_timer = currentTime;
  }

#if defined(BOARD_V3S)
  needRedraw |= v3sRestSync();
  // The focused element can leave the screen: stereo pilot lost, timer cancelled
  if(currentCmd == CMD_TABS && v3sFocusVisible(v3sTabFocus) != v3sTabFocus)
  {
    v3sTabFocus = v3sFocusVisible(v3sTabFocus);
    needRedraw = true;
  }
  // The hint shows only for a while after the knob was used
  // The scale keeps the frequency in full view
  bool hint = currentCmd == CMD_TABS && v3sTabFocus != V3E_SCALE &&
              (long)(currentTime - elapsedSleep) < V3S_TABS_TIMEOUT;
  needRedraw |= hint != v3sTabHint;
  v3sTabHint = hint;
#endif

  // Redraw screen if necessary
  if(needRedraw || screenshotPending()) drawScreen();
  perfAdd(PERF_LOOP, micros() - loopStart);

  // Add a small default delay in the main loop
  delay(5);
}
