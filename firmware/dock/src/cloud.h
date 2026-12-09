// cloud.h — Wi-Fi, clock, uploads and sky data.
//
// * Wi-Fi: on first boot (or when the saved network is gone) the dock opens a
//   hotspot "Nexify-Dock"; join it from a phone and pick the home network.
//   After 3 minutes it gives up and runs offline; everything still works
//   except uploads and Open-Meteo.
// * Uploads: readings, I–V sweeps and events are batched and POSTed to the
//   ingest endpoint every 30 s. If that fails they go to a queue file in
//   flash (LittleFS) and are sent, oldest first, when the link is back.
//   The reply can carry console commands (Clean now / Stop): see
//   appHandleCommand().
// * Sky data: Open-Meteo tilted irradiance for the panel's plane, hourly,
//   interpolated. This is reference layer 4.
#pragma once
#include <Arduino.h>

void cloudBegin();                 // Wi-Fi (setup portal if needed), NTP, LittleFS
void cloudTick();                  // call from loop(); while the robot moves only a short poll for "stop"
void cloudQueue(const String &jsonLine);   // one item: {"k":"r"|"s"|"e", ...}
void cloudSaveQueue();             // write the RAM queue to flash (before a restart)
bool cloudWifiUp();
bool cloudTimeOk();
bool cloudLastUploadOk();
uint32_t cloudQueuedOnDisk();      // bytes waiting in the offline queue
// Open-Meteo irradiance on the panel plane now, W/m². NaN if unknown or stale.
float skyIrradianceNow();
bool skyOk();
void cloudStartPortal();           // console: re-open the Wi-Fi setup hotspot
// Pairing with the web console: ask the API for a claim code (blocks up to
// ~8 s; refuses while the robot moves). On failure `message` says why.
bool cloudRequestClaimCode(String &code, String &url, uint16_t &expiresS, String &message);
bool cloudClaimed();
// POST to the API signed with the dock's key (used by mqtt.cpp to enroll).
int cloudSignedPost(const char *path, const String &body, String *reply, uint16_t timeoutMs);               // the API says this dock belongs to a site
