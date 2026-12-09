// ota.h — over-the-air firmware updates from the Nexify API.
//
// 1. The upload reply can carry {"ota":{"version","size","sha256","path"}}
//    when someone pressed "Update" in the console. cloud.cpp passes it here.
// 2. When the robot is parked and no I–V sweep is running, otaTick()
//    downloads the image with a signed GET, writes it to the other app slot
//    while hashing it, and checks the SHA-256 before switching to it.
// 3. The new build has to prove itself: it must finish an upload to the
//    cloud within 15 minutes and within 3 boots. If it can't, it switches
//    back to the previous slot by itself and reports "rolled_back". A build
//    that rolled back is never accepted again on this dock.
// Every step is reported as an "ota" event: installed, failed, rolled_back.
#pragma once
#include <Arduino.h>

void otaBootCheck();               // first thing in setup(): counts boots of an unconfirmed build
void otaOffer(const char *version, const char *path, uint32_t size, const char *sha256);
void otaTick();                    // from loop(): runs a waiting update when it is safe
void otaConfirm();                 // an upload succeeded: the running build is good
bool otaBusy();                    // a download is in progress
void otaPrint(Stream &s);          // console "ota"
