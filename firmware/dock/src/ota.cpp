#include "ota.h"
#include <Update.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>
#include <time.h>
#include "cloud.h"
#include "compat.h"
#include "identity.h"
#include "iv_tracer.h"
#include "outputs.h"
#include "robot.h"
#include "version.h"
#include "mqtt.h"
#include "../../common/nexify_crypto.h"

static const uint8_t MAX_BOOTS = 3;                 // unconfirmed boots before rolling back
// A new build must reach the cloud within 15 minutes of Wi-Fi being up (an
// outage at the site doesn't count against it), and within 6 hours at most.
static const uint32_t CONFIRM_WINDOW_MS = 15UL * 60UL * 1000UL;
static const uint32_t CONFIRM_HARD_MS = 6UL * 3600UL * 1000UL;
static const uint32_t RETRY_AFTER_FAIL_MS = 10UL * 60UL * 1000UL;
static const uint32_t STALL_MS = 20000;             // no bytes for this long: give up

struct Offer {
  bool set = false;
  String version, path, sha;
  uint32_t size = 0;
};
static Offer offer;
static bool busy = false;
static bool unconfirmed = false;                    // running a build that has not proven itself yet
static uint32_t lastFailMs = 0;
static bool failedOnce = false;
static String lastResult = "none";
static uint32_t onlineMs = 0, lastTickMs = 0;       // Wi-Fi-up time while unconfirmed

static Preferences nv;                              // namespace "ota": pending, boots, bad

static String jsonSafe(String s) {
  s.replace("\\", "/");
  s.replace("\"", "'");
  if (s.length() > 120) s = s.substring(0, 120);
  return s;
}

// Same shape as app.cpp's events; ends up in the upload queue.
static void report(const char *status, const String &version, const String &detail) {
  uint32_t t = time(nullptr);
  if (t < 1700000000) return;
  String data = String("{\"version\":\"") + jsonSafe(version) + "\",\"status\":\"" + status + "\"";
  if (detail.length()) data += String(",\"detail\":\"") + jsonSafe(detail) + "\"";
  data += ",\"running\":\"" FW_VERSION "\"}";
  cloudQueue(String("{\"k\":\"e\",\"t\":") + t + ",\"type\":\"ota\",\"data\":" + data + "}");
}

static void restartNow() {
  cloudSaveQueue();               // events written to flash, sent after the reboot
  outputsAllOff();
  Serial.println("[ota] restarting");
  Serial.flush();
  delay(200);
  ESP.restart();
}

// Switch back to the other app slot (the build we came from).
static void rollBack(const char *why) {
  const esp_partition_t *running = esp_ota_get_running_partition();
  const esp_partition_t *other = esp_ota_get_next_update_partition(running);
  esp_app_desc_t desc;
  if (!other || esp_ota_get_partition_description(other, &desc) != ESP_OK) {
    Serial.printf("[ota] can't roll back (%s): no previous build; keeping this one\n", why);
    nv.remove("pending");
    nv.putUChar("boots", 0);
    unconfirmed = false;
    return;
  }
  Serial.printf("[ota] rolling back to the previous build: %s\n", why);
  nv.putString("bad", FW_VERSION);
  nv.remove("pending");
  nv.putUChar("boots", 0);
  report("rolled_back", FW_VERSION, why);
  nv.putString("report", FW_VERSION);   // the older build says so once it is online, in case this event is lost
  if (esp_ota_set_boot_partition(other) != ESP_OK) {
    Serial.println("[ota] switching slots failed");
    return;
  }
  restartNow();
}

void otaBootCheck() {
  nv.begin("ota", false);
  String pending = nv.getString("pending", "");
  if (!pending.length()) return;
  if (pending != FW_VERSION) {
    // We were meant to boot the new build but are on another one: the
    // bootloader refused it. Remember it as bad and say so once online.
    Serial.printf("[ota] %s did not start; still on " FW_VERSION "\n", pending.c_str());
    nv.putString("bad", pending);
    nv.remove("pending");
    nv.putUChar("boots", 0);
    lastResult = "rolled back from " + pending;
    // Queued later in otaTick() once the clock is set.
    offer.set = false;
    failedOnce = true;
    lastFailMs = millis();
    nv.putString("report", pending);
    return;
  }
  uint8_t boots = nv.getUChar("boots", 0) + 1;
  nv.putUChar("boots", boots);
  unconfirmed = true;
  Serial.printf("[ota] new build " FW_VERSION ", unconfirmed boot %u of %u\n", boots, MAX_BOOTS);
  if (boots > MAX_BOOTS) rollBack("The new build restarted too often before reaching the cloud.");
}

void otaConfirm() {
  if (!unconfirmed) return;
  unconfirmed = false;
  nv.remove("pending");
  nv.putUChar("boots", 0);
  esp_ota_mark_app_valid_cancel_rollback();   // harmless if the bootloader doesn't track it
  lastResult = "running " FW_VERSION ", confirmed";
  Serial.println("[ota] build " FW_VERSION " confirmed: it reached the cloud");
}

bool otaBusy() { return busy; }

void otaOffer(const char *version, const char *path, uint32_t size, const char *sha256) {
  if (!version || !*version || !path || !*path || !sha256 || strlen(sha256) != 64) return;
  if (!strcmp(version, FW_VERSION)) return;
  if (nv.getString("bad", "") == version) return;      // rolled back from this one before
  if (path[0] != '/' || strstr(path, "..")) return;
  const esp_partition_t *slot = esp_ota_get_next_update_partition(nullptr);
  if (!slot || size == 0 || size > slot->size) {
    if (!offer.set || offer.version != version) Serial.printf("[ota] %s does not fit the update slot\n", version);
    return;
  }
  if (offer.set && offer.version == version) return;
  offer.set = true;
  offer.version = version;
  offer.path = path;
  offer.size = size;
  offer.sha = sha256;
  offer.sha.toLowerCase();
  Serial.printf("[ota] update to %s offered (%u bytes)\n", version, size);
}

static bool download(String &err) {
  WiFiClientSecure client;
  client.setInsecure();               // the SHA-256 check below is what protects the image
  HTTPClient http;
  http.setTimeout(STALL_MS);
  http.setConnectTimeout(8000);
  String url = String(identityApiBase()) + offer.path;
  if (!http.begin(client, url)) { err = "Bad update URL."; return false; }
  uint32_t ts = time(nullptr);
  char sig[65];
  nxSignUpload(identityKey(), ts, "", 0, sig);
  http.addHeader("x-device-id", identityId());
  http.addHeader("x-ts", String(ts));
  http.addHeader("x-sig", sig);
  watchdogFeed();
  int code = http.GET();
  if (code != 200) { err = "Download refused: HTTP " + String(code) + "."; http.end(); return false; }
  int len = http.getSize();
  if (len >= 0 && (uint32_t)len != offer.size) {
    err = "Size mismatch: " + String(len) + " bytes, expected " + String(offer.size) + ".";
    http.end();
    return false;
  }
  if (!Update.begin(offer.size, U_FLASH)) {
    err = String("Can't start the update: ") + Update.errorString();
    http.end();
    return false;
  }
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  WiFiClient *s = http.getStreamPtr();
  static uint8_t buf[2048];
  uint32_t got = 0, lastData = millis(), lastPct = 0;
  while (got < offer.size) {
    watchdogFeed();
    size_t avail = s->available();
    if (!avail) {
      if (!http.connected() && !s->available()) break;
      if (millis() - lastData > STALL_MS) break;
      delay(2);
      continue;
    }
    size_t want = avail < sizeof(buf) ? avail : sizeof(buf);
    if (want > offer.size - got) want = offer.size - got;
    int n = s->readBytes(buf, want);
    if (n <= 0) continue;
    mbedtls_sha256_update(&sha, buf, n);
    if (Update.write(buf, n) != (size_t)n) {
      err = String("Flash write failed: ") + Update.errorString();
      Update.abort();
      mbedtls_sha256_free(&sha);
      http.end();
      return false;
    }
    got += n;
    lastData = millis();
    uint32_t pct = (uint64_t)got * 100 / offer.size;
    if (pct >= lastPct + 10) { lastPct = pct; Serial.printf("[ota] %u%%\n", pct); }
  }
  http.end();
  uint8_t digest[32];
  mbedtls_sha256_finish(&sha, digest);
  mbedtls_sha256_free(&sha);
  if (got != offer.size) {
    Update.abort();
    err = "Download stopped at " + String(got) + " of " + String(offer.size) + " bytes.";
    return false;
  }
  char hex[65];
  for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", digest[i]);
  if (offer.sha != hex) {
    Update.abort();
    err = "SHA-256 mismatch: the image is damaged or not the one offered.";
    return false;
  }
  if (!Update.end(true)) {           // validates the image and sets it as the boot slot
    err = String("The image was rejected: ") + Update.errorString();
    return false;
  }
  return true;
}

void otaTick() {
  // Tell the cloud about a build the bootloader refused (found at boot).
  if (time(nullptr) > 1700000000) {
    String r = nv.getString("report", "");
    if (r.length()) {
      report("rolled_back", r, "The dock went back to " FW_VERSION ".");
      nv.remove("report");
    }
  }
  uint32_t nowMs = millis();
  if (unconfirmed) {
    if (cloudWifiUp() && lastTickMs) onlineMs += nowMs - lastTickMs;
    lastTickMs = nowMs;
    if (onlineMs > CONFIRM_WINDOW_MS) {
      rollBack("The new build could not reach the cloud within 15 minutes of Wi-Fi being up.");
      return;
    }
    if (nowMs > CONFIRM_HARD_MS) {
      rollBack("The new build could not reach the cloud within 6 hours.");
      return;
    }
  }
  if (!offer.set || busy) return;
  if (failedOnce && millis() - lastFailMs < RETRY_AFTER_FAIL_MS) return;
  if (unconfirmed) return;                        // prove this build before taking another
  if (robotBusy() || tracerBusy() || !cloudWifiUp() || !cloudTimeOk()) return;
  if (!strlen(identityApiBase()) || !identityHasV2Key()) return;

  busy = true;
  outputsAllOff();
  mqttPause();                                    // free its TLS memory; it reconnects afterwards
  Serial.printf("[ota] downloading %s\n", offer.version.c_str());
  watchdogAllow(STALL_MS + 10000);
  String err;
  bool ok = download(err);
  busy = false;
  if (!ok) {
    Serial.printf("[ota] failed: %s\n", err.c_str());
    lastResult = "failed: " + err;
    report("failed", offer.version, err);
    failedOnce = true;
    lastFailMs = millis();
    offer.set = false;                            // the next upload reply offers it again
    return;
  }
  Serial.printf("[ota] %s installed\n", offer.version.c_str());
  nv.putString("pending", offer.version);
  nv.putUChar("boots", 0);
  report("installed", offer.version, String("From " FW_VERSION "."));
  restartNow();
}

void otaPrint(Stream &s) {
  const esp_partition_t *run = esp_ota_get_running_partition();
  s.printf("firmware   " FW_VERSION " in %s%s\n", run ? run->label : "?", unconfirmed ? " (unconfirmed)" : "");
  s.printf("update     %s\n", offer.set ? (offer.version + " waiting").c_str() : "none waiting");
  s.printf("last       %s\n", lastResult.c_str());
  String bad = nv.getString("bad", "");
  if (bad.length()) s.printf("refused    %s (rolled back from it)\n", bad.c_str());
}
