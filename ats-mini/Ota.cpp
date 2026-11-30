#include "Common.h"
#include "Utils.h"
#include "Ota.h"
#include "OnlineUpdate.h"

#if defined(BOARD_V3S)

#include <WiFi.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <hal/wdt_hal.h>
#include <soc/rtc.h>

//
// POST /api/ota streams an application image (ats-mini.ino.bin) into the unused app slot.
// A new image boots "pending": it is confirmed once the web server has been reachable (on the
// saved network, or from a hotspot client) for OTA_HEALTHY_MS. The bootloader goes back to the
// previous image if the radio resets before that, so an unconfirmed image is given
// OTA_DEADLINE_MS before it is rolled back, and the RTC watchdog resets the chip if it hangs.
//
#define OTA_HEALTHY_MS    30000
#define OTA_RESTART_MS    2000    // lets the reply reach the browser
#define OTA_DEADLINE_MS   180000  // pending and still not confirmed: roll back
#define OTA_HANG_MS       240000  // watchdog for a pending image that stops running
#define OTA_REBOOT_MS     15000   // watchdog for a restart that hangs while shutting down
#define LOOP_HANG_MS      120000  // loop() silent this long: restart (longer than any blocking job)
#define LOOP_CHECK_US     5000000
#define OTA_IMAGE_MAGIC   0xE9
#define OTA_CHIP_ESP32S3  9       // chip id at byte 12 of the image header
#define OTA_DESC_MAGIC    0xABCD5432u // application descriptor at byte 32 (bootloaders have none)
#define OTA_HEADER_LEN    36

static AsyncWebServerRequest *otaOwner = NULL;  // the upload being written
static AsyncWebServerRequest *otaDone = NULL;   // the upload that succeeded
static volatile uint32_t otaRestartAt = 0;
static bool otaWebUp = false;
static volatile uint32_t loopBeatAt = 0;  // 0: not watched (start-up, light sleep)

// Tells the Arduino core not to confirm a new image at start-up: otaTickTime() does it
extern "C" bool verifyRollbackLater() { return true; }

static bool otaPending()
{
  esp_ota_img_states_t state;
  return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
         state == ESP_OTA_IMG_PENDING_VERIFY;
}

// RTC watchdog, resets the whole chip after ms; 0 turns it off
static void otaWatchdog(uint32_t ms)
{
  wdt_hal_context_t rtc = RWDT_HAL_CONTEXT_DEFAULT();

  wdt_hal_write_protect_disable(&rtc);
  wdt_hal_disable(&rtc);
  wdt_hal_write_protect_enable(&rtc);
  if (!ms) return;

  wdt_hal_init(&rtc, WDT_RWDT, 0, false);
  wdt_hal_write_protect_disable(&rtc);
  wdt_hal_config_stage(&rtc, WDT_STAGE0, (uint32_t)((uint64_t)ms * rtc_clk_slow_freq_get_hz() / 1000),
                       WDT_STAGE_ACTION_RESET_RTC);
  wdt_hal_enable(&rtc);
  wdt_hal_write_protect_enable(&rtc);
}

// Runs in the esp_timer task, so it still works when loop() is stuck. A confirmed
// firmware restarts; a pending one restarts too, which rolls it back.
static void loopCheck(void *)
{
  uint32_t beat = loopBeatAt;
  // Signed: loop() may beat between the two reads
  if (!beat || (int32_t)(millis() - beat) < LOOP_HANG_MS) return;
  otaWatchdog(OTA_REBOOT_MS);
  Serial.println("[WDT] loop() hang: restarting");
  abort();   // the next start reports a panic reset
}

void otaLoopAlive()
{
  static esp_timer_handle_t timer = NULL;
  loopBeatAt = millis() | 1;
  if (timer) return;

  esp_timer_create_args_t args = {};
  args.callback = loopCheck;
  args.name = "loopwdt";
  if (esp_timer_create(&args, &timer) == ESP_OK)
    esp_timer_start_periodic(timer, LOOP_CHECK_US);
}

void otaLoopPause()
{
  loopBeatAt = 0;
}

void otaBootGuard()
{
  if (!otaPending()) return;
  Serial.println("[OTA] New firmware pending: watchdog armed");
  otaWatchdog(OTA_HANG_MS);
}

// The slot an update goes into, NULL with a single-slot partition table
static const esp_partition_t *otaTarget()
{
  const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
  const esp_partition_t *running = esp_ota_get_running_partition();
  return next && running && next->address != running->address ? next : NULL;
}

// Why the upload starting with these bytes must be refused, NULL if it may be written
static const char *otaCheck(AsyncWebServerRequest *request, const uint8_t *data, size_t len)
{
  // A custom header makes browsers refuse this request coming from another web site
  if (!request->hasHeader("X-OTA-Confirm")) return "not confirmed";
  if (otaRestartAt) return "restarting";
  if (otaOwner || updBusy()) return "another update is running";
  if (!otaTarget()) return "no second app slot: flash this version over USB first";
  if (otaPending()) return "new firmware not confirmed yet: try again in a minute";

  uint32_t desc = 0;
  if (len >= OTA_HEADER_LEN) memcpy(&desc, data + 32, sizeof(desc));
  if (len < OTA_HEADER_LEN || data[0] != OTA_IMAGE_MAGIC) return "not a firmware image";
  if ((data[12] | (data[13] << 8)) != OTA_CHIP_ESP32S3) return "wrong chip: use the v3s firmware";
  if (desc != OTA_DESC_MAGIC) return "not an application image: use ats-mini.ino.bin";
  return NULL;
}

const char *otaRefuseReason()
{
  if (otaRestartAt) return "Restarting";
  if (otaOwner) return "Busy";
  if (!otaTarget()) return "No second slot";
  if (otaPending()) return "Not confirmed yet";
  return NULL;
}

void otaRestartSoon()
{
  otaRestartAt = (millis() + OTA_RESTART_MS) | 1;
}

// Remember the first error in the request (freed with it) and drop the half-written image
static void otaFail(AsyncWebServerRequest *request, const char *why)
{
  Serial.printf("[OTA] Refused: %s\r\n", why);
  if (!request->_tempObject) request->_tempObject = strdup(why);
  if (otaOwner == request) {
    Update.abort();
    otaOwner = NULL;
  }
}

static void otaUpload(AsyncWebServerRequest *request, const String &filename, size_t index,
                      uint8_t *data, size_t len, bool final)
{
  if (request->_tempObject || webIsRemote(request) || !webAdminAllowed(request)) return;

  if (index == 0) {
    const char *why = otaCheck(request, data, len);
    if (why) return otaFail(request, why);
    if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) return otaFail(request, Update.errorString());
    otaOwner = request;
    request->onDisconnect([request] () {
      if (otaOwner == request) {
        Serial.println("[OTA] Upload interrupted");
        Update.abort();
        otaOwner = NULL;
      }
    });
    Serial.println("[OTA] Receiving firmware");
  }
  if (otaOwner != request) return;

  if (len && Update.write(data, len) != len) return otaFail(request, Update.errorString());
  if (final) {
    // Checks the whole image before making it the boot slot
    if (!Update.end(true)) return otaFail(request, Update.errorString());
    Serial.printf("[OTA] %u bytes written, restarting\r\n", (unsigned)(index + len));
    otaOwner = NULL;
    otaDone = request;
    otaRestartAt = (millis() + OTA_RESTART_MS) | 1;
  }
}

void otaRegisterRoutes(AsyncWebServer &server)
{
  otaWebUp = true;

  server.on("/api/ota", HTTP_GET, [] (AsyncWebServerRequest *request) {
    // ?auth=1 makes the browser ask for the password before it starts a long upload
    if (request->hasParam("auth") && !webAdminAllowed(request)) return webAdminRefuse(request);

    const esp_partition_t *target = otaTarget();
    char json[200];
    snprintf(json, sizeof(json),
             "{\"version\":\"%d.%02d\",\"built\":\"%s\",\"slot\":\"%s\",\"max\":%u,\"pending\":%s}",
             VER_APP / 100, VER_APP % 100, getBuildInfo(), esp_ota_get_running_partition()->label,
             target ? (unsigned)target->size : 0u, otaPending() ? "true" : "false");
    request->send(200, "application/json", json);
  });

  server.on("/api/ota", HTTP_POST, [] (AsyncWebServerRequest *request) {
    if (!webAdminAllowed(request)) return webAdminRefuse(request);
    if (otaDone == request) {
      otaDone = NULL;
      request->send(200, "application/json", "{\"ok\":true}");
      return;
    }
    const char *why = request->_tempObject ? (const char *)request->_tempObject : "no file received";
    char json[160];
    snprintf(json, sizeof(json), "{\"ok\":false,\"error\":\"%s\"}", why);
    request->send(400, "application/json", json);
  }, otaUpload);
}

bool otaUnconfirmed() { return otaPending(); }

void otaTickTime()
{
  if (otaRestartAt && (int32_t)(millis() - otaRestartAt) >= 0)
  {
    otaWatchdog(OTA_REBOOT_MS);
    ESP.restart();
  }

  static uint32_t checkedAt = 0, healthyAt = 0;
  static bool done = false;
  if (done || millis() - checkedAt < 1000) return;
  checkedAt = millis();

  // A hotspot nobody has joined proves nothing, unless the radio is set to hotspot only
  bool reachable = otaWebUp && (WiFi.status() == WL_CONNECTED ||
    ((WiFi.getMode() & WIFI_MODE_AP) && (wifiModeIdx == NET_AP_ONLY || WiFi.softAPgetStationNum() > 0)));

  if (!reachable) {
    healthyAt = 0;
  } else if (!healthyAt) {
    healthyAt = checkedAt | 1;
  } else if (checkedAt - healthyAt >= OTA_HEALTHY_MS) {
    done = true;
    if (otaPending() && esp_ota_mark_app_valid_cancel_rollback() == ESP_OK)
      Serial.println("[OTA] New firmware confirmed");
    otaWatchdog(0);
    return;
  }

  if (!healthyAt && checkedAt >= OTA_DEADLINE_MS && otaPending())
  {
    Serial.println("[OTA] New firmware not reachable: rolling back");
    Serial.flush();
    esp_ota_mark_app_invalid_rollback_and_reboot();   // returns only without an image to go back to
    done = true;
    otaWatchdog(0);
  }
}

#endif // BOARD_V3S
