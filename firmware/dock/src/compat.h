// compat.h — hides the API differences between Arduino-ESP32 2.x and 3.x
// (PWM and the task watchdog changed names), so the code builds on either.
#pragma once
#include <Arduino.h>

#ifndef ESP_ARDUINO_VERSION_MAJOR
#define ESP_ARDUINO_VERSION_MAJOR 2
#endif

static inline void pwmAttach(uint8_t pin, uint8_t channel, uint32_t freq, uint8_t bits) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  (void)channel;
  ledcAttach(pin, freq, bits);
#else
  ledcSetup(channel, freq, bits);
  ledcAttachPin(pin, channel);
#endif
}

static inline void pwmWrite(uint8_t pin, uint8_t channel, uint32_t duty) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  (void)channel;
  ledcWrite(pin, duty);
#else
  (void)pin;
  ledcWrite(channel, duty);
#endif
}

// Loop watchdog. The ESP-IDF task watchdog is already started by the core
// with a 5 s timeout that differs between core versions, too short for a
// TLS upload. So we run our own: a small task checks that loop() has fed it
// within timeoutS seconds; if not, it switches every output off and restarts.
void watchdogBegin(uint32_t timeoutS);
void watchdogFeed();
void watchdogAllow(uint32_t ms);
