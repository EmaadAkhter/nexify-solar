#include "link.h"
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_system.h>
#include <Preferences.h>
#include "../../common/nexify_crypto.h"
#include "identity.h"

static const uint8_t BROADCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

struct Frame { uint8_t mac[6]; uint8_t len; uint8_t data[250]; };
static QueueHandle_t rxq = nullptr;
static bool started = false;
static uint32_t txSeq = 0;
static volatile uint32_t lastHeard = 0;

// Paired box
static bool paired = false;
static uint8_t boxMac[6], lmk[16];
// Pairing in progress
static uint32_t pairOpenUntil = 0;
static struct { bool active; uint8_t mac[6]; uint8_t lmk[16]; uint16_t check; uint32_t until; } pending = {};
static String pairEvent;
// Command freshness
static uint32_t nonceCur = 0, noncePrev = 0, nonceAt = 0, lastCmdSeq = 0, lastCmdNonce = 0;
static bool cmdPending = false;
static uint8_t cmdValue, cmdMac[6];
static uint32_t cmdSeq;

static int rng(void *, unsigned char *out, size_t len) { esp_fill_random(out, len); return 0; }

static String macStr(const uint8_t m[6]) {
  char b[18];
  snprintf(b, sizeof(b), "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
  return b;
}

static void onRecvCommon(const uint8_t *mac, const uint8_t *data, int len) {
  if (!rxq || len < (int)sizeof(NxHeader) || len > 250) return;
  Frame f;
  memcpy(f.mac, mac, 6); f.len = len; memcpy(f.data, data, len);
  xQueueSend(rxq, &f, 0);      // WiFi task: never block here
}
#if ESP_ARDUINO_VERSION_MAJOR >= 3
static void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) { onRecvCommon(info->src_addr, data, len); }
#else
static void onRecv(const uint8_t *mac, const uint8_t *data, int len) { onRecvCommon(mac, data, len); }
#endif

static void setPeer(const uint8_t mac[6], const uint8_t *key) {
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = 0;            // 0 = current channel
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = key != nullptr;
  if (key) memcpy(peer.lmk, key, 16);
  if (esp_now_is_peer_exist(mac)) esp_now_mod_peer(&peer); else esp_now_add_peer(&peer);
}

static void loadPairing() {
  Preferences p;
  p.begin("link", true);
  paired = p.getBytesLength("box") == 6 && p.getBytesLength("lmk") == 16;
  if (paired) { p.getBytes("box", boxMac, 6); p.getBytes("lmk", lmk, 16); }
  p.end();
}

static void savePairing() {
  Preferences p;
  p.begin("link", false);
  if (paired) { p.putBytes("box", boxMac, 6); p.putBytes("lmk", lmk, 16); }
  else { p.remove("box"); p.remove("lmk"); }
  p.end();
}

void linkBegin() {
  // Wi-Fi must already be in STA mode (connected or not).
  rxq = xQueueCreate(8, sizeof(Frame));
  if (esp_now_init() != ESP_OK) { Serial.println("[link] ESP-NOW init failed"); return; }
  esp_now_set_pmk((const uint8_t *)NX_PMK);
  esp_now_register_recv_cb(onRecv);
  setPeer(BROADCAST, nullptr);
  loadPairing();
  if (paired) setPeer(boxMac, lmk);
  started = true;
  linkOpenPairing();             // power-up is proof someone is at the dock
  rng(nullptr, (unsigned char *)&nonceCur, 4);
  nonceAt = millis();
  Serial.printf("[link] ESP-NOW up, dock MAC %s, channel %d, %s\n", WiFi.macAddress().c_str(), WiFi.channel(),
                paired ? ("paired with box " + macStr(boxMac)).c_str() : "no box paired yet");
}

void linkOpenPairing() {
  pairOpenUntil = millis() + NX_PAIR_WINDOW_MS;
  Serial.println("[link] pairing open for 3 minutes: on the box, Setup → Pair");
}

void linkForget() {
  if (paired) esp_now_del_peer(boxMac);
  paired = false;
  savePairing();
  Serial.println("[link] box forgotten");
}

bool linkPaired() { return paired; }
String linkBoxMac() { return paired ? macStr(boxMac) : String(""); }

bool linkTakePairEvent(String &json) {
  if (!pairEvent.length()) return false;
  json = pairEvent; pairEvent = "";
  return true;
}

static void send(const uint8_t mac[6], const void *p, size_t n) {
  if (started) esp_now_send(mac, (const uint8_t *)p, n);
}

static void onHello(const Frame &f) {
  if ((int32_t)(millis() - pairOpenUntil) > 0) { Serial.println("[link] box asked to pair, but pairing is closed (power-cycle the dock or type 'pair box')"); return; }
  const NxPairHelloPacket *h = (const NxPairHelloPacket *)f.data;
  uint8_t priv[32], pub[32], shared[32];
  if (!nxX25519Keygen(priv, pub, rng, nullptr) || !nxX25519Shared(priv, h->pub, shared, rng, nullptr)) {
    Serial.println("[link] pairing: key agreement failed"); return;
  }
  uint8_t dockMac[6];
  WiFi.macAddress(dockMac);
  nxDeriveLmk(shared, dockMac, f.mac, pending.lmk);
  pending.check = nxCheckCode(shared);
  memset(priv, 0, sizeof(priv)); memset(shared, 0, sizeof(shared));
  memcpy(pending.mac, f.mac, 6);
  pending.active = true;
  pending.until = millis() + 15000;

  NxPairReplyPacket r = {};
  nxFillHeader(r.h, NX_PKT_PAIR_REPLY, ++txSeq);
  memcpy(r.pub, pub, 32);
  setPeer(f.mac, nullptr);       // the reply itself goes out in clear
  send(f.mac, &r, sizeof(r));
  delay(40);
  setPeer(f.mac, pending.lmk);   // everything after is encrypted
  Serial.printf("[link] pairing with box %s, check code %04u\n", macStr(f.mac).c_str(), pending.check);
}

static void onPairDone(const Frame &f) {
  if (!pending.active || memcmp(f.mac, pending.mac, 6) != 0) return;
  const NxPairDonePacket *d = (const NxPairDonePacket *)f.data;
  if (!nxTagOk(pending.lmk, &d->h, sizeof(d->h), d->tag)) { Serial.println("[link] pairing: box proof wrong, ignored"); return; }
  if (paired && memcmp(boxMac, pending.mac, 6) != 0) esp_now_del_peer(boxMac);
  memcpy(boxMac, pending.mac, 6);
  memcpy(lmk, pending.lmk, 16);
  paired = true;
  savePairing();
  pending.active = false;
  pairOpenUntil = millis();
  char ev[96];
  snprintf(ev, sizeof(ev), "{\"box\":\"%s\",\"check\":\"%04u\"}", macStr(boxMac).c_str(), pending.check);
  pairEvent = ev;
  Serial.printf("[link] paired with box %s (check code %04u)\n", macStr(boxMac).c_str(), pending.check);
  linkSendAck(boxMac, d->h.seq, true, "Paired with the dock");
}

static void onCommand(const Frame &f) {
  if (!paired || memcmp(f.mac, boxMac, 6) != 0) return;
  const NxCommandPacket *c = (const NxCommandPacket *)f.data;
  if (!nxTagOk(lmk, c, offsetof(NxCommandPacket, tag), c->tag)) { Serial.println("[link] command with a bad tag ignored"); return; }
  bool fresh = c->nonce == nonceCur || c->nonce == noncePrev;
  bool newer = c->nonce != lastCmdNonce || c->h.seq > lastCmdSeq;
  if (!fresh || !newer) { Serial.println("[link] stale or replayed command ignored"); return; }
  lastCmdNonce = c->nonce; lastCmdSeq = c->h.seq;
  cmdValue = c->command; cmdSeq = c->h.seq; memcpy(cmdMac, f.mac, 6);
  cmdPending = true;
}

void linkPoll() {
  if (!started) return;
  Frame f;
  while (xQueueReceive(rxq, &f, 0) == pdTRUE) {
    const NxHeader *h = (const NxHeader *)f.data;
    if (h->magic != NX_LINK_MAGIC || h->version != NX_LINK_VERSION || h->pairKey != NX_PAIR_KEY) continue;
    if (paired && memcmp(f.mac, boxMac, 6) == 0) lastHeard = millis();
    switch (h->type) {
      case NX_PKT_PAIR_HELLO: if (f.len == sizeof(NxPairHelloPacket)) onHello(f); break;
      case NX_PKT_PAIR_DONE: if (f.len == sizeof(NxPairDonePacket)) onPairDone(f); break;
      case NX_PKT_COMMAND: if (f.len == sizeof(NxCommandPacket)) onCommand(f); break;
      default: break;
    }
  }
  if (pending.active && (int32_t)(millis() - pending.until) > 0) {
    if (!paired || memcmp(pending.mac, boxMac, 6) != 0) esp_now_del_peer(pending.mac);
    pending.active = false;
    Serial.println("[link] pairing timed out");
  }
}

void linkSendStatus(NxStatusPacket &p) {
  if (!started) return;
  if (millis() - nonceAt > 10000) {
    noncePrev = nonceCur; rng(nullptr, (unsigned char *)&nonceCur, 4); nonceAt = millis();
  }
  NxBeaconPacket b = {};
  nxFillHeader(b.h, NX_PKT_BEACON, ++txSeq);
  b.pairOpen = (int32_t)(millis() - pairOpenUntil) < 0;
  b.paired = paired;
  b.channel = WiFi.channel();
  strlcpy(b.deviceId, identityId(), sizeof(b.deviceId));
  send(BROADCAST, &b, sizeof(b));
  if (!paired) return;
  nxFillHeader(p.h, NX_PKT_STATUS, ++txSeq);
  p.cmdNonce = nonceCur;
  send(boxMac, &p, sizeof(p));
}

bool linkTakeCommand(uint8_t &cmd, uint32_t &seq, uint8_t mac[6]) {
  if (!cmdPending) return false;
  cmd = cmdValue; seq = cmdSeq; memcpy(mac, cmdMac, 6);
  cmdPending = false;
  return true;
}

void linkSendAck(const uint8_t mac[6], uint32_t seq, bool accepted, const char *reason) {
  NxAckPacket a = {};
  nxFillHeader(a.h, NX_PKT_ACK, ++txSeq);
  a.ackSeq = seq; a.accepted = accepted ? 1 : 0;
  strlcpy(a.reason, reason ? reason : "", sizeof(a.reason));
  send(mac, &a, sizeof(a));
}

void linkSendClaim(bool ok, const char *code, uint16_t expiresS, const char *url, const char *message) {
  if (!paired) return;
  NxClaimPacket c = {};
  nxFillHeader(c.h, NX_PKT_CLAIM, ++txSeq);
  c.ok = ok;
  strlcpy(c.code, code ? code : "", sizeof(c.code));
  c.expiresS = expiresS;
  strlcpy(c.url, url ? url : "", sizeof(c.url));
  strlcpy(c.message, message ? message : "", sizeof(c.message));
  send(boxMac, &c, sizeof(c));
}

uint32_t linkLastHeardMs() { return lastHeard; }
