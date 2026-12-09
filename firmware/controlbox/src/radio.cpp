#include "radio.h"
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_system.h>
#include <Preferences.h>
#include "nexify_crypto.h"

static const uint8_t BROADCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
struct Frame { uint8_t mac[6]; uint8_t len; uint8_t data[250]; };
static QueueHandle_t rxq = nullptr;

static NxStatusPacket status;
static uint32_t statusAt = 0;
static bool haveStatus = false;
static NxBeaconPacket beacon;
static uint8_t beaconMac[6];
static uint32_t beaconAt = 0;
static bool haveBeacon = false;
static NxAckPacket ack;
static bool ackNew = false;
static NxClaimPacket claim;
static bool claimNew = false;

static bool paired = false;
static uint8_t dockMac[6], lmk[16];
static uint32_t txSeq = 0;
static uint8_t channel = 1;
static uint32_t lastHop = 0, lastPing = 0;

static PairState pairState = PAIR_IDLE;
static uint8_t pairPriv[32], pairPub[32], pairLmk[16], pairDock[6];
static uint16_t checkCode = 0;
static uint32_t pairStepAt = 0, pairStartedAt = 0;
static uint8_t pairTries = 0;
static const char *pairError = "";

static int rng(void *, unsigned char *out, size_t len) { esp_fill_random(out, len); return 0; }

static void onRecvCommon(const uint8_t *mac, const uint8_t *data, int len) {
  if (!rxq || len < (int)sizeof(NxHeader) || len > 250) return;
  Frame f;
  memcpy(f.mac, mac, 6); f.len = len; memcpy(f.data, data, len);
  xQueueSend(rxq, &f, 0);
}
#if ESP_ARDUINO_VERSION_MAJOR >= 3
static void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) { onRecvCommon(info->src_addr, data, len); }
#else
static void onRecv(const uint8_t *mac, const uint8_t *data, int len) { onRecvCommon(mac, data, len); }
#endif

static void setPeer(const uint8_t mac[6], const uint8_t *key) {
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = 0; peer.ifidx = WIFI_IF_STA;
  peer.encrypt = key != nullptr;
  if (key) memcpy(peer.lmk, key, 16);
  if (esp_now_is_peer_exist(mac)) esp_now_mod_peer(&peer); else esp_now_add_peer(&peer);
}

static void setChannel(uint8_t ch) {
  channel = ch;
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);
}

static void savePairing() {
  Preferences p;
  p.begin("link", false);
  if (paired) { p.putBytes("dock", dockMac, 6); p.putBytes("lmk", lmk, 16); p.putUShort("check", checkCode); }
  else { p.remove("dock"); p.remove("lmk"); }
  p.end();
}

void radioBegin() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  rxq = xQueueCreate(8, sizeof(Frame));
  if (esp_now_init() != ESP_OK) { Serial.println("[radio] ESP-NOW init failed"); return; }
  esp_now_set_pmk((const uint8_t *)NX_PMK);
  esp_now_register_recv_cb(onRecv);
  setPeer(BROADCAST, nullptr);
  Preferences p;
  p.begin("link", true);
  paired = p.getBytesLength("dock") == 6 && p.getBytesLength("lmk") == 16;
  if (paired) { p.getBytes("dock", dockMac, 6); p.getBytes("lmk", lmk, 16); checkCode = p.getUShort("check", 0); }
  p.end();
  if (paired) setPeer(dockMac, lmk);
  setChannel(1);
  Serial.printf("[radio] box MAC %s, %s\n", WiFi.macAddress().c_str(), paired ? "paired, searching for the dock" : "not paired yet");
}

static bool fromDock(const uint8_t *mac) { return paired && memcmp(mac, dockMac, 6) == 0; }

static void sendPairDone() {
  NxPairDonePacket d = {};
  nxFillHeader(d.h, NX_PKT_PAIR_DONE, ++txSeq);
  nxTag(pairLmk, &d.h, sizeof(d.h), d.tag);
  esp_now_send(pairDock, (const uint8_t *)&d, sizeof(d));
  pairStepAt = millis();
}

static void handle(const Frame &f) {
  const NxHeader *h = (const NxHeader *)f.data;
  if (h->magic != NX_LINK_MAGIC || h->version != NX_LINK_VERSION || h->pairKey != NX_PAIR_KEY) return;
  switch (h->type) {
    case NX_PKT_BEACON:
      if (f.len != sizeof(NxBeaconPacket)) return;
      // Unpaired: any dock. Paired: only ours (used for the channel hunt).
      if (paired && !fromDock(f.mac)) return;
      memcpy(&beacon, f.data, sizeof(beacon)); memcpy(beaconMac, f.mac, 6);
      beaconAt = millis(); haveBeacon = true;
      break;
    case NX_PKT_STATUS:
      if (f.len != sizeof(NxStatusPacket) || !fromDock(f.mac)) return;
      memcpy(&status, f.data, sizeof(status));
      statusAt = millis(); haveStatus = true;
      break;
    case NX_PKT_ACK:
      if (f.len != sizeof(NxAckPacket)) return;
      if (pairState == PAIR_CONFIRM && memcmp(f.mac, pairDock, 6) == 0) {
        memcpy(dockMac, pairDock, 6); memcpy(lmk, pairLmk, 16);
        paired = true; savePairing();
        pairState = PAIR_OK; haveStatus = false;
        Serial.printf("[radio] paired, check code %04u\n", checkCode);
        return;
      }
      if (!fromDock(f.mac)) return;
      memcpy(&ack, f.data, sizeof(ack)); ackNew = true;
      break;
    case NX_PKT_CLAIM:
      if (f.len != sizeof(NxClaimPacket) || !fromDock(f.mac)) return;
      memcpy(&claim, f.data, sizeof(claim)); claimNew = true;
      break;
    case NX_PKT_PAIR_REPLY: {
      if (f.len != sizeof(NxPairReplyPacket) || pairState != PAIR_HELLO || memcmp(f.mac, pairDock, 6) != 0) return;
      const NxPairReplyPacket *r = (const NxPairReplyPacket *)f.data;
      uint8_t shared[32], me[6];
      if (!nxX25519Shared(pairPriv, r->pub, shared, rng, nullptr)) { pairState = PAIR_FAILED; pairError = "Key agreement failed"; return; }
      WiFi.macAddress(me);
      nxDeriveLmk(shared, pairDock, me, pairLmk);
      checkCode = nxCheckCode(shared);
      memset(shared, 0, sizeof(shared)); memset(pairPriv, 0, sizeof(pairPriv));
      setPeer(pairDock, pairLmk);
      pairState = PAIR_CONFIRM; pairTries = 0;
      sendPairDone();
      break;
    }
    default: break;
  }
}

void radioTick() {
  Frame f;
  while (rxq && xQueueReceive(rxq, &f, 0) == pdTRUE) handle(f);
  uint32_t now = millis();

  // Pairing steps and time-outs.
  if (pairState == PAIR_HELLO && now - pairStepAt > 1000) {
    if (++pairTries > 10) { pairState = PAIR_FAILED; pairError = "The dock did not answer"; }
    else {
      NxPairHelloPacket hp = {};
      nxFillHeader(hp.h, NX_PKT_PAIR_HELLO, ++txSeq);
      memcpy(hp.pub, pairPub, 32);
      esp_now_send(BROADCAST, (const uint8_t *)&hp, sizeof(hp));
      pairStepAt = now;
    }
  }
  if (pairState == PAIR_CONFIRM && now - pairStepAt > 1500) {
    if (++pairTries > 4) { pairState = PAIR_FAILED; pairError = "The dock did not confirm"; }
    else sendPairDone();
  }

  // Channel hunt: stay while we hear what we need, otherwise hop every 400 ms.
  bool hearing = paired ? radioStatusAgeMs() < 8000 : radioBeaconAgeMs() < 8000;
  bool busyPairing = pairState == PAIR_HELLO || pairState == PAIR_CONFIRM;
  if (!hearing && !busyPairing && now - lastHop > 400) {
    lastHop = now;
    setChannel(channel >= 13 ? 1 : channel + 1);
  }
  // Keep-alive so the dock knows the box is there.
  if (paired && radioStatusAgeMs() < 8000 && now - lastPing > 10000) { lastPing = now; radioSend(NX_CMD_PING); }
}

bool radioPaired() { return paired; }
bool radioHaveStatus() { return haveStatus; }
NxStatusPacket radioStatus() { return status; }
uint32_t radioStatusAgeMs() { return haveStatus ? millis() - statusAt : UINT32_MAX; }
uint8_t radioChannel() { return channel; }
uint32_t radioBeaconAgeMs() { return haveBeacon ? millis() - beaconAt : UINT32_MAX; }
NxBeaconPacket radioBeacon() { return beacon; }
PairState radioPairState() { return pairState; }
uint16_t radioCheckCode() { return checkCode; }
const char *radioPairError() { return pairError; }

void radioStartPairing() {
  if (radioBeaconAgeMs() > 8000) { pairState = PAIR_FAILED; pairError = "No dock in range"; return; }
  if (!beacon.pairOpen) { pairState = PAIR_FAILED; pairError = "Pairing closed: power-cycle the dock"; return; }
  if (!nxX25519Keygen(pairPriv, pairPub, rng, nullptr)) { pairState = PAIR_FAILED; pairError = "No random keys"; return; }
  memcpy(pairDock, beaconMac, 6);
  pairState = PAIR_HELLO; pairTries = 0; pairStartedAt = millis();
  pairStepAt = 0;   // send the first hello on the next tick
}

void radioForget() {
  if (paired) esp_now_del_peer(dockMac);
  paired = false; haveStatus = false; pairState = PAIR_IDLE;
  savePairing();
}

uint32_t radioSend(NxCommand cmd) {
  if (!paired || !haveStatus) return 0;
  NxCommandPacket p = {};
  nxFillHeader(p.h, NX_PKT_COMMAND, ++txSeq);
  p.command = cmd;
  p.nonce = status.cmdNonce;
  nxTag(lmk, &p, offsetof(NxCommandPacket, tag), p.tag);
  return esp_now_send(dockMac, (const uint8_t *)&p, sizeof(p)) == ESP_OK ? txSeq : 0;
}

bool radioTakeAck(NxAckPacket &a) {
  if (!ackNew) return false;
  a = ack; ackNew = false;
  return true;
}

bool radioTakeClaim(NxClaimPacket &c) {
  if (!claimNew) return false;
  c = claim; claimNew = false;
  return true;
}
