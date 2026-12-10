#include "cloud.h"
#include <WiFi.h>
#include <WiFiManager.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include "app.h"
#include <time.h>
#include <vector>
#include "config.h"
#include "robot.h"
#include "iv_tracer.h"
#include "compat.h"
#include "outputs.h"
#include "identity.h"
#include "../../common/nexify_crypto.h"

#if __has_include("secrets.h")
#include "secrets.h"
#endif
#ifndef SETUP_AP_PASSWORD
#define SETUP_AP_PASSWORD "nexify2026"
#endif

#include "version.h"
#include "ota.h"
#include "mqtt.h"

static std::vector<String> pending;          // in RAM, not yet sent
static const size_t PENDING_MAX = 40;
static const int CHUNK_LINES = 25;
static bool fsOk = false;
static bool lastOk = false;
static uint32_t lastUpload = 0, lastSky = 0, lastWifiTry = 0, lastWhoami = 0, lastCmdPoll = 0;
static const uint32_t CMD_POLL_MS = 10000;
static bool claimed = false;

// Sky data: hourly instant values for today and tomorrow.
static uint32_t skyT[48];
static float skyG[48];
static int skyN = 0;
static uint32_t skyFetchedMs = 0;

bool cloudWifiUp() { return WiFi.status() == WL_CONNECTED; }
bool cloudTimeOk() { return time(nullptr) > 1700000000; }
bool cloudLastUploadOk() { return lastOk; }

uint32_t cloudQueuedOnDisk() {
  if (!fsOk || !LittleFS.exists(QUEUE_FILE)) return 0;
  File f = LittleFS.open(QUEUE_FILE, "r");
  uint32_t s = f ? f.size() : 0;
  if (f) f.close();
  return s;
}

void cloudStartPortal() {
  outputsAllOff();
  watchdogAllow(200000);
  WiFiManager wm;
  wm.setConfigPortalTimeout(180);
  wm.startConfigPortal("Nexify-Dock", SETUP_AP_PASSWORD);
}

void cloudBegin() {
  fsOk = LittleFS.begin(true);
  if (!fsOk) Serial.println("[cloud] LittleFS mount failed: offline queue disabled");

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);           // keep the radio awake for ESP-NOW
  WiFiManager wm;
  wm.setConfigPortalTimeout(180); // 3 min, then carry on offline
  wm.setConnectTimeout(20);
  watchdogFeed();
  bool ok = wm.autoConnect("Nexify-Dock", SETUP_AP_PASSWORD);
  Serial.printf("[cloud] Wi-Fi %s\n", ok ? WiFi.SSID().c_str() : "not connected (offline mode)");
  if (!ok) WiFi.mode(WIFI_STA);   // portal timed out: make sure we are back in STA for ESP-NOW

  configTzTime(TZ_INFO, "pool.ntp.org", "time.google.com");
}

static void appendToDisk(const std::vector<String> &lines) {
  if (!fsOk || lines.empty()) return;
  if (cloudQueuedOnDisk() > QUEUE_MAX_BYTES) {
    // Full: drop the oldest half. Recent data matters more than old.
    File in = LittleFS.open(QUEUE_FILE, "r");
    File out = LittleFS.open("/queue.tmp", "w");
    size_t half = in.size() / 2;
    in.seek(half);
    in.readStringUntil('\n');      // skip a partial line
    while (in.available()) out.println(in.readStringUntil('\n'));
    in.close(); out.close();
    LittleFS.remove(QUEUE_FILE);
    LittleFS.rename("/queue.tmp", QUEUE_FILE);
  }
  File f = LittleFS.open(QUEUE_FILE, "a");
  if (!f) return;
  for (const String &l : lines) f.println(l);
  f.close();
}

// Before a restart: keep what is in RAM.
void cloudSaveQueue() {
  appendToDisk(pending);
  pending.clear();
}

void cloudQueue(const String &line) {
  pending.push_back(line);
  if (pending.size() >= PENDING_MAX) { appendToDisk(pending); pending.clear(); }
}

// POST to the API, signed. Returns the HTTP status (negative on a network
// error) and, if `reply` is given, the response body.
static int request(const char *path, const String &body, String *reply = nullptr, uint16_t timeoutMs = 8000) {
  const char *base = identityApiBase();
  if (!strlen(base) || !strlen(identityKey())) return -1;
  WiFiClientSecure client;
  // Prototype: TLS without certificate pinning. The HMAC signature still
  // authenticates us. For production, pin the server's root CA here.
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(timeoutMs);
  http.setConnectTimeout(timeoutMs < 5000 ? timeoutMs : 5000);
  String url = String(base) + path;
  if (!http.begin(client, url)) return -1;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("x-device-id", identityId());
  if (identityHasV2Key()) {
    // v2: HMAC over "<ts>.<body>"; the key itself never leaves the dock.
    uint32_t ts = time(nullptr);
    char sig[65];
    nxSignUpload(identityKey(), ts, body.c_str(), body.length(), sig);
    http.addHeader("x-ts", String(ts));
    http.addHeader("x-sig", sig);
  } else {
    http.addHeader("x-device-key", identityKey());   // v1 web route
  }
  int code = http.POST(body);
  if (reply && code > 0) *reply = http.getString();
  http.end();
  return code;
}

// The Rust API's reply can carry console commands, {"commands":[{"id","kind"}]},
// and a firmware update, {"ota":{"version","size","sha256","path"}}.
static void handleReply(const String &reply) {
  bool cmds = reply.indexOf("\"commands\":[{") >= 0;
  bool ota = reply.indexOf("\"ota\":{") >= 0;
  if (!cmds && !ota) return;
  JsonDocument filter;
  filter["commands"][0]["id"] = true;
  filter["commands"][0]["kind"] = true;
  filter["ota"] = true;
  JsonDocument d;
  if (deserializeJson(d, reply, DeserializationOption::Filter(filter))) return;
  for (JsonObject c : d["commands"].as<JsonArray>()) {
    const char *id = c["id"] | "";
    const char *kind = c["kind"] | "";
    if (*id && *kind) appHandleCommand(id, kind);
  }
  JsonObject o = d["ota"];
  if (!o.isNull()) otaOffer(o["version"] | "", o["path"] | "", o["size"] | 0u, o["sha256"] | "");
}

int cloudSignedPost(const char *path, const String &body, String *reply, uint16_t timeoutMs) {
  if (!identityHasV2Key()) return -1;
  return request(path, body, reply, timeoutMs);
}

static bool post(const String &body, uint16_t timeoutMs = 8000) {
  String reply;
  // MQTT first when this dock has its certificate and the link is up.
  if (identityHasV2Key() && mqttRequest(body, reply, timeoutMs < 4000 ? timeoutMs : 4000)) {
    handleReply(reply); otaConfirm();
    return true;
  }
  // v2 key → Rust API; v1 key → the old Next.js route.
  int code = request(identityHasV2Key() ? "/v1/ingest" : "/api/ingest", body, &reply, timeoutMs);
  if (code < 200 || code >= 300) Serial.printf("[cloud] upload failed: HTTP %d\n", code);
  else { handleReply(reply); otaConfirm(); }
  return code >= 200 && code < 300;
}

static String wrap(const std::vector<String> &lines) {
  String body;
  size_t len = 64;
  for (const String &l : lines) len += l.length() + 1;
  body.reserve(len);
  body = "{\"device\":\"";
  body += identityId();
  body += "\",\"fw\":\"" FW_VERSION "\",\"items\":[";
  for (size_t k = 0; k < lines.size(); k++) { if (k) body += ','; body += lines[k]; }
  body += "]}";
  return body;
}

// Send the oldest chunk of the disk queue. Returns true if something was sent.
static bool flushDiskChunk() {
  if (!fsOk || !LittleFS.exists(QUEUE_FILE)) return false;
  File in = LittleFS.open(QUEUE_FILE, "r");
  if (!in || in.size() == 0) { if (in) in.close(); LittleFS.remove(QUEUE_FILE); return false; }
  std::vector<String> lines;
  while (in.available() && (int)lines.size() < CHUNK_LINES) {
    String l = in.readStringUntil('\n'); l.trim();
    if (l.length()) lines.push_back(l);
  }
  size_t consumed = in.position();
  in.close();
  watchdogFeed();
  lastOk = post(wrap(lines));
  if (!lastOk) return true;
  // Remove the sent lines.
  in = LittleFS.open(QUEUE_FILE, "r");
  in.seek(consumed);
  File out = LittleFS.open("/queue.tmp", "w");
  uint8_t buf[256];
  while (in.available()) { size_t n = in.read(buf, sizeof(buf)); out.write(buf, n); }
  in.close(); out.close();
  LittleFS.remove(QUEUE_FILE);
  LittleFS.rename("/queue.tmp", QUEUE_FILE);
  return true;
}

static void fetchSky() {
  // Open-Meteo azimuth: 0 = south, −90 = east, 90 = west.
  float omAz = PANEL_AZIMUTH_DEG - 180.0f;
  char url[320];
  snprintf(url, sizeof(url),
    "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f"
    "&hourly=global_tilted_irradiance_instant&tilt=%.0f&azimuth=%.0f"
    "&forecast_days=2&timeformat=unixtime&timezone=GMT",
    SITE_LAT, SITE_LON, PANEL_TILT_DEG, omAz);
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(client, url)) return;
  int code = http.GET();
  if (code != 200) { http.end(); Serial.printf("[sky] Open-Meteo HTTP %d\n", code); return; }
  JsonDocument filter;
  filter["hourly"]["time"] = true;
  filter["hourly"]["global_tilted_irradiance_instant"] = true;
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (err) { Serial.printf("[sky] parse error %s\n", err.c_str()); return; }
  JsonArray t = doc["hourly"]["time"], g = doc["hourly"]["global_tilted_irradiance_instant"];
  int n = 0;
  for (size_t k = 0; k < t.size() && k < g.size() && n < 48; k++) {
    if (g[k].isNull()) continue;
    skyT[n] = t[k].as<uint32_t>(); skyG[n] = g[k].as<float>(); n++;
  }
  skyN = n;
  skyFetchedMs = millis();
  Serial.printf("[sky] %d hourly values\n", n);
}

float skyIrradianceNow() {
  if (skyN < 2 || !cloudTimeOk() || millis() - skyFetchedMs > 3UL * 3600UL * 1000UL) return NAN;
  uint32_t now = time(nullptr);
  for (int k = 0; k < skyN - 1; k++) {
    if (now >= skyT[k] && now < skyT[k + 1]) {
      float f = (float)(now - skyT[k]) / (skyT[k + 1] - skyT[k]);
      return skyG[k] + f * (skyG[k + 1] - skyG[k]);
    }
  }
  return NAN;
}

bool skyOk() { return !isnan(skyIrradianceNow()); }

void cloudTick() {
  uint32_t now = millis();
  if (tracerBusy()) return;
  // Keep the MQTT link alive; connecting or enrolling (a few seconds of TLS)
  // only while the robot is parked and no update is downloading.
  mqttTick(!robotBusy() && !otaBusy());
  if (mqttTakePoke()) { lastUpload = 0; lastCmdPoll = 0; }   // a command is waiting: upload now
  // While the carriage moves the robot task (higher priority) watches the
  // limit switches, so the main loop may talk to the network, but only
  // briefly: every 10 s, a short upload whose reply can carry "stop".
  if (robotBusy()) {
    if (cloudWifiUp() && identityHasV2Key() && cloudTimeOk() && now - lastCmdPoll > CMD_POLL_MS) {
      lastCmdPoll = now; watchdogFeed();
      std::vector<String> batch;
      batch.swap(pending);
      if (!post(wrap(batch), 2500)) for (auto &l : batch) pending.push_back(l);
    }
    return;
  }

  if (!cloudWifiUp()) {
    if (now - lastWifiTry > 60000) { lastWifiTry = now; WiFi.reconnect(); }
    lastOk = false;
    if (now - lastUpload > UPLOAD_INTERVAL_MS && !pending.empty()) {
      lastUpload = now; appendToDisk(pending); pending.clear();
    }
    return;
  }

  if (identityHasV2Key() && cloudTimeOk() && (lastWhoami == 0 || now - lastWhoami > 3600000UL)) {
    lastWhoami = now; watchdogFeed();
    String r;
    if (request("/v1/device/whoami", "{}", &r) == 200) {
      JsonDocument d;
      if (!deserializeJson(d, r)) { claimed = d["claimed"] | false; mqttServerOffers(d["mqtt"] | false); }
    }
  }

  if (cloudTimeOk() && (lastSky == 0 || now - lastSky > SKY_INTERVAL_MS)) {
    lastSky = now; watchdogFeed(); fetchSky();
  }

  if (now - lastUpload < UPLOAD_INTERVAL_MS) return;
  // Uploads are signed with the time: until internet time arrives (a few
  // seconds after Wi-Fi), the API would refuse them. Keep them for later.
  if (!cloudTimeOk()) return;
  lastUpload = now;
  watchdogFeed();
  if (flushDiskChunk()) return;            // catch up on old data first, one chunk per tick
  if (pending.empty()) return;
  std::vector<String> batch;
  batch.swap(pending);
  lastOk = post(wrap(batch));
  if (!lastOk) appendToDisk(batch);
}

bool cloudClaimed() { return claimed; }

bool cloudRequestClaimCode(String &code, String &url, uint16_t &expiresS, String &message) {
  if (!identityHasV2Key()) { message = "Not provisioned: run provision.py"; return false; }
  if (!cloudWifiUp()) { message = "Dock is offline: check Wi-Fi"; return false; }
  if (!cloudTimeOk()) { message = "Clock not set yet: try in a minute"; return false; }
  if (robotBusy() || tracerBusy()) { message = "Busy: try when the robot is parked"; return false; }
  watchdogFeed();
  String r;
  int st = request("/v1/device/claim-code", "{}", &r);
  JsonDocument d;
  deserializeJson(d, r);
  if (st == 200) {
    code = (const char *)(d["code"] | "");
    url = (const char *)(d["url"] | "");
    expiresS = d["expires_in"] | 900;
    return code.length() > 0;
  }
  if (st == 409) claimed = true;
  message = st == 409 ? "Already added to a site" : (st == 401 ? "Cloud rejected this dock's key" : "Cloud unreachable");
  return false;
}
