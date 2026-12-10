// mqtt.cpp — see mqtt.h.
#include "mqtt.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <time.h>
#include "mbedtls/pk.h"
#include "mbedtls/ecp.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/x509_csr.h"
#include "cloud.h"
#include "compat.h"
#include "identity.h"
#include "../../common/nexify_crypto.h"

static const char *DIR = "/mqtt";
static const char *F_KEY = "/mqtt/key.pem";
static const char *F_CERT = "/mqtt/cert.pem";
static const char *F_CA = "/mqtt/ca.pem";
static const char *F_CONF = "/mqtt/conf.json";
static const uint16_t BUF = 16384;            // largest message either way
static const uint32_t RENEW_BEFORE_S = 30UL * 86400;

static WiFiClientSecure net;
static PubSubClient mq(net);
static String keyPem, certPem, caPem, host, upTopic, downTopic;
static uint16_t port = 8883;
static uint32_t certUntil = 0;                // unix seconds
static bool loaded = false, offered = false, subscribed = false, poke = false;
static uint32_t lastTry = 0, tryGap = 15000, lastEnroll = 0;
static String waitRid, gotReply;
static bool gotIt = false;
static uint32_t ridSeq = 0;
static String lastError = "";

static String readFile(const char *p) {
  File f = LittleFS.open(p, "r");
  if (!f) return "";
  String s = f.readString();
  f.close();
  return s;
}
static bool writeFile(const char *p, const String &s) {
  File f = LittleFS.open(p, "w");
  if (!f) return false;
  size_t n = f.print(s);
  f.close();
  return n == s.length();
}

static bool parseUrl(const String &u) {
  String r;
  if (u.startsWith("mqtts://")) r = u.substring(8);
  else return false;                           // TLS only
  while (r.endsWith("/")) r.remove(r.length() - 1);
  int c = r.lastIndexOf(':');
  host = c > 0 ? r.substring(0, c) : r;
  port = c > 0 ? r.substring(c + 1).toInt() : 8883;
  return host.length() > 0 && port > 0;
}

static void load() {
  loaded = true;
  if (!LittleFS.exists(F_CONF)) return;
  JsonDocument d;
  if (deserializeJson(d, readFile(F_CONF))) return;
  if (!parseUrl(d["url"] | "")) return;
  upTopic = (const char *)(d["up"] | "");
  downTopic = (const char *)(d["down"] | "");
  certUntil = d["until"] | 0u;
  keyPem = readFile(F_KEY);
  certPem = readFile(F_CERT);
  caPem = readFile(F_CA);
}

static bool haveCert() { return keyPem.length() && certPem.length() && caPem.length() && upTopic.length(); }

// A new EC P-256 key and a CSR for it, both PEM. Returns false on failure.
static bool makeKeyAndCsr(String &keyOut, String &csrOut) {
  mbedtls_pk_context key;
  mbedtls_entropy_context ent;
  mbedtls_ctr_drbg_context rng;
  mbedtls_x509write_csr req;
  mbedtls_pk_init(&key);
  mbedtls_entropy_init(&ent);
  mbedtls_ctr_drbg_init(&rng);
  mbedtls_x509write_csr_init(&req);
  static unsigned char buf[1200];
  bool ok = false;
  const char *pers = "nexify-mqtt";
  String subject = String("O=Nexify,CN=") + identityId();
  do {
    if (mbedtls_ctr_drbg_seed(&rng, mbedtls_entropy_func, &ent, (const unsigned char *)pers, strlen(pers))) break;
    if (mbedtls_pk_setup(&key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY))) break;
    if (mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(key), mbedtls_ctr_drbg_random, &rng)) break;
    if (mbedtls_pk_write_key_pem(&key, buf, sizeof(buf))) break;
    keyOut = (const char *)buf;
    mbedtls_x509write_csr_set_md_alg(&req, MBEDTLS_MD_SHA256);
    mbedtls_x509write_csr_set_key(&req, &key);
    if (mbedtls_x509write_csr_set_subject_name(&req, subject.c_str())) break;
    if (mbedtls_x509write_csr_pem(&req, buf, sizeof(buf), mbedtls_ctr_drbg_random, &rng)) break;
    csrOut = (const char *)buf;
    ok = true;
  } while (false);
  memset(buf, 0, sizeof(buf));
  mbedtls_x509write_csr_free(&req);
  mbedtls_pk_free(&key);
  mbedtls_ctr_drbg_free(&rng);
  mbedtls_entropy_free(&ent);
  return ok;
}

// Get (or renew) this dock's certificate. Blocks a few seconds.
static void enroll() {
  lastEnroll = millis();
  String key, csr;
  watchdogFeed();
  if (!makeKeyAndCsr(key, csr)) { lastError = "could not make a key"; return; }
  JsonDocument q;
  q["csr"] = csr;
  String body, reply;
  serializeJson(q, body);
  watchdogFeed();
  int st = cloudSignedPost("/v1/device/mqtt", body, &reply, 10000);
  if (st == 404) { offered = false; lastError = "server has no MQTT"; return; }
  if (st != 200) { lastError = String("enroll HTTP ") + st; return; }
  JsonDocument d;
  if (deserializeJson(d, reply)) { lastError = "enroll reply unreadable"; return; }
  String url = d["url"] | "", cert = d["cert"] | "", ca = d["ca"] | "";
  if (!parseUrl(url) || !cert.length() || !ca.length()) { lastError = "enroll reply incomplete"; return; }
  JsonDocument conf;
  conf["url"] = url;
  conf["up"] = d["up"] | "";
  conf["down"] = d["down"] | "";
  conf["until"] = (uint32_t)time(nullptr) + (uint32_t)(d["days"] | 730) * 86400UL;
  String cs;
  serializeJson(conf, cs);
  LittleFS.mkdir(DIR);
  if (!writeFile(F_KEY, key) || !writeFile(F_CERT, cert) || !writeFile(F_CA, ca) || !writeFile(F_CONF, cs)) {
    lastError = "could not save the certificate"; return;
  }
  key = "";
  mq.disconnect();
  subscribed = false;
  load();
  lastError = "";
  tryGap = 1000; lastTry = 0;
  Serial.printf("[mqtt] certificate issued for %s, broker %s:%u\n", identityId(), host.c_str(), port);
}

static void onMessage(char *topic, byte *payload, unsigned int len) {
  if (downTopic != topic) return;
  // Pokes are tiny; replies carry "rid".
  if (len < 40 && memmem(payload, len, "\"poke\":true", 11)) { poke = true; return; }
  if (!waitRid.length()) return;
  String want = String("\"rid\":\"") + waitRid + "\"";
  String s;
  s.reserve(len + 1);
  for (unsigned int i = 0; i < len; i++) s += (char)payload[i];
  if (s.indexOf(want) < 0) return;
  gotReply = s;
  gotIt = true;
}

static void connect() {
  lastTry = millis();
  if (ESP.getFreeHeap() < 70000) { lastError = "not enough memory for a second TLS link"; return; }
  net.setCACert(caPem.c_str());
  net.setCertificate(certPem.c_str());
  net.setPrivateKey(keyPem.c_str());
  net.setHandshakeTimeout(8);
  mq.setServer(host.c_str(), port);
  mq.setBufferSize(BUF);
  mq.setKeepAlive(60);
  mq.setSocketTimeout(5);
  mq.setCallback(onMessage);
  watchdogFeed();
  if (!mq.connect(identityId())) {
    lastError = String("connect failed, state ") + mq.state();
    tryGap = tryGap < 300000 ? tryGap * 2 : 300000;
    return;
  }
  subscribed = mq.subscribe(downTopic.c_str(), 1);
  if (!subscribed) { lastError = "subscribe refused"; mq.disconnect(); return; }
  tryGap = 15000;
  lastError = "";
  poke = true;                                 // catch up on anything queued while away
  Serial.printf("[mqtt] connected to %s:%u\n", host.c_str(), port);
}

void mqttServerOffers(bool yes) { offered = yes; }

void mqttTick(bool canBlock) {
  if (!loaded) load();
  if (!cloudWifiUp() || !cloudTimeOk() || !identityHasV2Key()) { subscribed = false; return; }
  uint32_t now = millis();
  bool renew = haveCert() && certUntil && (uint32_t)time(nullptr) + RENEW_BEFORE_S > certUntil;
  if (mq.connected()) {
    mq.loop();
    // Renew a month early, even on a link that never drops.
    if (renew && offered && canBlock && (lastEnroll == 0 || now - lastEnroll > 3600000UL)) enroll();
    return;
  }
  subscribed = false;
  if (!canBlock) return;
  if (offered && (!haveCert() || renew) && (lastEnroll == 0 || now - lastEnroll > 3600000UL)) { enroll(); return; }
  if (haveCert() && now - lastTry > tryGap) connect();
}

bool mqttReady() { return subscribed && mq.connected(); }

bool mqttRequest(const String &body, String &reply, uint16_t timeoutMs) {
  if (!mqttReady()) return false;
  uint32_t ts = time(nullptr);
  char sig[65];
  nxSignUpload(identityKey(), ts, body.c_str(), body.length(), sig);
  String rid = String(++ridSeq, 36) + String(millis() & 0xffff, 36);
  String head = String(ts) + " " + sig + " " + rid + "\n";
  if (head.length() + body.length() + upTopic.length() + 16 > BUF) return false;
  waitRid = rid; gotIt = false; gotReply = "";
  if (!mq.beginPublish(upTopic.c_str(), head.length() + body.length(), false)) { waitRid = ""; return false; }
  mq.print(head);
  mq.print(body);
  if (!mq.endPublish()) { waitRid = ""; return false; }
  uint32_t t0 = millis();
  while (!gotIt && millis() - t0 < timeoutMs && mq.connected()) { mq.loop(); delay(5); watchdogFeed(); }
  waitRid = "";
  if (!gotIt) { lastError = "no reply in time"; return false; }
  // A refused upload ({"ok":false,...}) is a failure; HTTPS will say why.
  if (gotReply.indexOf("\"ok\":true") < 0) { lastError = gotReply.substring(0, 120); return false; }
  reply = gotReply;
  gotReply = "";
  return true;
}

void mqttPause() {
  if (mq.connected()) mq.disconnect();
  subscribed = false;
  tryGap = 15000; lastTry = millis();
}

bool mqttTakePoke() { bool p = poke; poke = false; return p; }

void mqttForget() {
  mq.disconnect();
  subscribed = false;
  LittleFS.remove(F_KEY); LittleFS.remove(F_CERT); LittleFS.remove(F_CA); LittleFS.remove(F_CONF);
  keyPem = certPem = caPem = upTopic = downTopic = host = "";
  certUntil = 0; lastEnroll = 0;
  Serial.println("[mqtt] key and certificate removed; the dock asks for new ones within the hour");
}

void mqttPrint(Stream &s) {
  if (!loaded) load();
  s.printf("MQTT: %s\n", mqttReady() ? "connected" : (haveCert() ? "not connected" : (offered ? "no certificate yet" : "server has no MQTT (using HTTPS)")));
  if (haveCert()) {
    long left = certUntil ? ((long)certUntil - (long)time(nullptr)) / 86400 : -1;
    s.printf("  broker %s:%u  topics %s / %s\n  certificate for %s, %ld days left\n",
             host.c_str(), port, upTopic.c_str(), downTopic.c_str(), identityId(), left);
  }
  if (lastError.length()) s.printf("  last problem: %s\n", lastError.c_str());
}
