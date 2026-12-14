// Team Nexify — indoor control box (ESP32 #2, ESP32-WROOM-32)
// 2.8" ILI9341 screen + two buttons, wired as in the Control Board Guide.
// Talks to the dock over ESP-NOW; needs no Wi-Fi network of its own.
//
// Button 1 (G32) "Clean now": the left on-screen action (Clean now, Start, Stop, Pair...).
// Button 2 (G33) "Screen": next screen, or cancel/close.
// Touch is optional (see platformio.ini). With it built in, hold Screen while
// powering up to re-run touch calibration.
#include <Arduino.h>
#include <time.h>
#include "radio.h"
#include "ui.h"

#define PIN_BTN_CLEAN 32     // Button 1 "Clean now" → GND, INPUT_PULLUP
#define PIN_BTN_MODE  33     // Button 2 "Screen" → GND, INPUT_PULLUP

struct Button {
  uint8_t pin; bool last = true; uint32_t changedAt = 0;
  explicit Button(uint8_t p) : pin(p) {}   // the toolchain is C++11: no aggregate init with defaults
  // true once per press (falling edge, 40 ms debounce)
  bool pressed() {
    bool now = digitalRead(pin);
    if (now != last && millis() - changedAt > 40) {
      changedAt = millis(); last = now;
      return now == LOW;
    }
    return false;
  }
};
static Button bClean{PIN_BTN_CLEAN}, bMode{PIN_BTN_MODE};

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BTN_CLEAN, INPUT_PULLUP);
  pinMode(PIN_BTN_MODE, INPUT_PULLUP);
  setenv("TZ", "IST-5:30", 1);   // times shown in India Standard Time
  tzset();
  delay(50);
  bool recal = digitalRead(PIN_BTN_MODE) == LOW;
  Serial.println("\n=== Nexify control box 0.3.0 ===");
  uiBegin(recal);
  radioBegin();
}

void loop() {
  radioTick();
  if (bClean.pressed()) uiCleanButton();
  if (bMode.pressed()) uiModeButton();
  uiTick();
  delay(10);
}
