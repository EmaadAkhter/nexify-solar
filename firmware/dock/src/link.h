// link.h — ESP-NOW radio link to the indoor control box. The dock
// broadcasts its status every 2 s; the box answers with commands. ESP-NOW
// rides on the dock's Wi-Fi channel, so the box finds that channel by scanning.
#pragma once
#include <Arduino.h>
#include "../../common/nexify_link.h"

void linkBegin();
void linkSendStatus(NxStatusPacket &p);
// Returns true and fills cmd/seq/mac if a command arrived since the last call.
bool linkTakeCommand(uint8_t &cmd, uint32_t &seq, uint8_t mac[6]);
void linkSendAck(const uint8_t mac[6], uint32_t seq, bool accepted, const char *reason);
uint32_t linkLastHeardMs();    // millis() of the last packet from the box, 0 = never
