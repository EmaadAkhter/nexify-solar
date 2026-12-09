#include "link.h"
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

static const uint8_t BROADCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool cmdPending = false;
static uint8_t cmdValue, cmdMac[6];
static uint32_t cmdSeq;
static volatile uint32_t lastHeard = 0;
static uint32_t txSeq = 0;
static bool started = false;

static void onRecvCommon(const uint8_t *mac, const uint8_t *data, int len) {
  if (!nxHeaderOk(data, len, NX_PKT_COMMAND, sizeof(NxCommandPacket))) return;
  const NxCommandPacket *p = (const NxCommandPacket *)data;
  portENTER_CRITICAL(&mux);
  cmdValue = p->command; cmdSeq = p->h.seq; memcpy(cmdMac, mac, 6);
  cmdPending = true;
  lastHeard = millis();
  portEXIT_CRITICAL(&mux);
}

#if ESP_ARDUINO_VERSION_MAJOR >= 3
static void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) { onRecvCommon(info->src_addr, data, len); }
#else
static void onRecv(const uint8_t *mac, const uint8_t *data, int len) { onRecvCommon(mac, data, len); }
#endif

static void ensurePeer(const uint8_t mac[6]) {
  if (esp_now_is_peer_exist(mac)) return;
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = 0;            // 0 = current channel
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;
  esp_now_add_peer(&peer);
}

void linkBegin() {
  // Wi-Fi must already be in STA mode (connected or not).
  if (esp_now_init() != ESP_OK) { Serial.println("[link] ESP-NOW init failed"); return; }
  esp_now_register_recv_cb(onRecv);
  ensurePeer(BROADCAST);
  started = true;
  Serial.printf("[link] ESP-NOW up, dock MAC %s, channel %d\n", WiFi.macAddress().c_str(), WiFi.channel());
}

void linkSendStatus(NxStatusPacket &p) {
  if (!started) return;
  nxFillHeader(p.h, NX_PKT_STATUS, ++txSeq);
  esp_now_send(BROADCAST, (const uint8_t *)&p, sizeof(p));
}

bool linkTakeCommand(uint8_t &cmd, uint32_t &seq, uint8_t mac[6]) {
  if (!cmdPending) return false;
  portENTER_CRITICAL(&mux);
  cmd = cmdValue; seq = cmdSeq; memcpy(mac, cmdMac, 6);
  cmdPending = false;
  portEXIT_CRITICAL(&mux);
  return true;
}

void linkSendAck(const uint8_t mac[6], uint32_t seq, bool accepted, const char *reason) {
  if (!started) return;
  NxAckPacket a = {};
  nxFillHeader(a.h, NX_PKT_ACK, ++txSeq);
  a.ackSeq = seq; a.accepted = accepted ? 1 : 0;
  strncpy(a.reason, reason ? reason : "", sizeof(a.reason) - 1);
  ensurePeer(mac);
  esp_now_send(mac, (const uint8_t *)&a, sizeof(a));
}

uint32_t linkLastHeardMs() { return lastHeard; }
