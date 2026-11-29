#include "Common.h"
#include "Storage.h"
#include "Themes.h"
#include "Utils.h"
#include "Menu.h"
#include "Draw.h"
#include "Ft8Tx.h"
#include "About.h"
#include "V3sUi.h"
#include <LittleFS.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <qrcode.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>

#ifdef BOARD_V3S
#define BOARD_NAME "V3S ESP32-S3"
#else
#define BOARD_NAME "Classic ESP32"
#endif
#define RADIO_CHIP "Si4732"

static const char *const features[] =
{
  "RX AM / FM / SSB / CW",
  "FT8 / FT4 decode",
  "PSK Reporter upload",
  "Auto Cal (PPM)",
#if HAS_TX
  "FT8 / WSPR transmit (Si5351)",
#endif
#ifdef BOARD_V3S
  "Update over Wi-Fi (OTA)",
#endif
};

// 14x14 row icons
enum AboutIcon { ICON_CHIP, ICON_CLOCK, ICON_PIN, ICON_WIFI, ICON_CHECK, ICON_LINK, ICON_USER };

static void drawIcon(AboutIcon icon, int x, int y)
{
  uint16_t c = TH.text_muted;
  switch(icon)
  {
    case ICON_CHIP:
      spr.drawRect(x + 3, y + 3, 9, 9, c);
      spr.fillRect(x + 6, y + 6, 3, 3, c);
      for(int i = 5 ; i <= 9 ; i += 4)
      {
        spr.drawFastVLine(x + i, y, 3, c);
        spr.drawFastVLine(x + i, y + 12, 3, c);
        spr.drawFastHLine(x, y + i, 3, c);
        spr.drawFastHLine(x + 12, y + i, 3, c);
      }
      break;
    case ICON_CLOCK:
      spr.drawCircle(x + 7, y + 7, 7, c);
      spr.drawFastVLine(x + 7, y + 3, 5, c);
      spr.drawFastHLine(x + 7, y + 7, 4, c);
      break;
    case ICON_PIN:
      spr.fillCircle(x + 7, y + 5, 5, c);
      spr.fillTriangle(x + 3, y + 8, x + 11, y + 8, x + 7, y + 14, c);
      spr.fillCircle(x + 7, y + 5, 2, TH.bg);
      break;
    case ICON_WIFI:
      for(int i = 0 ; i < 4 ; i++)
        spr.fillRect(x + i * 4, y + 10 - i * 3, 3, 4 + i * 3, c);
      break;
    case ICON_CHECK:
      spr.drawLine(x + 2, y + 7, x + 6, y + 11, c);
      spr.drawLine(x + 2, y + 8, x + 6, y + 12, c);
      spr.drawLine(x + 6, y + 11, x + 13, y + 3, c);
      spr.drawLine(x + 6, y + 12, x + 13, y + 4, c);
      break;
    case ICON_LINK:
      spr.drawRoundRect(x, y + 4, 9, 7, 3, c);
      spr.drawRoundRect(x + 6, y + 4, 9, 7, 3, c);
      break;
    case ICON_USER:
      spr.fillCircle(x + 7, y + 4, 3, c);
      spr.fillRoundRect(x + 2, y + 9, 11, 6, 3, c);
      break;
  }
}

static void drawRow(int y, AboutIcon icon, const char *text)
{
  drawIcon(icon, 2, y);
  spr.drawString(text, 24, y, 2);
}

static void displayQRCode(esp_qrcode_handle_t qrcode)
{
  int size = esp_qrcode_get_size(qrcode);

  for(int y = 0 ; y < size ; y++)
    for(int x = 0 ; x < size ; x++)
      if(esp_qrcode_get_module(qrcode, x, y))
        spr.fillRect(2 + x * 4, 170 - 2 - size * 4 + y * 4, 4, 4, TH.text);
}

static void drawAboutCommon(uint8_t arrow)
{
#if defined(BOARD_V3S)
  // Page number and dots (the pages use the full height, so no footer)
  char page[8];
  snprintf(page, sizeof(page), "%d/6", doAbout(0) + 1);
  spr.setTextDatum(TR_DATUM);
  spr.setTextColor(TH.text_muted);
  spr.drawString(page, 316, 2, 2);
  for(int i = 0 ; i < 6 ; i++)
    spr.fillCircle(256 + i * 11, 28, i == doAbout(0) ? 4 : 2, i == doAbout(0) ? V3C_LIME : TH.text_muted);
#else
  if(arrow & 3) spr.fillRect(282, 11, 22, 3, TH.text_muted);
  if(arrow & 2) spr.fillTriangle(279, 12, 285, 8, 285, 16, TH.text_muted);
  if(arrow & 1) spr.fillTriangle(307, 12, 301, 8, 301, 16, TH.text_muted);
#endif

  spr.setTextDatum(TL_DATUM);
  spr.setTextColor(TH.text_muted);
  char title[32];
  snprintf(title, sizeof(title), RECEIVER_NAME " v%d.%02d", VER_APP / 100, VER_APP % 100);
  spr.drawString(title, 0, 0, 4);
  spr.setTextColor(TH.text);
  spr.drawString(RECEIVER_DESC, 2, 25, 2);
}

//
// Show HELP screen
//
void drawAboutHelp(uint8_t arrow)
{
  drawAboutCommon(arrow);
  esp_qrcode_config_t qrcode_config = ESP_QRCODE_CONFIG_DEFAULT();
  qrcode_config.display_func = displayQRCode;
  esp_qrcode_generate(&qrcode_config, MANUAL_URL);
  spr.drawString("Scan the QR code to read", 130, 70 + 16 * -1, 2);
  spr.drawString("the User Manual.", 130, 70 + 16 * 0, 2);
  spr.drawString("Click the encoder button", 130, 70 + 16 * 1, 2);
  spr.drawString("to continue.", 130, 70 + 16 * 2, 2);
  if(arrow)
  {
    spr.drawString("Rotate the encoder to see", 130, 70 + 16 * 3, 2);
    spr.drawString("the next page.", 130, 70 + 16 * 4, 2);
  }
  else
  {
    spr.drawString("To see this screen again,", 130, 70 + 16 * 4, 2);
#if defined(BOARD_V3S)
    spr.drawString("go to Menu->System->About.", 130, 70 + 16 * 5, 2);
#else
    spr.drawString("go to Menu->Settings->About.", 130, 70 + 16 * 5, 2);
#endif
  }
}

//
// Show SYSTEM screen
//
static void drawAboutSystem(uint8_t arrow)
{
  drawAboutCommon(arrow);

  char text[100];
  sprintf(
    text,
    "CPU: %s r%i, %lu MHz",
    ESP.getChipModel(),
    ESP.getChipRevision(),
    ESP.getCpuFreqMHz()
  );
  spr.drawString(text, 2, 70 + 16 * -1, 2);

  sprintf(
    text,
    "FLASH: %luM, %luk (%luk), FS %luk (%luk)",
    ESP.getFlashChipSize() / (1024U * 1024U),
    ESP.getFreeSketchSpace() / 1024U,
    (ESP.getFreeSketchSpace() - ESP.getSketchSize()) / 1024U,
    (unsigned long)LittleFS.totalBytes() / 1024U,
    (unsigned long)(LittleFS.totalBytes() - LittleFS.usedBytes()) / 1024U
  );
  spr.drawString(text, 2, 70 + 16 * 0, 2);

  nvs_stats_t nvs_stats;
  nvs_get_stats(STORAGE_PARTITION, &nvs_stats);
  sprintf(
    text,
    "NVS: TOTAL %u, USED %u, FREE %u",
    nvs_stats.total_entries,
    nvs_stats.used_entries,
    nvs_stats.free_entries
  );
  spr.drawString(text, 2, 70 + 16 * 1, 2);

  sprintf(
    text,
    "MEM: HEAP %luk (%luk), PSRAM %luk (%luk)",
    ESP.getHeapSize()/1024U, ESP.getFreeHeap()/1024U,
    ESP.getPsramSize()/1024U, ESP.getFreePsram()/1024U
  );
  spr.drawString(text, 2, 70 + 16 * 2, 2);

  sprintf(
    text,
    "Display ID: %08lX, STAT: %02X%08lX",
    tft.readcommand32(ST7789_RDDID, 1),
    tft.readcommand8(ST7789_RDDST, 1),
    tft.readcommand32(ST7789_RDDST, 2)
  );
  spr.drawString(text, 2, 70 + 16 * 3, 2);

  char *ip = getWiFiIPAddress();
  sprintf(text, "WiFi MAC: %s%s%s", getMACAddress(), *ip ? ", IP: " : "", *ip ? ip : "");
  spr.drawString(text, 2, 70 + 16 * 4, 2);

  for(int i=0 ; i<8 ; i++)
  {
    uint16_t rgb = (i&1? 0x001F:0) | (i&2? 0x07E0:0) | (i&4? 0xF800:0);
    spr.fillRect(i*40, 160, 40, 20, rgb);
  }
}

//
// Show INFO screen
//
static void drawAboutInfo(uint8_t arrow)
{
  drawAboutCommon(arrow);

  char text[48];
  drawRow(54, ICON_CHIP, BOARD_NAME ", " RADIO_CHIP);

  snprintf(text, sizeof(text), "Build %s", getBuildInfo());
  drawRow(76, ICON_CLOCK, text);

  const char *call = ft8TxCallsign();
  const char *grid = ft8TxGrid();
  if(*call || *grid)
    snprintf(text, sizeof(text), "%s  %s", call, grid);
  else
    snprintf(text, sizeof(text), "Station not set");
  drawRow(98, ICON_PIN, text);

  const char *ip = getWiFiIPAddress();
  drawRow(120, ICON_WIFI, *ip ? ip : "No network");

  drawRow(142, ICON_LINK, FORK_URL + 8); // without "https://" to fit
}

//
// Show SOURCE CODE screen
//
static void drawAboutSource(uint8_t arrow)
{
  drawAboutCommon(arrow);
  esp_qrcode_config_t qrcode_config = ESP_QRCODE_CONFIG_DEFAULT();
  qrcode_config.display_func = displayQRCode;
  esp_qrcode_generate(&qrcode_config, FORK_URL);
  drawIcon(ICON_LINK, 130, 60);
  spr.drawString("Source code", 152, 60, 2);
  spr.drawString("github.com/hoanb1/", 130, 90, 2);
  spr.drawString("amberwave", 130, 106, 2);
  spr.drawString("Scan to open", 130, 138, 2);
}

//
// Show FEATURES screen
//
static void drawAboutFeatures(uint8_t arrow)
{
  drawAboutCommon(arrow);
  for(int i = 0 ; i < (int)ITEM_COUNT(features) ; i++)
    drawRow(48 + i * 19, ICON_CHECK, features[i]);
}

//
// Show CREDITS screen
//
static void drawAboutCredits(uint8_t arrow)
{
  drawAboutCommon(arrow);
  // URLs without "https://" to fit the screen
  drawRow(46, ICON_LINK, "Based on ATS-Mini:");
  drawRow(64, ICON_LINK, "github.com/esp32-si4732/ats-mini");
  drawRow(82, ICON_LINK, "FT8: ft8_lib by Karlis Goba");
  drawRow(102, ICON_USER, AUTHORS_LINE1);
  spr.drawString(AUTHORS_LINE2, 24, 118, 2);
  spr.drawString(AUTHORS_LINE3, 24, 134, 2);
  spr.drawString(AUTHORS_LINE4, 24, 150, 2);
}

//
// Draw ABOUT screens
//
void drawAbout()
{
  switch(doAbout(0))
  {
    case 0: drawAboutInfo(1); break;
    case 1: drawAboutSource(3); break;
    case 2: drawAboutFeatures(3); break;
    case 3: drawAboutCredits(3); break;
    case 4: drawAboutHelp(3); break;
    case 5: drawAboutSystem(2); break;
    default: break;
  }
}

//
// GET /api/about for the web page
//
void aboutRegisterWeb(AsyncWebServer &server)
{
  server.on("/api/about", HTTP_GET, [] (AsyncWebServerRequest *request) {
    String ip;   // left empty for remote visitors
    if(!webIsRemote(request)) ip = (WiFi.status() == WL_CONNECTED ? WiFi.localIP() : WiFi.softAPIP()).toString();
    char json[512];
    // Call and grid are validated on save: no characters that need JSON escapes
    int len = snprintf(json, sizeof(json),
      "{\"name\":\"" RECEIVER_NAME "\",\"version\":\"%d.%02d\",\"build\":\"%s\","
      "\"board\":\"" BOARD_NAME "\",\"chip\":\"" RADIO_CHIP "\","
      "\"call\":\"%s\",\"grid\":\"%s\",\"ip\":\"%s\",\"features\":[",
      VER_APP / 100, VER_APP % 100, getBuildInfo(), ft8TxCallsign(), ft8TxGrid(), ip.c_str());
    String out;
    out.reserve(len + 200);
    out = json;
    for(int i = 0 ; i < (int)ITEM_COUNT(features) ; i++)
    {
      if(i) out += ',';
      out += '"';
      out += features[i];
      out += '"';
    }
    out += "]}";
    request->send(200, "application/json", out);
  });
}
