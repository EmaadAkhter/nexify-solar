// radio.h — ESP-NOW link to the dock, from the control box side.
// The box is not on the home Wi-Fi; it hops channels until it hears the dock,
// then stays on that channel (the dock's router channel).
#pragma once
#include <Arduino.h>
#include "nexify_link.h"

void radioBegin();
void radioTick();                       // channel hunting and keep-alive pings
bool radioHaveStatus();
NxStatusPacket radioStatus();           // latest status from the dock
uint32_t radioStatusAgeMs();            // how old it is (UINT32_MAX if never)
uint8_t radioChannel();
// Send a command. Returns the sequence number (0 if it could not be sent).
uint32_t radioSend(NxCommand cmd);
// Latest answer to a command; returns true once per new answer.
bool radioTakeAck(NxAckPacket &ack);
