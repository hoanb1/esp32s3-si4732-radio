#ifndef COMMON_H
#define COMMON_H

#include <stdint.h>
#include <TFT_eSPI.h>
#include <SI4735-fixed.h>
#include "WebLog.h"
#include "Limits.h"

// Serial output is also streamed to the web log card (see WebLog.h)
#undef Serial
#define Serial LogSerial

#define RECEIVER_DESC  "ESP32-SI4732 Receiver"
#define RECEIVER_NAME  "Amberwave"
#define FORK_URL       "https://github.com/hoanb1/amberwave"
#define MANUAL_URL     "https://esp32-si4732.github.io/ats-mini/manual.html"
#define AUTHORS_LINE1  "Authors: PU2CLR (Ricardo Caratti),"
#define AUTHORS_LINE2  "Volos Projects, Ralph Xavier, Sunnygold,"
#define AUTHORS_LINE3  "Goshante, G8PTN (Dave), R9UCL (Max Arnold),"
#define AUTHORS_LINE4  "Marat Fayzullin"

#define VER_APP        241  // Firmware version
#define VER_SETTINGS   76   // Settings version
#define VER_MEMORIES   76   // Memories version
#define VER_BANDS      76   // Bands version

// Modes
#define FM            0
#define LSB           1
#define USB           2
#define AM            3

// RDS Modes
#define RDS_PS        0b00000001  // Station name
#define RDS_CT        0b00000010  // Time
#define RDS_PI        0b00000100  // PI code
#define RDS_RT        0b00001000  // Radio text
#define RDS_PT        0b00010000  // Program type
#define RDS_RBDS      0b00100000  // Use US PTYs

// Sleep modes
#define SLEEP_LOCKED   0 // Lock the encoder
#define SLEEP_UNLOCKED 1 // Do not lock the encoder
#define SLEEP_LIGHT    2 // ESP32 light sleep

// Pins and board features
#include "Board.h"

// Compute number of items in an array
#define ITEM_COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define LAST_ITEM(array)  (ITEM_COUNT(array) - 1)

// BFO and SSB offset limits (MAX_BFO + MAX_CAL <= 16000)
#define MAX_BFO       14000  // Maximum range for currentBFO = +/- MAX_BFO
#define MAX_CAL       2000   // Maximum range for the USB/LSB offsets = +/- MAX_CAL

// Network connection modes
#define NET_OFF        0 // Do not connect to the network
#define NET_AP_ONLY    1 // Create access point, do not connect to network
#define NET_AP_CONNECT 2 // Create access point, connect to a network normally, if possible
#define NET_SYNC       4 // Connect to sync time, then disconnect

//
// Data Types
//

typedef struct
{
  const char *bandName;   // Band description
  uint8_t bandType;       // Band type (FM, MW, or SW)
  uint8_t bandMode;       // Band mode (FM, AM, LSB, or USB)
  uint16_t minimumFreq;   // Minimum frequency of the band
  uint16_t maximumFreq;   // Maximum frequency of the band
  uint16_t currentFreq;   // Default frequency or current frequency
  uint8_t spacingKhz;     // AM channel spacing, for the chip seek and the band scan
  int8_t bandwidthIdx;    // Index of the table bandwidthFM, bandwidthAM or bandwidthSSB;
} Band;

typedef struct __attribute__((packed))
{
  uint32_t freq;          // Frequency (Hz)
  uint8_t  band;          // Band
  uint8_t  mode;          // Modulation
  char     name[10];      // Name
} Memory;

typedef struct
{
  uint16_t freq;          // Frequency
  const char *name;       // Frequency name
} NamedFreq;

typedef struct
{
  int8_t offset;          // UTC offset in 15 minute intervals
  const char *desc;       // Short description
  const char *city;       // City name
} UTCOffset;

typedef struct
{
  // From https://www.skyworksinc.com/-/media/Skyworks/SL/documents/public/application-notes/AN332.pdf
  // Property 0x1100. FM_DEEMPHASIS
  uint8_t value;
  const char* desc;
} FMRegion;

//
// Global Variables
//

extern SI4735_fixed rx;
extern TFT_eSprite spr;
extern TFT_eSPI tft;

extern bool pushAndRotate;
extern bool seekStop;
extern volatile bool g_si4732Busy;
extern volatile int16_t webEncDelta;
extern volatile uint8_t webBtnEvent;
extern uint8_t rssi;
extern uint8_t snr;

extern uint8_t volume;
extern uint8_t currentSquelch;
extern uint16_t currentFrequency;
extern int16_t currentBFO;
extern uint8_t currentMode;
extern uint16_t currentCmd;
extern uint16_t currentBrt;
extern uint16_t currentSleep;
extern uint8_t sleepModeIdx;
extern bool zoomMenu;
extern int8_t scrollDirection;
extern uint8_t utcOffsetIdx;
extern uint8_t uiLayoutIdx;

extern int8_t FmAgcIdx;
extern int8_t AmAgcIdx;
extern int8_t SsbAgcIdx;
extern int8_t AmAvcIdx;
extern int8_t SsbAvcIdx;
extern int8_t AmSoftMuteIdx;
extern int8_t SsbSoftMuteIdx;
extern uint8_t rdsModeIdx;
extern uint8_t wifiModeIdx;
extern uint8_t FmRegionIdx;

extern int8_t agcIdx;
extern int8_t agcNdx;
extern int8_t softMuteMaxAttIdx;
extern uint8_t disableAgc;


static inline bool isSSB() { return(currentMode>FM && currentMode<AM); }

void useBand(const Band *band);
bool updateBFO(int newBFO, bool wrap = true);
bool doSeek(int16_t enc, int16_t enca);
bool clickFreq(bool shortPress);
uint8_t doAbout(int16_t enc);
bool checkStopSeeking();

// Battery.c
float batteryMonitor();
bool batteryTick();
bool drawBattery(int x, int y);
int batteryPercent();   // V3S, -1 while on external power
bool ft8AdcOwnsAdc1();

// Scan.c
void scanRun(uint16_t centerFreq, uint16_t step);
float scanGetRSSI(uint16_t freq);
float scanGetSNR(uint16_t freq);

// Station.c
const char *getStationName();
const char *getRadioText();
const char *getProgramInfo();
const char *getRdsTime();
uint16_t getRdsPiCode();
void clearStationInfo();
bool checkRds();
bool identifyFrequency(uint16_t freq, bool periodic = false);

// Network.cpp
int8_t getWiFiStatus();
char *getWiFiIPAddress();
void netInit(uint8_t netMode, bool showStatus = true);
void netStop();
int netWebClients();   // open web pages
void netTuneHz(uint32_t hz);   // loop task: tune as the web page does
bool ntpIsAvailable();
uint32_t ntpSyncCount();       // SNTP updates received since boot
extern int16_t ssbPpmCal10;
extern bool ssbPpmDirty;
void applySSBBfo();
extern int16_t usbOffsetHz;  // Added to the BFO in USB
extern int16_t lsbOffsetHz;  // Added to the BFO in LSB
int ssbOffsetHz();           // Offset of the current sideband, 0 outside SSB
void setSsbOffset(bool lsb, int hz);
void rxSetFrequency(uint16_t khz);
uint16_t rxGetFrequency();
uint16_t rxTunedKhz();   // dial kHz from the last status read, no I2C
void ssbPpmLoad();
void ssbPpmSave();
bool ntpSyncTime();
bool ntpSyncArrived();   // once after each SNTP sync: show it without waiting

void netRequestConnect();
void netTickTime();
void netUpdateMode();   // an install starts: close the live pages
class AsyncWebServerRequest;
bool webIsRemote(AsyncWebServerRequest *request);      // came through the public address
bool webAdminAllowed(AsyncWebServerRequest *request);  // may update the firmware
void webAdminRefuse(AsyncWebServerRequest *request);


// Remote.c
#define REMOTE_CHANGED   1
#define REMOTE_CLICK     2
#define REMOTE_PREFS     4
#define REMOTE_DIRECTION 8
void remoteTickTime();
int remoteDoCommand(char key);
char readSerialChar();

#endif // COMMON_H
