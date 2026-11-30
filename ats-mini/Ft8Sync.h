#ifndef FT8_SYNC_H
#define FT8_SYNC_H

#include <Arduino.h>

class AsyncWebServer;

// FT8/FT4 slot grid taken from the decodes, so the decoder and the transmitter also work without
// network time. The grid is the clock plus a correction: empty slots rotate it by a quarter slot
// until stations decode, then the median DT of each slot steers it.

enum Ft8SyncState { FT8_SYNC_SCAN, FT8_SYNC_LOCK, FT8_SYNC_NTP };

// The clock with the slot correction: use for slot boundaries only, not for showing the time
void ft8GetSlotTime(uint8_t *h, uint8_t *m, uint8_t *s, uint16_t *ms = NULL);
void ft8SyncPoll();                  // main loop
void ft8SyncReset();                 // the clock was set: the correction no longer applies
uint8_t ft8SyncGen();                // changes with the grid; take it when a capture starts
// A live decode of a capture taken at generation gen: how many messages, and their DT
void ft8SyncSlotDone(bool ft4, uint8_t gen, int decodes, const float *dt, int dtCount);
Ft8SyncState ft8SyncState();
const char *ft8SyncText(char *buf, size_t len);   // "Sync +0.1", "Scan -3.8", "NTP +0.0"
void ft8SyncRegisterWeb(AsyncWebServer &server);  // /api/ft8sync

#endif
