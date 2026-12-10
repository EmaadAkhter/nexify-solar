// mqtt.h — MQTT over TLS to the Nexify broker, with this dock's own certificate.
//
// * Enrolling: when the API says it has MQTT (whoami "mqtt": true), the dock
//   makes an EC P-256 key, keeps it in flash, and sends a certificate signing
//   request to POST /v1/device/mqtt (HMAC-signed like every upload). The key
//   never leaves the dock. The certificate is renewed a month before it ends.
// * Uploads: the same batch and HMAC as HTTPS, published on nexify/<id>/up as
//   "<ts> <sig> <rid>\n<body>"; the reply comes back on nexify/<id>/down with
//   the same rid. If MQTT is down or the batch is too big, cloud.cpp uses HTTPS.
// * Push: the server sends {"poke":true} when a console command is waiting, so
//   "Clean now" and "Stop" arrive in about a second instead of 30.
#pragma once
#include <Arduino.h>

void mqttServerOffers(bool yes);   // from whoami: the API can issue certificates
void mqttTick(bool canBlock);      // from cloudTick; canBlock=false while the robot moves
bool mqttReady();                  // connected and subscribed
// Send one signed upload and wait for its reply. False if MQTT is not up, the
// body is too big, or no reply came in time (the caller then uses HTTPS).
bool mqttRequest(const String &body, String &reply, uint16_t timeoutMs);
bool mqttTakePoke();
void mqttPause();                  // drop the link for a while (an update is downloading)               // the server asked for an upload now
void mqttForget();                 // console "mqtt reset": drop key and certificate
void mqttPrint(Stream &s);         // console "mqtt"
