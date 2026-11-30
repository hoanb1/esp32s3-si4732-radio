#ifndef WIFI_NET_H
#define WIFI_NET_H

#include <stddef.h>
#include <stdint.h>

// Wi-Fi scan, join and the saved networks (Network.cpp), shared by the LCD page and the web.
// The scan and the join run in the background from netTickTime(); nothing here blocks.

#define WIFI_SLOTS     8
#define WIFI_SCAN_MAX 16

struct WifiAp
{
  char ssid[33];
  int32_t rssi;
  int32_t ch;
  bool enc;
};

void netScanStart();                // no-op while one is running
bool netScanBusy();
bool netScanFailed();               // the last one
uint32_t netScanDoneAt();           // millis() of the last result, 0 = none yet
int netScanCount();
const WifiAp &netScanAp(int i);     // strongest first

enum { WIFI_JOIN_IDLE, WIFI_JOIN_BUSY, WIFI_JOIN_OK, WIFI_JOIN_PASSWORD, WIFI_JOIN_NOT_FOUND, WIFI_JOIN_TIMEOUT };

// Connects to a network and saves it once that worked; a failure goes back to the previous one
void netJoinStart(const char *ssid, const char *password);
uint8_t netJoinState();

int netSavedList(char names[WIFI_SLOTS][33]);                  // non-empty slots, in slot order
bool netSavedPassword(const char *ssid, char *pass, size_t n); // false: not saved
void netForget(const char *ssid);

#endif // WIFI_NET_H
