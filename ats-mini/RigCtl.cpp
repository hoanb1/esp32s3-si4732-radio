#include "Common.h"
#include "AutoCal.h"
#include "Ft8Tx.h"
#include "Layout-FT8.h"
#include "Limits.h"
#include "Menu.h"
#include "MenuScreen.h"
#include "Options.h"
#include "RigCtl.h"
#include "Storage.h"
#include "Utils.h"

#include <AsyncTCP.h>
#include <WiFi.h>

//
// Protocol: https://hamlib.sourceforge.net/html/rigctld.1.html
// The radio never transmits on a PC's behalf: its own FT8 transmitter makes its tones itself and
// cannot send the PC's audio, so "T 1" is refused.
//

#define RIG_OK          0
#define RIG_EINVAL     -1   // bad parameter
#define RIG_ERJCTED    -9   // not now
#define RIG_ENAVAIL   -11   // not available

#define RX_SIZE       256   // unprocessed input; a client that sends more is dropped
#define LINE_SIZE      80
#define REPLY_SIZE    768   // the longest reply is \dump_state (about 500 bytes)
#define IDLE_TAKEOVER_MS 30000   // a silent client gives way to a new one after this long
#define MIN_FREE_HEAP  8000      // 8-bit heap needed to take a connection (classic)

static AsyncServer server(RIGCTL_PORT);
static bool listening = false;

// One client. The AsyncTCP task fills the slot and the buffer. A disconnected client is moved to
// "dead" and only loop() deletes it, a moment later, so it never goes away under either task.
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static AsyncClient *volatile client = nullptr;
static AsyncClient *volatile dead = nullptr;
static volatile bool dropWanted = false;
static volatile uint32_t deadAt = 0, lastRx = 0;
static char *rxBuf = nullptr;   // allocated with the reply buffer when first switched on
static size_t rxLen = 0;
static char *reply = nullptr;

static bool pktData = false;   // the client asked for PKTUSB/PKTLSB: report it that way

static void onData(void *, AsyncClient *c, void *data, size_t len)
{
  portENTER_CRITICAL(&mux);
  if(c == client)
  {
    if(len <= RX_SIZE - rxLen)
    {
      memcpy(rxBuf + rxLen, data, len);
      rxLen += len;
    }
    else dropWanted = true;
    lastRx = millis();
  }
  portEXIT_CRITICAL(&mux);
}

// Free the slot of a disconnected client; false while the last one still waits to be deleted.
// Call inside the critical section.
static bool retire(AsyncClient *c)
{
  if(c != client || dead) return false;
  dead = c;
  deadAt = millis();
  client = nullptr;
  rxLen = 0;
  return true;
}

static void onDisconnect(void *, AsyncClient *c)
{
  portENTER_CRITICAL(&mux);
  retire(c);
  portEXIT_CRITICAL(&mux);
}

static void onClient(void *, AsyncClient *c)
{
  portENTER_CRITICAL(&mux);
  bool take = !client;
  // A silent client is dropped, so that the next try gets in
  if(client && millis() - lastRx > IDLE_TAKEOVER_MS) dropWanted = true;
  portEXIT_CRITICAL(&mux);

  if(take && heap_caps_get_free_size(MALLOC_CAP_8BIT) < MIN_FREE_HEAP) take = false;
  if(!take)
  {
    c->close();
    delete c;
    return;
  }

  c->setNoDelay(true);
  c->onData(onData);
  c->onDisconnect(onDisconnect);
  portENTER_CRITICAL(&mux);
  client = c;
  dropWanted = false;
  rxLen = 0;
  lastRx = millis();
  portEXIT_CRITICAL(&mux);
  Serial.printf("[RIG] client %s\r\n", c->remoteIP().toString().c_str());
}

static void dropClient()
{
  AsyncClient *c = client;
  if(!c) return;
  c->close();
  onDisconnect(nullptr, c);   // no callback when the connection was already closed
}

// Delete a disconnected client once the AsyncTCP task has surely left its callbacks
static void reapClient()
{
  AsyncClient *c = dead;
  if(!c || millis() - deadAt < 200) return;
  delete c;
  portENTER_CRITICAL(&mux);
  dead = nullptr;
  portEXIT_CRITICAL(&mux);
  Serial.println("[RIG] client gone");
}

//
// Radio
//

static uint32_t dialHz()
{
  return currentMode == FM ? currentFrequency * 10000UL : currentFrequency * 1000UL + currentBFO;
}

static bool isCw()
{
  return currentMode == USB && getCurrentBand()->bandwidthIdx == 0;
}

static const char *modeName()
{
  if(currentMode == FM) return "FM";
  if(currentMode == AM) return "AM";
  if(isCw()) return "CW";
  if(currentMode == LSB) return pktData ? "PKTLSB" : "LSB";
  return pktData ? "PKTUSB" : "USB";
}

// A change from the PC wakes the display and closes an open radio editor, like a web control
static void beforeChange()
{
  if(sleepOn()) sleepOn(false);
#if defined(BOARD_V3S)
  v3sEditExternal();
#endif
}

static void afterChange()
{
  prefsRequestSave(SAVE_ALL);
  ft8RequestRedraw();
}

static int setFrequency(const char *arg)
{
  char *end;
  double f = arg ? strtod(arg, &end) : 0;
  if(!arg || end == arg || *end) return RIG_EINVAL;
  bool fm = f >= FM_MIN_KHZ * 1000.0 && f <= FM_MAX_KHZ * 1000.0;
  if(!fm && !(f >= HF_MIN_KHZ * 1000.0 && f <= HF_MAX_KHZ * 1000.0)) return RIG_EINVAL;
  if(autoCalActive()) return RIG_ERJCTED;

  uint32_t hz = (uint32_t)(f + 0.5);
  // FM tunes in 10 kHz units. Setting the tuned frequency again changes nothing
  if(fm ? currentMode == FM && (hz + 5000) / 10000 == currentFrequency : currentMode != FM && hz == dialHz())
    return RIG_OK;

  beforeChange();
  netTuneHz(hz);
  ft8RequestRedraw();
  return RIG_OK;
}

static int setMode(const char *name, const char *width)
{
  if(!name) return RIG_EINVAL;
  uint8_t mode;
  bool cw = false, pkt = false;
  if(!strcmp(name, "USB")) mode = USB;
  else if(!strcmp(name, "LSB")) mode = LSB;
  else if(!strcmp(name, "AM")) mode = AM;
  else if(!strcmp(name, "FM") || !strcmp(name, "WFM")) mode = FM;
  else if(!strcmp(name, "CW") || !strcmp(name, "CWR")) { mode = USB; cw = true; }
  else if(!strcmp(name, "PKTUSB")) { mode = USB; pkt = true; }
  else if(!strcmp(name, "PKTLSB")) { mode = LSB; pkt = true; }
  else return RIG_EINVAL;
  if(autoCalActive()) return RIG_ERJCTED;

  // Passband in Hz; 0 (normal) and -1 (no change) keep the filter
  long hz = width ? atol(width) : 0;
  bool newMode = mode != currentMode || cw != isCw();
  pktData = pkt;
  if(!newMode && (hz <= 0 || cw || mode == FM)) return RIG_OK;

  beforeChange();
  if(newMode) changeMode(mode, cw, false);
  if(hz > 0 && !cw) setBandwidthHz(hz);
  afterChange();
  return RIG_OK;
}

//
// Commands
//

enum
{
  C_GET_FREQ, C_SET_FREQ, C_GET_MODE, C_SET_MODE, C_GET_VFO, C_SET_VFO, C_GET_PTT, C_SET_PTT,
  C_GET_SPLIT, C_SET_SPLIT, C_DUMP_STATE, C_CHK_VFO, C_POWERSTAT, C_LOCK_MODE, C_QUIT
};

static const struct { char ch; const char *name; uint8_t cmd; } COMMANDS[] =
{
  { 'f', "get_freq", C_GET_FREQ },       { 'F', "set_freq", C_SET_FREQ },
  { 'm', "get_mode", C_GET_MODE },       { 'M', "set_mode", C_SET_MODE },
  { 'v', "get_vfo", C_GET_VFO },         { 'V', "set_vfo", C_SET_VFO },
  { 't', "get_ptt", C_GET_PTT },         { 'T', "set_ptt", C_SET_PTT },
  { 's', "get_split_vfo", C_GET_SPLIT }, { 'S', "set_split_vfo", C_SET_SPLIT },
  { 0, "dump_state", C_DUMP_STATE },     { 0, "chk_vfo", C_CHK_VFO },
  { 0, "get_powerstat", C_POWERSTAT },   { 0, "get_lock_mode", C_LOCK_MODE },
  { 'q', "quit", C_QUIT },               { 'Q', "quit", C_QUIT },
};

// rigctld protocol 0. Modes: AM 0x1, CW 0x2, USB 0x4, LSB 0x8, FM 0x20, WFM 0x40,
// PKTLSB 0x400, PKTUSB 0x800. No transmit ranges.
static const char DUMP_STATE[] =
  "0\n"                 // protocol version
  "2\n"                 // rig model
  "1\n"                 // ITU region
  "150000.000000 30000000.000000 0xc0f -1 -1 0x1 0x0\n"
  "64000000.000000 108000000.000000 0x60 -1 -1 0x1 0x0\n"
  "0 0 0 0 0 0 0\n"     // end of receive ranges
  "0 0 0 0 0 0 0\n"     // end of transmit ranges
  "0xc6f 1\n"           // tuning steps
  "0 0\n"
  "0xc0c 3000\n"        // filters, the first of a mode is its normal one
  "0xc0c 2200\n"
  "0xc0c 4000\n"
  "0xc0c 1000\n"
  "0x2 500\n"
  "0x1 6000\n"
  "0x1 4000\n"
  "0x1 3000\n"
  "0x60 200000\n"
  "0 0\n"
  "0\n"                 // max RIT, XIT, IF shift
  "0\n"
  "0\n"
  "0\n"                 // announces
  "0\n"                 // preamps
  "0\n"                 // attenuators
  "0x0\n0x0\n0x0\n0x0\n0x0\n0x0\n";   // get/set func, level, parm

static size_t replyLen;

static void put(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void put(const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(reply + replyLen, REPLY_SIZE - replyLen, fmt, ap);
  va_end(ap);
  if(n > 0) replyLen = min(replyLen + n, (size_t)REPLY_SIZE - 1);
}

// One reply value: the extended form names it
static void value(char sep, const char *key, const char *val)
{
  if(sep) put("%s: %s%c", key, val, sep);
  else put("%s\n", val);
}

static void runLine(char *line)
{
  replyLen = 0;

  // A leading + ; | or , asks for the extended reply, separated by that character (+: newline)
  char sep = 0;
  while(*line == ' ') line++;
  if(*line && strchr("+;|,", *line))
  {
    sep = *line == '+' ? '\n' : *line;
    line++;
  }
  if(!*line) return;

  const char *longName = nullptr;
  char shortName = 0;
  char *save = nullptr;
  if(*line == '\\') longName = strtok_r(line + 1, " ", &save);
  else shortName = *line;
  const char *args[3] = { nullptr, nullptr, nullptr };
  char *rest = longName ? nullptr : line + 1;
  for(int i = 0; i < 3; i++)
  {
    args[i] = strtok_r(i ? nullptr : rest, " ", &save);
    if(!args[i]) break;
  }

  int cmd = -1;
  const char *name = "";
  for(const auto &c : COMMANDS)
    if(longName ? !strcmp(longName, c.name) : shortName && shortName == c.ch)
    {
      cmd = c.cmd;
      name = c.name;
      break;
    }
  if(cmd < 0)
  {
    put("RPRT %d\n", RIG_ENAVAIL);
    return;
  }

  // A client in VFO mode names the VFO first
  const char *const *a = args;
  if((cmd == C_SET_FREQ || cmd == C_SET_MODE || cmd == C_SET_PTT) && a[0] && a[1] &&
     (strstr(a[0], "VFO") || !strncmp(a[0], "Main", 4)))
    a++;

  if(sep)
  {
    put("%s:", name);
    for(int i = 0; i < 3 && args[i]; i++) put(" %s", args[i]);
    put("%c", sep);
  }

  int result = RIG_OK;
  bool isGet = false;
  char num[16];
  switch(cmd)
  {
    case C_GET_FREQ:
      isGet = true;
      snprintf(num, sizeof(num), "%lu", (unsigned long)dialHz());
      value(sep, "Frequency", num);
      break;
    case C_SET_FREQ:
      result = setFrequency(a[0]);
      break;
    case C_GET_MODE:
    {
      isGet = true;
      // "3.0k" is 3000 Hz; FM "Auto" is the widest filter
      long width = isCw() ? 500 : (long)(atof(getCurrentBandwidth()->desc) * 1000 + 0.5);
      if(!width) width = 200000;
      value(sep, "Mode", modeName());
      snprintf(num, sizeof(num), "%ld", width);
      value(sep, "Passband", num);
      break;
    }
    case C_SET_MODE:
      result = setMode(a[0], a[0] ? a[1] : nullptr);
      break;
    case C_GET_VFO:
      isGet = true;
      value(sep, "VFO", "VFOA");
      break;
    case C_SET_VFO:
      if(!a[0] || (strcmp(a[0], "VFOA") && strcmp(a[0], "currVFO"))) result = RIG_EINVAL;
      break;
    case C_GET_PTT:
      isGet = true;
      value(sep, "PTT", ft8TxBusy() ? "1" : "0");
      break;
    case C_SET_PTT:
      if(!a[0] || strcmp(a[0], "0")) result = RIG_ENAVAIL;
      break;
    case C_GET_SPLIT:
      isGet = true;
      value(sep, "Split", "0");
      value(sep, "TX VFO", "VFOA");
      break;
    case C_SET_SPLIT:
      if(!a[0] || strcmp(a[0], "0")) result = RIG_ENAVAIL;
      break;
    case C_DUMP_STATE:
      isGet = true;
      put("%s", DUMP_STATE);
      break;
    case C_CHK_VFO:
      isGet = true;
      value(sep, "ChkVFO", "0");
      break;
    case C_POWERSTAT:
      isGet = true;
      value(sep, "Power Status", "1");
      break;
    case C_LOCK_MODE:   // Hamlib 4.6 asks before every set_mode and reads the value and "RPRT 0"
      value(sep, "Locked", "0");
      break;
    case C_QUIT:
      replyLen = 0;
      dropClient();
      return;
  }
  // A plain get ends with its values; everything else with the result
  if(sep || !isGet || result != RIG_OK) put("RPRT %d\n", result);
}

static void sendReply()
{
  AsyncClient *c = client;
  if(!replyLen || !c) return;
  // A client that does not read its replies is dropped rather than waited for
  if(c->space() < replyLen || c->add(reply, replyLen) != replyLen) dropClient();
  else c->send();
}

// Next complete line from the input buffer
static bool takeLine(char *out)
{
  bool found = false;
  portENTER_CRITICAL(&mux);
  char *nl = (char *)memchr(rxBuf, '\n', rxLen);
  if(nl)
  {
    size_t used = nl - rxBuf + 1;
    size_t n = min(used - 1, (size_t)LINE_SIZE - 1);
    memcpy(out, rxBuf, n);
    while(n && out[n - 1] == '\r') n--;
    out[n] = 0;
    rxLen -= used;
    memmove(rxBuf, rxBuf + used, rxLen);
    found = true;
  }
  else if(rxLen >= LINE_SIZE) dropWanted = true;
  portEXIT_CRITICAL(&mux);
  return found;
}

bool rigCtlConnected()
{
  return client && millis() - lastRx < IDLE_TAKEOVER_MS;
}

void rigCtlStop()
{
  if(listening)
  {
    server.end();
    listening = false;
    Serial.println("[RIG] off");
  }
  dropClient();
  reapClient();
}

void rigCtlTick()
{
  if(!optionRigCtl())
  {
    if(listening || client || dead) rigCtlStop();   // again until the client is deleted
    return;
  }
  if(!listening)
  {
    if(WiFi.getMode() == WIFI_MODE_NULL) return;   // no network stack to listen on yet
    if(!rxBuf)
    {
      rxBuf = (char *)malloc(RX_SIZE + REPLY_SIZE);   // kept: the AsyncTCP task writes to it
      if(!rxBuf) return;
      reply = rxBuf + RX_SIZE;
    }
    server.onClient(onClient, nullptr);
    server.begin();
    listening = server.status() != 0;   // 0 = closed
    if(!listening) return;
    Serial.printf("[RIG] listening on port %d\r\n", RIGCTL_PORT);
  }

  reapClient();
  AsyncClient *c = client;
  if(c && !c->connected()) onDisconnect(nullptr, c);   // it left while "dead" was still taken
  if(dropWanted)
  {
    dropWanted = false;
    dropClient();
  }

  // A few commands per pass, so a flooding client cannot hold up the radio
  char line[LINE_SIZE];
  for(int i = 0; i < 8 && client && takeLine(line); i++)
  {
    AsyncClient *from = client;
    runLine(line);
    if(from == client) sendReply();   // not to a client that took its place meanwhile
  }
}
