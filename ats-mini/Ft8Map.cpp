#include "Ft8Map.h"
#include "Common.h"
#include "Draw.h"
#include "Themes.h"
#include "Ft8Tx.h"
#include "Ft8MapBits.h"
#ifdef BOARD_V3S
#include "V3sUi.h"
#endif
#include <math.h>

#ifdef BOARD_V3S
#define MAP_STATIONS 64
#else
#define MAP_STATIONS 32
#endif
#define MAP_KEEP_MS  (15UL * 60000UL)   // a station leaves the map this long after it was last heard

// Colours come from the current theme only
#ifdef BOARD_V3S
#define MAP_SEA    V3C_BG
#define MAP_LAND   V3C_BAR_BG
#define MAP_COAST  V3C_TICK
#define MAP_BORDER V3C_LINE
#define MAP_TEXT   V3C_TEXT
#define MAP_HOME   V3C_ACCENT2
#define MAP_PATH   V3C_ACCENT
#define MAP_OLD    V3C_MUTED
#define MAP_GOOD   V3C_GOOD
#define MAP_MEDIUM V3C_WARN
#define MAP_WEAK   V3C_BAD
#else
#define MAP_SEA    TH.bg
#define MAP_LAND   TH.smeter_bar_empty
#define MAP_COAST  TH.text_muted
#define MAP_BORDER TH.box_border
#define MAP_TEXT   TH.text
#define MAP_HOME   TH.scan_snr
#define MAP_PATH   TH.scale_line
#define MAP_OLD    TH.text_muted
#define MAP_GOOD   TH.smeter_bar
#define MAP_MEDIUM TH.batt_icon
#define MAP_WEAK   TH.text_warn
#endif

// Half way to the background, for stations heard some minutes ago
static uint16_t mapDim(uint16_t color) {
  return ((color & 0xF7DE) >> 1) + ((MAP_SEA & 0xF7DE) >> 1);
}

struct MapStation {
  char call[12];
  float lat, lon;
  uint32_t heardMs;
  int8_t snr;
};

static MapStation stations[MAP_STATIONS];
static uint8_t stationCount = 0;

// Centre of a 4 or 6 character Maidenhead square
static bool gridPos(const char *g, float *lat, float *lon) {
  size_t n = strlen(g);
  if (n != 4 && n != 6) return false;
  int a = toupper((unsigned char)g[0]) - 'A', b = toupper((unsigned char)g[1]) - 'A';
  if (a < 0 || a > 17 || b < 0 || b > 17 || !isdigit((unsigned char)g[2]) || !isdigit((unsigned char)g[3])) return false;
  *lon = a * 20 + (g[2] - '0') * 2 - 180;
  *lat = b * 10 + (g[3] - '0') - 90;
  if (n == 6) {
    int c = toupper((unsigned char)g[4]) - 'A', d = toupper((unsigned char)g[5]) - 'A';
    if (c < 0 || c > 23 || d < 0 || d > 23) return false;
    *lon += (c + 0.5f) / 12.0f;
    *lat += (d + 0.5f) / 24.0f;
  } else {
    *lon += 1.0f;
    *lat += 0.5f;
  }
  return true;
}

static bool isCall(const char *s) {
  size_t n = strlen(s);
  if (n < 3 || n > 11) return false;
  bool digit = false, alpha = false;
  for (; *s; s++) {
    if (isdigit((unsigned char)*s)) digit = true;
    else if (isalpha((unsigned char)*s)) alpha = true;
    else if (*s != '/') return false;
  }
  return digit && alpha;
}

void ft8MapAdd(const char *msg, int snr) {
  char buf[40];
  strlcpy(buf, msg, sizeof(buf));
  char *tok[6];
  uint8_t n = 0;
  for (char *p = strtok(buf, " <>"); p && n < 6; p = strtok(NULL, " <>")) tok[n++] = p;
  if (n < 2) return;

  // "CQ [DX|POTA|...] CALL [GRID]" or "TO FROM [R] [GRID|report]": the sender and, if sent, its grid
  float lat = 0, lon = 0;
  bool hasGrid = n >= 3 && strcmp(tok[n - 1], "RR73") && gridPos(tok[n - 1], &lat, &lon);
  uint8_t ci = 1;
  if (!strcmp(tok[0], "CQ") && n > 2 && !isCall(tok[1])) ci = 2;
  const char *call = tok[ci];
  if (!isCall(call) || !strcmp(call, ft8TxCallsign())) return;

  int slot = -1;
  for (int i = 0; i < stationCount; i++)
    if (!strcmp(stations[i].call, call)) { slot = i; break; }
  if (slot < 0) {
    if (!hasGrid) return;
    if (stationCount < MAP_STATIONS) {
      slot = stationCount++;
    } else {
      slot = 0;   // table full: replace the station heard longest ago
      for (int i = 1; i < MAP_STATIONS; i++)
        if (millis() - stations[i].heardMs > millis() - stations[slot].heardMs) slot = i;
    }
    strlcpy(stations[slot].call, call, sizeof(stations[slot].call));
  }
  if (hasGrid) {
    stations[slot].lat = lat;
    stations[slot].lon = lon;
  }
  stations[slot].heardMs = millis();
  stations[slot].snr = (int8_t)constrain(snr, -127, 127);
}

void ft8MapClear() {
  stationCount = 0;
}

int ft8MapHeight() {
  return FT8MAP_H;
}

// Screen position; the map is scrolled so that longitude centerLon is in the middle
static int mapX(float lon, float centerLon) {
  int x = (int)lroundf((lon - centerLon) * (FT8MAP_W / 360.0f)) + FT8MAP_W / 2;
  return ((x % FT8MAP_W) + FT8MAP_W) % FT8MAP_W;
}

static int mapH = FT8MAP_H;   // Rows on screen: the stored map is scaled to them

static int mapY(float lat, int y0) {
  int y = (int)((FT8MAP_NORTH - lat) * (mapH / (FT8MAP_NORTH - FT8MAP_SOUTH)));
  return y0 + constrain(y, 0, mapH - 1);
}

static void drawLand(int y0, float centerLon) {
  const uint16_t pixel[4] = { MAP_SEA, MAP_LAND, MAP_COAST, MAP_BORDER };
  // Source column shown at screen x = 0
  int shift = ((int)lroundf(centerLon * (FT8MAP_W / 360.0f)) % FT8MAP_W + FT8MAP_W) % FT8MAP_W;
  spr.fillRect(0, y0, FT8MAP_W, mapH, MAP_SEA);
  for (int y = 0; y < mapH; y++) {
#ifndef BOARD_V3S
    int yb = y0 + y - sprBandY;
    if (yb < 0 || yb >= SPR_BAND_H) continue;
#endif
    // The stored rows this one stands for: a shrunk map must not lose its coast lines
    int from = y * FT8MAP_H / mapH, to = max(from + 1, (y + 1) * FT8MAP_H / mapH);
    int start = 0, last = 0;
    for (int x = 0; x <= FT8MAP_W; x++) {
      int v = 0;
      if (x < FT8MAP_W) {
        int sx = x + shift;
        if (sx >= FT8MAP_W) sx -= FT8MAP_W;
        for (int r = from; r < to; r++) {
          const uint8_t *row = FT8MAP_BITS + r * (FT8MAP_W / 4);
          v = max(v, (pgm_read_byte(row + (sx >> 2)) >> ((sx & 3) * 2)) & 3);
        }
      }
      if (v != last || x == FT8MAP_W) {
        if (last) spr.drawFastHLine(start, y0 + y, x - start, pixel[last]);
        start = x;
        last = v;
      }
    }
  }
}

// Great circle from a to b, drawn as short straight pieces
static void drawPath(float lat1, float lon1, float lat2, float lon2, int y0, float centerLon) {
  const float R = (float)(M_PI / 180.0);
  float a[3] = { cosf(lat1 * R) * cosf(lon1 * R), cosf(lat1 * R) * sinf(lon1 * R), sinf(lat1 * R) };
  float b[3] = { cosf(lat2 * R) * cosf(lon2 * R), cosf(lat2 * R) * sinf(lon2 * R), sinf(lat2 * R) };
  float d = acosf(constrain(a[0] * b[0] + a[1] * b[1] + a[2] * b[2], -1.0f, 1.0f));
  if (d < 0.02f || d > 3.12f) return;
  int px = 0, py = 0;
  for (int i = 0; i <= 32; i++) {
    float t = i / 32.0f, s = sinf((1 - t) * d) / sinf(d), e = sinf(t * d) / sinf(d);
    float v[3] = { s * a[0] + e * b[0], s * a[1] + e * b[1], s * a[2] + e * b[2] };
    int x = mapX(atan2f(v[1], v[0]) / R, centerLon);
    int y = mapY(atan2f(v[2], sqrtf(v[0] * v[0] + v[1] * v[1])) / R, y0);
    if (i && abs(x - px) < FT8MAP_W / 2) spr.drawLine(px, py, x, y, MAP_PATH);   // skip the piece that wraps
    px = x;
    py = y;
  }
}

static int distanceKm(float lat1, float lon1, float lat2, float lon2) {
  const float R = (float)(M_PI / 180.0);
  float sa = sinf((lat2 - lat1) * R / 2), so = sinf((lon2 - lon1) * R / 2);
  float h = sa * sa + cosf(lat1 * R) * cosf(lat2 * R) * so * so;
  return (int)lroundf(2 * 6371.0f * asinf(sqrtf(constrain(h, 0.0f, 1.0f))));
}

// A text label on a black box, left edge at x (right edge when right is set)
static void mapLabel(int x, int y, const char *text, uint16_t color, bool right = false) {
#ifdef BOARD_V3S
  int w = v3sTextWidth(text, VF_10B) + 6;
  if (right) x -= w;
  spr.fillRect(x, y, w, 13, MAP_SEA);
  v3sText(x + 3, y + 10, text, VF_10B, color);
#else
  spr.setTextDatum(TL_DATUM);
  int w = spr.textWidth(text, 1) + 4;
  if (right) x -= w;
  spr.fillRect(x, y, w, 11, MAP_SEA);
  spr.setTextColor(color);
  spr.drawString(text, x + 2, y + 2, 1);
#endif
}

void ft8MapDraw(int y0, int height) {
  mapH = height;
  float homeLat = 0, homeLon = 0;
  bool hasHome = gridPos(ft8TxGrid(), &homeLat, &homeLon);
  float centerLon = hasHome ? homeLon : 0;
  drawLand(y0, centerLon);

  // Drop the stations not heard for a while, then find the one heard last
  uint32_t now = millis();
  int latest = -1;
  for (int i = 0; i < stationCount;) {
    if (now - stations[i].heardMs > MAP_KEEP_MS) {
      stations[i] = stations[--stationCount];
      continue;
    }
    if (latest < 0 || now - stations[i].heardMs <= now - stations[latest].heardMs) latest = i;
    i++;
  }

  if (hasHome && latest >= 0)
    drawPath(homeLat, homeLon, stations[latest].lat, stations[latest].lon, y0, centerLon);

  for (int i = 0; i < stationCount; i++) {
    const MapStation &s = stations[i];
    uint32_t age = now - s.heardMs;
    int level = s.snr >= -5 ? 0 : s.snr >= -15 ? 1 : 2;
    uint16_t color = level == 0 ? MAP_GOOD : level == 1 ? MAP_MEDIUM : MAP_WEAK;
    if (age >= MAP_KEEP_MS * 2 / 3) color = MAP_OLD;
    else if (age >= MAP_KEEP_MS / 3) color = mapDim(color);
    int x = mapX(s.lon, centerLon), y = mapY(s.lat, y0);
    spr.fillRect(x - 2, y - 1, 5, 3, color);   // a round 5 px dot
    spr.fillRect(x - 1, y - 2, 3, 5, color);
  }

  if (hasHome) {
    int x = mapX(homeLon, centerLon), y = mapY(homeLat, y0);
    spr.fillTriangle(x - 5, y, x, y - 5, x + 5, y, MAP_HOME);
    spr.fillTriangle(x - 5, y, x, y + 5, x + 5, y, MAP_HOME);
    spr.fillRect(x - 1, y - 1, 3, 3, MAP_SEA);
  }

  char text[40];
  if (latest >= 0) {
    const MapStation &s = stations[latest];
    int x = mapX(s.lon, centerLon), y = mapY(s.lat, y0);
    spr.drawCircle(x, y, 5, MAP_TEXT);
    snprintf(text, sizeof(text), "%s %+d", s.call, s.snr);
    // The label goes right of the dot, or left of it near the right edge, and stays inside the map
    bool left = x > FT8MAP_W - 90;
    mapLabel(left ? x - 8 : x + 8, constrain(y - 6, y0, y0 + mapH - 27), text, MAP_TEXT, left);
    if (hasHome) {
      snprintf(text, sizeof(text), "%d km", distanceKm(homeLat, homeLon, s.lat, s.lon));
      mapLabel(FT8MAP_W - 1, y0 + mapH - 13, text, MAP_PATH, true);
    }
  }
  snprintf(text, sizeof(text), "%u stations / 15 min", stationCount);
  mapLabel(1, y0 + mapH - 13, text, MAP_TEXT);
  if (!hasHome) mapLabel(1, y0 + 1, "Set your grid in Station", MAP_HOME);
}
