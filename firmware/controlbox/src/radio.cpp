#include "radio.h"
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static NxStatusPacket status;
static volatile uint32_t statusAt = 0;
static volatile bool haveStatus = false;
static uint8_t dockMac[6];
static volatile bool haveDock = false;
static NxAckPacket ack;
static volatile bool ackNew = false;
static uint32_t txSeq = 0;
static uint8_t channel = 1;
static uint32_t lastHop = 0, lastPing = 0;

static void onRecvCommon(const uint8_t *mac, const uint8_t *data, int len) {
  if (nxHeaderOk(data, len, NX_PKT_STATUS, sizeof(NxStatusPacket))) {
    portENTER_CRITICAL(&mux);
    memcpy(&status, data, sizeof(status));
    memcpy(dockMac, mac, 6);
    haveDock = true; haveStatus = true; statusAt = millis();
    portEXIT_CRITICAL(&mux);
  } else if (nxHeaderOk(data, len, NX_PKT_ACK, sizeof(NxAckPacket))) {
    portENTER_CRITICAL(&mux);
    memcpy(&ack, data, sizeof(ack));
    ackNew = true;
    portEXIT_CRITICAL(&mux);
  }
}

#if ESP_ARDUINO_VERSION_MAJOR >= 3
static void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) { onRecvCommon(info->src_addr, data, len); }
#else
static void onRecv(const uint8_t *mac, const uint8_t *data, int len) { onRecvCommon(mac, data, len); }
#endif

static void setChannel(uint8_t ch) {
  channel = ch;
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);
}

void radioBegin() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  if (esp_now_init() != ESP_OK) { Serial.println("[radio] ESP-NOW init failed"); return; }
  esp_now_register_recv_cb(onRecv);
  setChannel(1);
  Serial.printf("[radio] box MAC %s, searching for the dock\n", WiFi.macAddress().c_str());
}

void radioTick() {
  uint32_t now = millis();
  uint32_t age = radioStatusAgeMs();
  // Hunt: no status for 8 s → try the next channel every 400 ms.
  if (age > 8000 && now - lastHop > 400) {
    lastHop = now;
    setChannel(channel >= 13 ? 1 : channel + 1);
  }
  // Keep-alive so the dock knows the box is there.
  if (haveDock && age < 8000 && now - lastPing > 10000) { lastPing = now; radioSend(NX_CMD_PING); }
}

bool radioHaveStatus() { return haveStatus; }

NxStatusPacket radioStatus() {
  portENTER_CRITICAL(&mux);
  NxStatusPacket s = status;
  portEXIT_CRITICAL(&mux);
  return s;
}

uint32_t radioStatusAgeMs() { return haveStatus ? millis() - statusAt : UINT32_MAX; }
uint8_t radioChannel() { return channel; }

uint32_t radioSend(NxCommand cmd) {
  if (!haveDock) return 0;
  uint8_t mac[6];
  portENTER_CRITICAL(&mux); memcpy(mac, dockMac, 6); portEXIT_CRITICAL(&mux);
  if (!esp_now_is_peer_exist(mac)) {
    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, mac, 6);
    peer.channel = 0; peer.ifidx = WIFI_IF_STA; peer.encrypt = false;
    esp_now_add_peer(&peer);
  }
  NxCommandPacket p = {};
  nxFillHeader(p.h, NX_PKT_COMMAND, ++txSeq);
  p.command = cmd;
  return esp_now_send(mac, (const uint8_t *)&p, sizeof(p)) == ESP_OK ? txSeq : 0;
}

bool radioTakeAck(NxAckPacket &a) {
  if (!ackNew) return false;
  portENTER_CRITICAL(&mux);
  a = ack; ackNew = false;
  portEXIT_CRITICAL(&mux);
  return true;
}
