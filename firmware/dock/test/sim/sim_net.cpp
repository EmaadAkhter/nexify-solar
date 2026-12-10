// sim_net.cpp — Wi-Fi, the setup hotspot, internet time, the Nexify API and
// Open-Meteo, NVS (Preferences), LittleFS and ESP-NOW.
#include "sim.h"
#include "sim_internal.h"
#include <WiFi.h>
#include <WiFiManager.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <esp_sntp.h>
#include <esp_now.h>
#include <ArduinoJson.h>
#include <memory>
#include "../../../common/nexify_crypto.h"

namespace sim {
Server srv;
std::map<std::string, std::string> nvs, files;
const char *SIM_KEY = "5f3a9c0e7b1d24e68a0c3f5b7d9e1a2c";
const char *SIM_API = "https://api.nexify.test";
static bool connected = false;
static uint64_t reconnectAt = 0;
static bool sntpOn = false;
static uint64_t nextSync = 0;
static sntp_sync_time_cb_t sntpCb = nullptr;
static int cmdSeq = 0;

static bool wifiUp() { return connected && cfg.wifiAp; }

void netAdvance() {
  if (connected && !cfg.wifiAp) connected = false;
  if (!connected && reconnectAt && nowUs >= reconnectAt) { reconnectAt = 0; if (cfg.wifiAp && W.wifiSaved) connected = true; }
  if (sntpOn && nowUs >= nextSync) {
    if (wifiUp()) {
      int64_t tru = trueUnixUs() + (int64_t)(gauss() * 20000);
      sysBaseUs = tru - (int64_t)nowUs;
      nextSync = nowUs + 3600ULL * 1000000;
      if (sntpCb) { struct timeval tv = {(time_t)(tru / 1000000), 0}; sntpCb(&tv); }
    } else {
      nextSync = nowUs + 15ULL * 1000000;
    }
  }
}

void netBootInit() { connected = false; reconnectAt = 0; sntpOn = false; sntpCb = nullptr; }

std::string serverQueueCommand(const char *kind) {
  char id[40];
  snprintf(id, sizeof id, "c0ffee00-0000-4000-8000-%012d", ++cmdSeq + (int)srv.ev.size() * 1000);
  srv.queued.push_back({id, kind});
  if (!strcmp(kind, "clean")) lastManualCmd = trueUnix();
  return id;
}

int countEvents(const char *type, const char *contains, double since) {
  int n = 0;
  for (auto &e : srv.ev)
    if (e.type == type && e.t >= since && (!contains || e.data.find(contains) != std::string::npos)) n++;
  return n;
}

static int serve(const std::string &url, const std::vector<std::pair<std::string, std::string>> &hdr,
                 const std::string &body, std::string &reply) {
  auto h = [&](const char *k) { for (auto &p : hdr) if (p.first == k) return p.second; return std::string(); };
  std::string path = url.substr(strlen(SIM_API));
  // Every API call is signed like the real backend checks it (domain/src/auth.rs).
  std::string ts = h("x-ts"), sig = h("x-sig");
  char want[65];
  nxSignUpload(SIM_KEY, (uint32_t)strtoul(ts.c_str(), nullptr, 10), body.c_str(), body.size(), want);
  if (sig != want || fabs(strtod(ts.c_str(), nullptr) - trueUnix()) > 300) {
    srv.rejected++;
    reply = "{\"error\":\"unauthorized\"}";
    return 401;
  }
  if (path == "/v1/device/whoami") { reply = "{\"claimed\":true,\"mqtt\":false}"; return 200; }
  if (path == "/v1/device/claim-code") { reply = "{\"code\":\"K7P2QX\",\"url\":\"https://nexify.test/claim\",\"expires_in\":900}"; return 200; }
  if (path != "/v1/ingest") { reply = "{}"; return 404; }
  JsonDocument d;
  if (deserializeJson(d, body)) { srv.badItems++; reply = "{}"; return 400; }
  srv.uploads++;
  double now = trueUnix();
  for (JsonObject it : d["items"].as<JsonArray>()) {
    const char *k = it["k"] | "";
    double t = it["t"] | 0.0;
    if (t < 1.7e9 || t > now + 300) srv.staleItems++;
    if (!strcmp(k, "r")) {
      srv.readings++;
      if (it["vd"].isNull() || it["p"].isNull() || it["gc"].isNull()) srv.badItems++;
      if (t >= srv.lastReadingT) { srv.lastReadingT = t; srv.lastVerdict = (const char *)(it["vd"] | ""); }
    } else if (!strcmp(k, "s")) {
      srv.sweeps++;
      if (it["v"].as<JsonArray>().size() != it["i"].as<JsonArray>().size() || it["v"].as<JsonArray>().size() < 10) srv.badItems++;
    } else if (!strcmp(k, "e")) {
      srv.events++;
      std::string data;
      serializeJson(it["data"], data);
      srv.ev.push_back({t, (const char *)(it["type"] | ""), data});
    } else srv.badItems++;
  }
  reply = "{\"ok\":true";
  if (!srv.queued.empty()) {
    reply += ",\"commands\":[";
    for (size_t k = 0; k < srv.queued.size(); k++)
      reply += std::string(k ? "," : "") + "{\"id\":\"" + srv.queued[k].first + "\",\"kind\":\"" + srv.queued[k].second + "\"}";
    reply += "]";
    srv.queued.clear();
  }
  reply += "}";
  return 200;
}

double forecastPoa(double t);
static std::string openMeteo() {
  double day = floor(trueUnix() / 86400.0) * 86400.0;
  std::string t = "[", g = "[";
  for (int k = 0; k < 48; k++) {
    double at = day + k * 3600;
    char b[32];
    snprintf(b, sizeof b, "%s%.0f", k ? "," : "", at); t += b;
    snprintf(b, sizeof b, "%s%.1f", k ? "," : "", forecastPoa(at)); g += b;
  }
  return "{\"latitude\":19.07,\"hourly\":{\"time\":" + t + "],\"global_tilted_irradiance_instant\":" + g + "]}}";
}
}  // namespace sim

using namespace sim;

// ------------------------------------------------------------------ Wi-Fi
WiFiClass WiFi;
wl_status_t WiFiClass::status() { return wifiUp() ? WL_CONNECTED : WL_DISCONNECTED; }
bool WiFiClass::reconnect() { if (!connected && !reconnectAt) reconnectAt = nowUs + 4000000; return true; }
String WiFiClass::SSID() { return wifiUp() ? "HomeNet" : ""; }
String WiFiClass::macAddress() { return "24:6F:28:AB:CD:01"; }
uint8_t *WiFiClass::macAddress(uint8_t *m) { const uint8_t a[6] = {0x24, 0x6f, 0x28, 0xab, 0xcd, 0x01}; memcpy(m, a, 6); return m; }

static bool portal(double timeoutS) {
  bool phone = !W.wifiSaved && cfg.phoneJoinsPortalS >= 0 && cfg.phoneJoinsPortalS < timeoutS && cfg.wifiAp;
  delay((uint32_t)((phone ? cfg.phoneJoinsPortalS : timeoutS) * 1000));
  if (phone) { W.wifiSaved = true; delay(3000); connected = true; return true; }
  return false;
}
bool WiFiManager::autoConnect(const char *, const char *) {
  if (W.wifiSaved) {
    if (cfg.wifiAp) { delay(3000); connected = true; return true; }
    delay(20000);                          // connect timeout, then the hotspot
  }
  return portal(180);
}
bool WiFiManager::startConfigPortal(const char *, const char *) { return portal(180); }

void configTzTime(const char *tz, const char *, const char *, const char *) {
  setenv("TZ", tz, 1);
  tzset();
  sntpOn = true;
  nextSync = nowUs + 1500000;
}
void sntp_set_time_sync_notification_cb(sntp_sync_time_cb_t cb) { sntpCb = cb; }

// ------------------------------------------------------------------ HTTP
int HTTPClient::POST(const String &body) {
  if (!wifiUp()) { delay(100); return -1; }
  if (!cfg.serverUp || url_.rfind(SIM_API, 0) != 0) { delay(std::min<uint32_t>(timeout_, 5000)); return -1; }
  delay(700 + body.length() / 50);
  int code = serve(url_, headers_, body.str(), reply_);
  return code;
}
int HTTPClient::GET() {
  if (!wifiUp()) { delay(100); return -1; }
  delay(600);
  if (url_.find("api.open-meteo.com") != std::string::npos) { reply_ = openMeteo(); return 200; }
  return 404;
}

// ------------------------------------------------------------------ Preferences (NVS)
bool Preferences::begin(const char *ns, bool ro) { ns_ = ns; ro_ = ro; return true; }
static std::string K(const std::string &ns, const char *k) { return ns + "/" + k; }
size_t Preferences::getBytesLength(const char *k) { auto it = nvs.find(K(ns_, k)); return it == nvs.end() ? 0 : it->second.size(); }
size_t Preferences::getBytes(const char *k, void *buf, size_t n) {
  auto it = nvs.find(K(ns_, k));
  if (it == nvs.end()) return 0;
  size_t m = std::min(n, it->second.size());
  memcpy(buf, it->second.data(), m);
  return m;
}
size_t Preferences::putBytes(const char *k, const void *buf, size_t n) {
  if (ro_) return 0;
  nvs[K(ns_, k)] = std::string((const char *)buf, n);
  return n;
}
String Preferences::getString(const char *k, const String &d) { auto it = nvs.find(K(ns_, k)); return it == nvs.end() ? d : String(it->second); }
size_t Preferences::putString(const char *k, const String &v) { return putBytes(k, v.c_str(), v.length()); }
template <typename T> static T getT(Preferences &p, const char *k, T d) { T v; return p.getBytesLength(k) == sizeof(T) && p.getBytes(k, &v, sizeof v) ? v : d; }
uint16_t Preferences::getUShort(const char *k, uint16_t d) { return getT(*this, k, d); }
size_t Preferences::putUShort(const char *k, uint16_t v) { return putBytes(k, &v, sizeof v); }
uint32_t Preferences::getUInt(const char *k, uint32_t d) { return getT(*this, k, d); }
size_t Preferences::putUInt(const char *k, uint32_t v) { return putBytes(k, &v, sizeof v); }
uint8_t Preferences::getUChar(const char *k, uint8_t d) { return getT(*this, k, d); }
size_t Preferences::putUChar(const char *k, uint8_t v) { return putBytes(k, &v, sizeof v); }
bool Preferences::getBool(const char *k, bool d) { return getT<uint8_t>(*this, k, d) != 0; }
size_t Preferences::putBool(const char *k, bool v) { uint8_t b = v; return putBytes(k, &b, 1); }
bool Preferences::remove(const char *k) { return !ro_ && nvs.erase(K(ns_, k)) > 0; }
bool Preferences::isKey(const char *k) { return nvs.count(K(ns_, k)) > 0; }
bool Preferences::clear() {
  if (ro_) return false;
  std::string p = ns_ + "/";
  for (auto it = nvs.begin(); it != nvs.end();) it = it->first.rfind(p, 0) == 0 ? nvs.erase(it) : std::next(it);
  return true;
}

// ------------------------------------------------------------------ LittleFS
struct SimFile { std::string data; };
static std::map<std::string, std::shared_ptr<SimFile>> fs;
namespace sim {
void fsLoad() { fs.clear(); for (auto &f : files) fs[f.first] = std::make_shared<SimFile>(SimFile{f.second}); }
void fsSave() { files.clear(); for (auto &f : fs) files[f.first] = f.second->data; }
}
LittleFSFS LittleFS;
bool LittleFSFS::begin(bool) { return true; }
bool LittleFSFS::exists(const char *p) { return fs.count(p) > 0; }
File LittleFSFS::open(const char *p, const char *mode) {
  auto it = fs.find(p);
  if (mode[0] == 'r') return it == fs.end() ? File() : File(it->second, false);
  if (it == fs.end() || mode[0] == 'w') fs[p] = std::make_shared<SimFile>();
  File f(fs[p], true);
  if (mode[0] == 'a') f.seek((uint32_t)fs[p]->data.size());
  return f;
}
bool LittleFSFS::remove(const char *p) { return fs.erase(p) > 0; }
bool LittleFSFS::rename(const char *a, const char *b) {
  auto it = fs.find(a);
  if (it == fs.end()) return false;
  fs[b] = it->second; fs.erase(a);
  return true;
}
size_t File::write(uint8_t c) { return write(&c, 1); }
size_t File::write(const uint8_t *b, size_t n) {
  if (!f_ || !w_) return 0;
  std::string &d = f_->data;
  if (pos_ > d.size()) pos_ = d.size();
  d.replace(pos_, std::min(n, d.size() - pos_), (const char *)b, n);
  pos_ += n;
  return n;
}
int File::available() { return f_ ? (int)(f_->data.size() > pos_ ? f_->data.size() - pos_ : 0) : 0; }
int File::read() { return available() ? (unsigned char)f_->data[pos_++] : -1; }
size_t File::read(uint8_t *buf, size_t n) { size_t k = 0; int c; while (k < n && (c = read()) >= 0) buf[k++] = (uint8_t)c; return k; }
int File::peek() { return available() ? (unsigned char)f_->data[pos_] : -1; }
bool File::seek(uint32_t p) { if (!f_) return false; pos_ = std::min<size_t>(p, f_->data.size()); return true; }
size_t File::size() const { return f_ ? f_->data.size() : 0; }

// ------------------------------------------------------------------ ESP-NOW (no control box in these scenarios)
static esp_now_recv_cb_t recvCb = nullptr;
int espNowSent = 0;
esp_err_t esp_now_init() { return ESP_OK; }
esp_err_t esp_now_set_pmk(const uint8_t *) { return ESP_OK; }
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t cb) { recvCb = cb; return ESP_OK; }
bool esp_now_is_peer_exist(const uint8_t *) { return false; }
esp_err_t esp_now_add_peer(const esp_now_peer_info_t *) { return ESP_OK; }
esp_err_t esp_now_mod_peer(const esp_now_peer_info_t *) { return ESP_OK; }
esp_err_t esp_now_del_peer(const uint8_t *) { return ESP_OK; }
esp_err_t esp_now_send(const uint8_t *, const uint8_t *, size_t) { espNowSent++; return ESP_OK; }
