// link.h — ESP-NOW radio link to the indoor control box (link v2: paired and
// encrypted, see common/nexify_link.h). The dock broadcasts a beacon every
// 2 s and sends its status to the paired box; the box answers with commands.
// ESP-NOW rides on the dock's Wi-Fi channel, so the box finds it by scanning.
#pragma once
#include <Arduino.h>
#include "../../common/nexify_link.h"

void linkBegin();
void linkPoll();                       // call from loop(): pairing, command checks
void linkSendStatus(NxStatusPacket &p);
// Returns true and fills cmd/seq/mac if a verified command arrived since the last call.
bool linkTakeCommand(uint8_t &cmd, uint32_t &seq, uint8_t mac[6]);
void linkSendAck(const uint8_t mac[6], uint32_t seq, bool accepted, const char *reason);
void linkSendClaim(bool ok, const char *code, uint16_t expiresS, const char *url, const char *message);
uint32_t linkLastHeardMs();            // millis() of the last packet from the box, 0 = never

void linkOpenPairing();                // accept a new box for 3 minutes
void linkForget();                     // drop the paired box
bool linkPaired();
String linkBoxMac();                   // "aa:bb:cc:dd:ee:ff" or ""
// Once per new pairing: JSON for a "box_paired" event.
bool linkTakePairEvent(String &json);
