#include "Common.h"
#include "Storage.h"
#include "Layout-FT8.h"
#include "Options.h"
#include "BtAudio.h"

#include <Preferences.h>
#include <ESPAsyncWebServer.h>

static bool optLog = true, optHiRes = true, optWebWf = true;
static bool optBt = false;
static char optBtName[32] = "";
static volatile int8_t reqLog = -1, reqHiRes = -1, reqWebWf = -1, reqBt = -1;   // -1 none, else the new value
static char reqBtName[32];
static volatile bool reqBtNameNew = false;

static void optionsSave() {
  Preferences p;
  if (!p.begin("options", false, STORAGE_PARTITION)) return;
  p.putBool("log", optLog);
  p.putBool("hires", optHiRes);
  p.putBool("webwf", optWebWf);
  p.putBool("bt", optBt);
  p.putString("btname", optBtName);
  p.end();
}

// Speaker names go into the JSON and the serial log: drop the characters that would break them
static void sanitizeName(char *s) {
  for (char *c = s; *c; c++)
    if (*c == '"' || *c == '\\' || (uint8_t)*c < 0x20) *c = '_';
}

void optionsLoad() {
  Preferences p;
  if (p.begin("options", true, STORAGE_PARTITION)) {
    optLog = p.getBool("log", true);
    optHiRes = p.getBool("hires", true);
    optWebWf = p.getBool("webwf", true);
    optBt = ATS_BT_SPEAKER && p.getBool("bt", false);
    p.getString("btname", optBtName, sizeof(optBtName));
    p.end();
  }
  webLogSetEnabled(optLog && !ATS_BT_SPEAKER);   // the speaker build has no web page to show it
  ft8SetHiResEnabled(optHiRes && optWebWf);
  if (ATS_BT_SPEAKER) {   // the speaker build: WiFi cannot run beside it, so the speaker starts at power-on
    optBt = true;
    if (!optBtName[0]) strlcpy(optBtName, ATS_BT_SPEAKER_NAME, sizeof(optBtName));
  }
  if (optBt) btAudioSetEnabled(true, optBtName);
}

void optionsApply() {
  bool changed = false, btSwitch = false;
  int8_t r;
  if ((r = reqLog) >= 0) { reqLog = -1; optLog = r; changed = true; }
  if ((r = reqHiRes) >= 0) { reqHiRes = -1; optHiRes = r; changed = true; }
  if ((r = reqWebWf) >= 0) { reqWebWf = -1; optWebWf = r; changed = true; }
  if ((r = reqBt) >= 0) { reqBt = -1; btSwitch = ATS_BT_SPEAKER && (r == 1) != optBt; optBt = ATS_BT_SPEAKER && r == 1; changed = true; }
  if (reqBtNameNew) { reqBtNameNew = false; strlcpy(optBtName, reqBtName, sizeof(optBtName)); changed = true; }
  if (!changed) return;
  webLogSetEnabled(optLog);
  ft8SetHiResEnabled(optHiRes && optWebWf);
  optionsSave();
  if (btSwitch && optBt) {
    netStop();                              // WiFi and the speaker link share the radio: WiFi goes off
    btAudioSetEnabled(true, optBtName);
  } else if (btSwitch) {
    btAudioSetEnabled(false, "");
    netInit(wifiModeIdx);                   // back to WiFi
  } else if (optBt) {
    btAudioSetEnabled(true, optBtName);     // a new name: used for the next search
  }
  Serial.printf("[OPT] log %s, hi-res waterfall %s, web waterfall %s, speaker %s (8-bit heap %u)\r\n",
                optLog ? "on" : "off", optHiRes ? "on" : "off", optWebWf ? "on" : "off",
                optBt ? optBtName : "off", (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT));
}

bool optionWebWaterfall() {
  return optWebWf;
}

bool optionBluetooth() {
  return optBt;
}

static String optionsJson() {
  char b[320];
  snprintf(b, sizeof(b),
           "{\"log\":%s,\"hires\":%s,\"webwf\":%s,\"bt\":%s,\"btbuilt\":%s,\"btname\":\"%s\",\"btstate\":\"%s\","
           "\"heap\":%u,\"largest\":%u,\"heap_min\":%u}",
           (reqLog >= 0 ? reqLog : optLog) ? "true" : "false", (reqHiRes >= 0 ? reqHiRes : optHiRes) ? "true" : "false",
           (reqWebWf >= 0 ? reqWebWf : optWebWf) ? "true" : "false", (reqBt >= 0 ? reqBt : optBt) ? "true" : "false",
           ATS_BT_SPEAKER ? "true" : "false", optBtName, btAudioState(),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
           (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT));
  return String(b);
}

void optionsRegisterWeb(AsyncWebServer &server) {
  // POST key=log|hires|webwf|bt&on=0|1 ; POST key=btname&value=NAME ; GET returns the options and the heap
  server.on("/api/options", HTTP_ANY, [] (AsyncWebServerRequest *request) {
    if (request->hasParam("key", true)) {
      String key = request->getParam("key", true)->value();
      if (key == "btname" && request->hasParam("value", true)) {
        strlcpy(reqBtName, request->getParam("value", true)->value().c_str(), sizeof(reqBtName));
        sanitizeName(reqBtName);
        reqBtNameNew = true;
      } else if (request->hasParam("on", true)) {
        int8_t on = request->getParam("on", true)->value() == "1" ? 1 : 0;
        if (key == "log") reqLog = on;
        else if (key == "hires") reqHiRes = on;
        else if (key == "webwf") reqWebWf = on;
        else if (key == "bt") reqBt = on;
      }
    }
    request->send(200, "application/json", optionsJson());
  });
}
