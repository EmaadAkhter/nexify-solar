// identity.h — who this dock is to the cloud.
//
// * Device id: "dock-" + the ESP32's Wi-Fi MAC (12 hex digits), unless one
//   was set with "pair id <id>".
// * Device key: 32 hex characters, written once at provisioning with
//   "pair key <key>" (backend/scripts/provision.py does it over USB).
//   Without one, the v1 secrets.h key is used.
// * API base: "pair url https://api.example.com" (default from secrets.h).
// All three live in NVS, so a firmware update keeps them.
#pragma once
#include <Arduino.h>

void identityBegin();
const char *identityId();
const char *identityKey();        // "" if none
const char *identityApiBase();    // no trailing slash, "" if none
bool identityHasV2Key();          // key came from provisioning (sign with HMAC)
void identitySetId(const String &id);
void identitySetKey(const String &key);
void identitySetApiBase(const String &url);
void identityPrint(Stream &s);
