// radio.h — ESP-NOW link to the dock, from the control box side (link v2,
// see common/nexify_link.h). The box is not on the home Wi-Fi; it hops
// channels until it hears the dock, then stays on that channel.
#pragma once
#include <Arduino.h>
#include "nexify_link.h"

enum PairState : uint8_t {
  PAIR_IDLE = 0,      // nothing in progress
  PAIR_HELLO,         // asked the dock, waiting for its key
  PAIR_CONFIRM,       // keys agreed, waiting for the dock to accept
  PAIR_OK,            // paired (just now)
  PAIR_FAILED,
};

void radioBegin();
void radioTick();                       // channel hunting, pairing, keep-alive pings
bool radioPaired();
bool radioHaveStatus();
NxStatusPacket radioStatus();           // latest status from the paired dock
uint32_t radioStatusAgeMs();            // how old it is (UINT32_MAX if never)
uint8_t radioChannel();
// Send a command to the paired dock. Returns the sequence number (0 if it could not be sent).
uint32_t radioSend(NxCommand cmd);
// Latest answer to a command; returns true once per new answer.
bool radioTakeAck(NxAckPacket &ack);
bool radioTakeClaim(NxClaimPacket &claim);

// Pairing
uint32_t radioBeaconAgeMs();            // UINT32_MAX if no dock heard
NxBeaconPacket radioBeacon();           // the last dock beacon
void radioStartPairing();
PairState radioPairState();
uint16_t radioCheckCode();              // 4-digit code from the last pairing
const char *radioPairError();
void radioForget();                     // drop the pairing on this box
