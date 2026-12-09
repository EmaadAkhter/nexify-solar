// outputs.h — every switch and motor on the dock, with one call that turns
// them all off. outputsSafeBoot() is the very first thing setup() runs.
#pragma once
#include <Arduino.h>

void outputsSafeBoot();       // all gates LOW, relay to load, motors stopped
void outputsAllOff();         // same, at any time (faults, abort, reset)

void relayToCapacitor(bool on);   // K1: false = panel feeds the load (NC)
bool relayIsOnCapacitor();
void tracerCharge(bool on);       // Q1
void tracerDischarge(bool on);    // Q2

void pumpSet(bool on);            // Q3
bool pumpIsOn();

void rollerSet(uint8_t duty);     // 0 = stop. Always turns the same way.
// Carriage: +duty moves away from the dock, −duty towards it, 0 stops.
void driveSet(int duty);
int driveGet();
