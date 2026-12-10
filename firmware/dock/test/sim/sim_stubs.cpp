// sim_stubs.cpp — over-the-air updates and MQTT are not simulated: the dock
// uploads over HTTPS, as it does whenever MQTT is down, and never updates.
#include <Arduino.h>
#include "ota.h"
#include "mqtt.h"

void otaBootCheck() {}
void otaOffer(const char *, const char *, uint32_t, const char *) {}
void otaTick() {}
void otaConfirm() {}
bool otaBusy() { return false; }
void otaPrint(Stream &s) { s.println("ota: not simulated"); }

void mqttServerOffers(bool) {}
void mqttTick(bool) {}
bool mqttReady() { return false; }
bool mqttRequest(const String &, String &, uint16_t) { return false; }
bool mqttTakePoke() { return false; }
void mqttPause() {}
void mqttForget() {}
void mqttPrint(Stream &s) { s.println("mqtt: not simulated"); }
