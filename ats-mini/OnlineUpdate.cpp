#include "Common.h"
#include "Storage.h"
#include "Ota.h"
#include "Json.h"
#include "OnlineUpdate.h"
#include "Ft8Tx.h"

#if defined(BOARD_V3S)

#include <WiFi.h>
#include <Preferences.h>
#include <cJSON.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_https_ota.h>
#include <esp_ota_ops.h>
#include <mbedtls/platform.h>
#include <mbedtls/sha256.h>

#define UPD_TASK_STACK    10240         // the TLS handshake runs on it
#define UPD_TIMEOUT_MS    15000
#define UPD_HTTP_BUFFER   4096          // GitHub redirects to a signed address of about 1 KB
#define UPD_MANIFEST_MAX  4096
#define UPD_REDIRECTS     5
#define UPD_URL_MAX       200
#define UPD_TLS_PSRAM_MIN 512           // bytes: TLS blocks from this size come from PSRAM
#define UPD_TLS_RECORD    16384         // but the receive record buffer is internal RAM,
#define UPD_TLS_RESERVE   17408         // set aside before connecting (it asks for about 16.7 KB)
#define UPD_TLS_HEADROOM  12288         // internal RAM that must be left for the rest of the job
#define UPD_TRIES         3             // of a connection or a download that broke off
#define UPD_RETRY_MS      3000
#define UPD_QUIET_MS      8000          // longest wait for the radio to quiet down (a running decode)
#define UPD_FAILED_MS     8000          // a failed install is shown this long before the restart
#define UPD_NOTE_MAGIC    0x55504446    // "UPDF"

// Part of every image built for this board. An image without it is refused after the download,
// whatever its manifest says (the chip alone does not tell ESP32-S3 boards apart)
static const char BOARD_MARK[] = "AMBERWAVE-BOARD:v3s";
#define BOARD_NAME        "v3s"

static portMUX_TYPE updLock = portMUX_INITIALIZER_UNLOCKED;
static UpdInfo info = {};
// The image offered by the last check
static char imageUrl[UPD_URL_MAX + 64];
static uint8_t imageSha[32];
static uint32_t imageSize;
static volatile bool installing, quiet;
// Free internal RAM when an install started and after the radio was quieted, for /api/update
static volatile uint32_t ramBefore, ramAfter;
// Why the last install failed, kept over the restart that follows it
static RTC_NOINIT_ATTR uint32_t failedMark;
static RTC_NOINIT_ATTR char failedWhy[24];

const char *updRunningBuild()
{
#ifdef GIT_HASH
#define UPD_STR_(x) #x
#define UPD_STR(x) UPD_STR_(x)
  return UPD_STR(GIT_HASH);
#else
  return "";
#endif
}

void updInfo(UpdInfo &out)
{
  portENTER_CRITICAL(&updLock);
  out = info;
  portEXIT_CRITICAL(&updLock);
}

static bool stateBusy(uint8_t s) { return s == UPD_CHECKING || s == UPD_DOWNLOADING || s == UPD_VERIFYING; }

bool updBusy() { return stateBusy(info.state); }
bool updInstalling() { return installing; }
bool updQuiet() { return quiet; }
void updSetQuiet() { quiet = true; }

const char *updStateWord(uint8_t state)
{
  static const char * const words[] =
    { "Not checked", "Checking", "Up to date", "Update ready", "Downloading", "Verifying", "Restarting", "Failed" };
  return state <= UPD_FAILED ? words[state] : "";
}

static void setState(uint8_t state, const char *error = "")
{
  portENTER_CRITICAL(&updLock);
  info.state = state;
  strlcpy(info.error, error, sizeof(info.error));
  portEXIT_CRITICAL(&updLock);
}

static void fail(const char *why)
{
  Serial.printf("[UPD] Failed: %s\r\n", why);
  setState(UPD_FAILED, why);
}

//
// Settings: the repository, or a whole manifest address (a mirror or a test server)
//
static void readSource(char *repo, size_t repoSize, char *url, size_t urlSize)
{
  Preferences p;
  strlcpy(repo, UPDATE_REPO_DEFAULT, repoSize);
  url[0] = '\0';
  if (!p.begin("update", true, STORAGE_PARTITION)) return;
  if (p.isKey("repo")) p.getString("repo", repo, repoSize);
  if (p.isKey("url")) p.getString("url", url, urlSize);
  p.end();
}

// owner/name of GitHub
static bool repoValid(const char *repo)
{
  int slashes = 0;
  size_t len = strlen(repo);
  if (!len || len > 80 || repo[0] == '/' || repo[len - 1] == '/') return false;
  for (const char *c = repo; *c; c++) {
    if (*c == '/') slashes++;
    else if (!isalnum((uint8_t)*c) && !strchr("-_.", *c)) return false;
  }
  return slashes == 1;
}

// HTTPS anywhere; plain HTTP only to a private address or a .local name
static bool urlAllowed(const char *url)
{
  if (strlen(url) > UPD_URL_MAX) return false;
  for (const char *c = url; *c; c++)
    if ((uint8_t)*c <= ' ' || *c == '"' || *c == '\\') return false;
  if (!strncmp(url, "https://", 8)) return url[8] != '\0';
  if (strncmp(url, "http://", 7)) return false;

  char host[64];
  size_t n = strcspn(url + 7, ":/?#");
  if (!n || n >= sizeof(host) || memchr(url + 7, '@', strcspn(url + 7, "/?#"))) return false;
  memcpy(host, url + 7, n);
  host[n] = '\0';

  IPAddress ip;
  if (ip.fromString(host))
    return ip[0] == 10 || (ip[0] == 172 && ip[1] >= 16 && ip[1] < 32) || (ip[0] == 192 && ip[1] == 168);
  return n > 6 && !strcmp(host + n - 6, ".local");
}

static bool setSource(const char *repo, const char *url)
{
  if (!repoValid(repo) || (url[0] && !urlAllowed(url))) return false;
  Preferences p;
  if (!p.begin("update", false, STORAGE_PARTITION)) return false;
  if (strcmp(repo, UPDATE_REPO_DEFAULT)) p.putString("repo", repo); else p.remove("repo");
  if (url[0]) p.putString("url", url); else p.remove("url");
  p.end();
  // The last result belongs to the old source
  portENTER_CRITICAL(&updLock);
  info = {};
  portEXIT_CRITICAL(&updLock);
  return true;
}

static void manifestUrl(char *out, size_t size)
{
  char repo[84], url[UPD_URL_MAX + 1];
  readSource(repo, sizeof(repo), url, sizeof(url));
  if (url[0]) strlcpy(out, url, size);
  else snprintf(out, size, "https://github.com/%s/releases/latest/download/manifest.json", repo);
}

static void httpConfig(esp_http_client_config_t &http, const char *url)
{
  http = {};
  http.url = url;
  http.crt_bundle_attach = esp_crt_bundle_attach;
  http.timeout_ms = UPD_TIMEOUT_MS;
  http.buffer_size = UPD_HTTP_BUFFER;
  http.buffer_size_tx = UPD_HTTP_BUFFER;
  http.user_agent = "radio-update";
}

// Reads the manifest into body, following redirects. Returns why it failed, NULL if it did not
static const char *fetchManifest(const char *url, char *body, size_t size)
{
  esp_http_client_config_t http;
  httpConfig(http, url);
  esp_http_client_handle_t client = esp_http_client_init(&http);
  if (!client) return "Bad address";

  const char *why = "Too many redirects";
  bool secure = !strncmp(url, "https://", 8);
  for (int hop = 0; hop <= UPD_REDIRECTS; hop++) {
    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK) {
      Serial.printf("[UPD] Connect: %s\r\n", esp_err_to_name(err));
      why = "No connection";
      break;
    }
    if (esp_http_client_fetch_headers(client) < 0) { why = "No answer"; break; }
    int status = esp_http_client_get_status_code(client);
    if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
      int flushed = 0;
      esp_http_client_flush_response(client, &flushed);
      if (esp_http_client_set_redirection(client) != ESP_OK) { why = "Bad redirect"; break; }
      if (secure && esp_http_client_get_transport_type(client) != HTTP_TRANSPORT_OVER_SSL) { why = "Bad redirect"; break; }
      esp_http_client_close(client);
      continue;
    }
    if (status == 404) { why = "No release"; break; }
    if (status != 200) { why = "Server error"; break; }
    int len = esp_http_client_read_response(client, body, size - 1);
    if (len <= 0 || !esp_http_client_is_complete_data_received(client)) { why = "Bad manifest"; break; }
    body[len] = '\0';
    why = NULL;
    break;
  }
  esp_http_client_cleanup(client);
  return why;
}

static const char *jsonText(const cJSON *object, const char *key)
{
  const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
  return cJSON_IsString(item) && item->valuestring ? item->valuestring : "";
}

static bool hexToSha(const char *hex, uint8_t *sha)
{
  if (strlen(hex) != 64) return false;
  for (int i = 0; i < 32; i++) {
    char pair[3] = { hex[i * 2], hex[i * 2 + 1], '\0' };
    if (!isxdigit((uint8_t)pair[0]) || !isxdigit((uint8_t)pair[1])) return false;
    sha[i] = strtoul(pair, NULL, 16);
  }
  return true;
}

// "2.36" as VER_APP counts it (236), -1 if it is not a version
static int versionNumber(const char *version)
{
  unsigned major, minor;
  char rest;
  if (sscanf(version, "%u.%2u%c", &major, &minor, &rest) != 2 || major > 99) return -1;
  return major * 100 + minor;
}

// Takes this board's image from the manifest. Returns why it cannot, NULL if it did
static const char *readManifest(const char *body, const char *base)
{
  cJSON *root = cJSON_Parse(body);
  if (!root) return "Bad manifest";

  const char *why = "No V3S build";
  const cJSON *board;
  const char *version = jsonText(root, "version");
  const char *build = jsonText(root, "build");
  int number = versionNumber(version);
  if (number < 0) why = "Bad manifest";
  else cJSON_ArrayForEach(board, cJSON_GetObjectItemCaseSensitive(root, "boards")) {
    if (strcmp(jsonText(board, "board"), BOARD_NAME)) continue;
    const char *url = jsonText(board, "url");
    const cJSON *size = cJSON_GetObjectItemCaseSensitive(board, "size");
    const esp_partition_t *slot = esp_ota_get_next_update_partition(NULL);

    // A bare file name is next to the manifest
    char full[sizeof(imageUrl)];
    if (strstr(url, "://")) strlcpy(full, url, sizeof(full));
    else {
      int dir = strrchr(base, '/') - base + 1;
      snprintf(full, sizeof(full), "%.*s%s", dir, base, url);
    }
    bool downgrade = !strncmp(base, "https://", 8) && strncmp(full, "https://", 8);

    why = "Bad manifest";
    if (!url[0] || downgrade || !urlAllowed(full) || !cJSON_IsNumber(size) || size->valuedouble < 1024 ||
        !hexToSha(jsonText(board, "sha256"), imageSha)) break;
    if (!slot || size->valuedouble > slot->size) { why = "Image too large"; break; }
    imageSize = size->valuedouble;
    strlcpy(imageUrl, full, sizeof(imageUrl));

    // Newer, or another build of the running version
    bool offer = number > VER_APP || (number == VER_APP && build[0] && strcmp(build, updRunningBuild()));
    portENTER_CRITICAL(&updLock);
    strlcpy(info.version, version, sizeof(info.version));
    strlcpy(info.build, build, sizeof(info.build));
    strlcpy(info.notes, jsonText(root, "notes"), sizeof(info.notes));
    info.size = imageSize;
    info.percent = 0;
    portEXIT_CRITICAL(&updLock);
    setState(offer ? UPD_AVAILABLE : UPD_CURRENT);
    why = NULL;
    break;
  }
  cJSON_Delete(root);
  return why;
}

// The prebuilt mbedTLS allocates from internal RAM only, where the two record buffers of a TLS
// connection do not fit (mbedtls_ssl_setup -0x7F00), so blocks of some size go to PSRAM. The
// receive buffer must not: the hardware AES decrypts in it by DMA, and from PSRAM that needs
// internal bounce buffers ("esp-aes: Failed to allocate memory") or hangs the memory bus
// (watchdog reset). Internal RAM runs short and fragments while the radio works, so its block
// is set aside before a job connects and lent to one connection after the other
static void *tlsReserve;
static volatile bool tlsReserveLent;

static void *tlsCalloc(size_t n, size_t size)
{
  const uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT, psram = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
  size_t bytes = n * size;
  if (size && n > SIZE_MAX / size) return NULL;
  if (bytes >= UPD_TLS_RECORD && bytes <= UPD_TLS_RESERVE) {
    portENTER_CRITICAL(&updLock);
    bool lend = tlsReserve && !tlsReserveLent;
    if (lend) tlsReserveLent = true;
    portEXIT_CRITICAL(&updLock);
    if (lend) return memset(tlsReserve, 0, bytes);
  }
  bool inside = bytes < UPD_TLS_PSRAM_MIN;
  void *p = heap_caps_calloc(n, size, inside ? internal : psram);
  if (!p) p = heap_caps_calloc(n, size, inside ? psram : internal);
  return p;
}

static void tlsFree(void *p)
{
  if (p && p == tlsReserve) tlsReserveLent = false;
  else heap_caps_free(p);   // also whatever the old allocator handed out
}

// Takes the receive buffer for a job over HTTPS. False if internal RAM cannot carry it
static bool tlsPrepare(const char *url)
{
  if (strncmp(url, "https://", 8)) return true;
  if (!tlsReserve) tlsReserve = heap_caps_malloc(UPD_TLS_RESERVE, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
  size_t left = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  Serial.printf("[UPD] Internal RAM: %u free, receive buffer %s\r\n", (unsigned)left, tlsReserve ? "set aside" : "does not fit");
  return tlsReserve && left >= UPD_TLS_HEADROOM;
}

static void tlsRelease()
{
  if (!tlsReserve || tlsReserveLent) return;
  void *p = tlsReserve;
  tlsReserve = NULL;
  heap_caps_free(p);
}

static void checkTask(void *)
{
  char url[UPD_URL_MAX + 160];
  manifestUrl(url, sizeof(url));
  Serial.printf("[UPD] Checking %s\r\n", url);

  char *body = (char *)ps_malloc(UPD_MANIFEST_MAX);
  const char *why = !body ? "No memory" : !tlsPrepare(url) ? "Low memory" : NULL;
  for (int tries = 1; !why; tries++) {
    why = fetchManifest(url, body, UPD_MANIFEST_MAX);
    // Only a connection that failed is worth another try
    if (!why || tries == UPD_TRIES || (strcmp(why, "No connection") && strcmp(why, "No answer"))) break;
    Serial.printf("[UPD] %s, trying again\r\n", why);
    vTaskDelay(pdMS_TO_TICKS(UPD_RETRY_MS));
    why = NULL;
  }
  tlsRelease();
  if (!why) why = readManifest(body, url);
  free(body);
  if (why) fail(why);
  else Serial.printf("[UPD] %s: %s %s\r\n", updStateWord(info.state), info.version, info.build);
  vTaskDelete(NULL);
}

// The image in the slot, before it may become the boot slot: size, hash, chip and board
static const char *verifyImage(const esp_partition_t *slot, uint8_t *buf, size_t bufSize)
{
  const size_t mark = sizeof(BOARD_MARK) - 1;
  mbedtls_sha256_context sha;
  uint8_t digest[32];
  bool marked = false, chip = false, read = true;
  size_t kept = 0;   // tail of the last block, for a mark that crosses two blocks

  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  for (uint32_t at = 0; at < imageSize && read; ) {
    size_t n = min((size_t)(imageSize - at), bufSize - mark);
    read = esp_partition_read(slot, at, buf + kept, n) == ESP_OK;
    if (!read) break;
    mbedtls_sha256_update(&sha, buf + kept, n);
    if (!at) chip = buf[0] == 0xE9 && (buf[12] | (buf[13] << 8)) == CONFIG_IDF_FIRMWARE_CHIP_ID;
    if (!marked) marked = memmem(buf, kept + n, BOARD_MARK, mark) != NULL;
    size_t have = kept + n;
    kept = min(have, mark - 1);
    memmove(buf, buf + have - kept, kept);
    at += n;
    vTaskDelay(1);
  }
  mbedtls_sha256_finish(&sha, digest);
  mbedtls_sha256_free(&sha);

  if (!read) return "Flash read error";
  if (memcmp(digest, imageSha, sizeof(digest))) return "Bad SHA-256";
  if (!chip || !marked) return "Wrong board";
  return NULL;
}

static const char *download()
{
  const esp_partition_t *slot = esp_ota_get_next_update_partition(NULL);
  if (!slot) return "No second slot";

  esp_http_client_config_t http;
  httpConfig(http, imageUrl);
  http.keep_alive_enable = true;
  esp_https_ota_config_t config = {};
  config.http_config = &http;
  esp_https_ota_handle_t ota = NULL;
  if (esp_https_ota_begin(&config, &ota) != ESP_OK) return "Download failed";

  const char *why = NULL;
  esp_err_t err;
  while ((err = esp_https_ota_perform(ota)) == ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
    uint32_t got = esp_https_ota_get_image_len_read(ota);
    if (got > imageSize) break;
    info.percent = (uint64_t)got * 100 / imageSize;
    vTaskDelay(1);
  }
  uint32_t got = esp_https_ota_get_image_len_read(ota);
  if (err == ESP_ERR_OTA_VALIDATE_FAILED || err == ESP_ERR_INVALID_VERSION) why = "Wrong board";
  else if (got > imageSize) why = "Wrong size";
  else if (err != ESP_OK || !esp_https_ota_is_complete_data_received(ota)) why = "Download failed";
  else if (got != imageSize) why = "Wrong size";

  if (!why) {
    setState(UPD_VERIFYING);
    const size_t bufSize = 4096;
    uint8_t *buf = (uint8_t *)malloc(bufSize);
    why = buf ? verifyImage(slot, buf, bufSize) : "No memory";
    free(buf);
  }
  if (why) {
    esp_https_ota_abort(ota);   // the boot slot stays
    return why;
  }
  // Checks the image structure, then makes it the boot slot. It starts pending (Ota.cpp)
  return esp_https_ota_finish(ota) == ESP_OK ? NULL : "Bad image";
}

static uint32_t logInternal(const char *when)
{
  const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  uint32_t left = heap_caps_get_free_size(caps);
  Serial.printf("[UPD] Internal RAM %s: %u free, largest block %u\r\n", when,
                (unsigned)left, (unsigned)heap_caps_get_largest_free_block(caps));
  return left;
}

// Waits for the loop task to quiet the radio and for the tasks that end then
static void enterUpdateMode()
{
  static const char * const ending[] = { "ft8_adc", "ft8_dig", "ft8_dec", "textrx", "sstv", "wefax" };
  ramBefore = logInternal("before");
  installing = true;
  uint32_t start = millis();
  bool running = true;
  while (running && millis() - start < UPD_QUIET_MS) {
    vTaskDelay(pdMS_TO_TICKS(50));
    running = !quiet;
    for (const char *name : ending) running |= xTaskGetHandle(name) != NULL;
  }
  vTaskDelay(pdMS_TO_TICKS(500));   // the idle tasks free the stacks, closed pages their buffers
  ramAfter = logInternal("after quieting");
}

static void installTask(void *)
{
  enterUpdateMode();
  Serial.printf("[UPD] Downloading %s\r\n", imageUrl);
  // Modem sleep slows the download to a crawl
  wifi_ps_type_t sleep = WiFi.getSleep();
  WiFi.setSleep(WIFI_PS_NONE);
  const char *why = tlsPrepare(imageUrl) ? NULL : "Low memory";
  for (int tries = 1; !why; tries++) {
    why = download();
    // A broken connection starts over; a wrong image would only fail again
    if (!why || tries == UPD_TRIES || strcmp(why, "Download failed")) break;
    Serial.printf("[UPD] %s, trying again\r\n", why);
    vTaskDelay(pdMS_TO_TICKS(UPD_RETRY_MS));
    info.percent = 0;
    why = NULL;
  }
  tlsRelease();
  if (why) {
    // Much has been switched off by now: restart to get the radio back, and keep the reason
    WiFi.setSleep(sleep);
    fail(why);
    strlcpy(failedWhy, why, sizeof(failedWhy));
    failedMark = UPD_NOTE_MAGIC;
    vTaskDelay(pdMS_TO_TICKS(UPD_FAILED_MS));
    otaRestartSoon();
  } else {
    Serial.println("[UPD] Installed, restarting");
    info.percent = 100;
    setState(UPD_DONE);
    otaRestartSoon();
  }
  vTaskDelete(NULL);
}

// Claims the engine for a job, unless it is taken
static bool claim(uint8_t state, uint8_t from)
{
  portENTER_CRITICAL(&updLock);
  bool ok = !stateBusy(info.state) && info.state != UPD_DONE && (from == 0xFF || info.state == from ||
            // a failed download may be tried again
            (from == UPD_AVAILABLE && info.state == UPD_FAILED && info.version[0]));
  if (ok) {
    if (state == UPD_CHECKING) info = {};
    info.state = state;
    info.percent = 0;
    info.error[0] = '\0';
  }
  portEXIT_CRITICAL(&updLock);
  return ok;
}

static bool start(uint8_t state, uint8_t from, TaskFunction_t task)
{
  mbedtls_platform_set_calloc_free(tlsCalloc, tlsFree);
  if (updBusy() || installing) return false;
  if (WiFi.status() != WL_CONNECTED) { fail("No Wi-Fi"); return false; }
  if (!claim(state, from)) return false;
  if (xTaskCreate(task, "update", UPD_TASK_STACK, NULL, 2, NULL) == pdPASS) return true;
  fail("No memory");
  return false;
}

bool updCheck()
{
  return start(UPD_CHECKING, 0xFF, checkTask);
}

bool updInstall()
{
  // A pending image must be confirmed first: its other slot is what a rollback needs
  if (installing) return false;
  const char *why = ft8TxBusy() ? "Transmitting" : otaRefuseReason();
  if (why) { fail(why); return false; }
  return start(UPD_DOWNLOADING, UPD_AVAILABLE, installTask);
}

//
// Web: GET /api/update is the state, POST /api/update?action=check|install|source
//
static void sendInfo(AsyncWebServerRequest *request)
{
  UpdInfo i;
  updInfo(i);
  char repo[84], url[UPD_URL_MAX + 1];
  readSource(repo, sizeof(repo), url, sizeof(url));

  String out;
  out.reserve(700);
  auto field = [&out] (const char *name, const char *value) {
    out += ",\""; out += name; out += "\":\"";
    jsonEscapeAppend(out, value);
    out += '"';
  };
  char number[96];
  snprintf(number, sizeof(number), "{\"state\":%u,\"percent\":%u,\"size\":%lu,\"current\":\"%d.%02d\"",
           i.state, i.percent, (unsigned long)i.size, VER_APP / 100, VER_APP % 100);
  out += number;
  field("word", updStateWord(i.state));
  field("currentBuild", updRunningBuild());
  field("version", i.version);
  field("build", i.build);
  field("notes", i.notes);
  field("error", i.error);
  field("board", BOARD_MARK + sizeof("AMBERWAVE-BOARD:") - 1);
  field("repo", repo);
  field("url", url);
  if (ramAfter) {
    snprintf(number, sizeof(number), ",\"ramBefore\":%lu,\"ramAfter\":%lu,\"ramMin\":%lu", (unsigned long)ramBefore,
             (unsigned long)ramAfter, (unsigned long)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    out += number;
  }
  out += '}';
  request->send(200, "application/json", out);
}

void updRegisterRoutes(AsyncWebServer &server)
{
  if (failedMark == UPD_NOTE_MAGIC && esp_reset_reason() == ESP_RST_SW) {
    failedWhy[sizeof(failedWhy) - 1] = '\0';
    setState(UPD_FAILED, failedWhy);
  }
  failedMark = 0;

  server.on("/api/update", HTTP_GET, [] (AsyncWebServerRequest *request) {
    sendInfo(request);
  });

  server.on("/api/update", HTTP_POST, [] (AsyncWebServerRequest *request) {
    if (!webAdminAllowed(request)) return webAdminRefuse(request);
    // A custom header makes browsers refuse this request coming from another web site
    if (webIsRemote(request) || !request->hasHeader("X-OTA-Confirm"))
      return request->send(403, "application/json", "{\"ok\":false,\"error\":\"not confirmed\"}");

    auto param = [request] (const char *name) {
      return request->hasParam(name) ? request->getParam(name)->value() : String();
    };
    String action = param("action");
    if (action == "check") updCheck();
    else if (action == "install") updInstall();
    else if (action == "source") {
      String repo = param("repo"), url = param("url");
      repo.trim(); url.trim();
      if (repo == "") repo = UPDATE_REPO_DEFAULT;
      if (updBusy() || !setSource(repo.c_str(), url.c_str()))
        return request->send(400, "application/json", "{\"ok\":false,\"error\":\"owner/name, and https (http: LAN only)\"}");
    }
    else return request->send(400, "application/json", "{\"ok\":false,\"error\":\"unknown action\"}");
    sendInfo(request);
  });
}

#endif // BOARD_V3S
