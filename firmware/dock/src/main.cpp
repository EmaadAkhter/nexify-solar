// Team Nexify — dock firmware (ESP32 #1, ESP32-WROOM-32)
// Solar panel health monitor + cleaning robot controller.
//
// Order matters in setup(): outputs go safe before anything else, so a reset
// can never leave the pump, motors or tracer MOSFETs switched on.
#include <Arduino.h>
#include "compat.h"
#include "outputs.h"
#include "settings.h"
#include "sensors.h"
#include "robot.h"
#include "cloud.h"
#include "link.h"
#include "app.h"
#include "console.h"
#include "identity.h"
#include "version.h"
#include "ota.h"
#include "rtc.h"

void setup() {
  outputsSafeBoot();
  Serial.begin(115200);
  delay(200);
  Serial.println("\n=== Nexify dock firmware " FW_VERSION " ===");

  otaBootCheck();                  // counts boots of a new, unconfirmed build; may roll back
  settingsLoad();
  identityBegin();
  Serial.printf("device id %s\n", identityId());
  outputsAllOff();                 // re-apply the relay level from saved settings

  if (!sensors.begin()) Serial.println("[setup] sensor chips missing: type 'scan' to check the I2C bus");
  rtcBegin();                      // DS3231 time, if fitted, before anything needs the clock
  robotBegin();
  cloudBegin();                    // may hold up to 3 min in the Wi-Fi setup hotspot on first boot
  linkBegin();
  appBegin();
  watchdogBegin(30);               // reset if loop() stalls for 30 s; outputs go safe on boot
  Serial.println("Ready. Type 'help' for commands.");
}

void loop() {
  consolePoll();
  rtcTick();
  appLoop();
  otaTick();
  watchdogFeed();
  delay(5);
}
