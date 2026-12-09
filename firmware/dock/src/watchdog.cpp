#include "compat.h"
#include "outputs.h"

static volatile uint32_t lastFeed = 0;
static uint32_t limitMs = 30000;

static void guardTask(void *) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    if (lastFeed && (int32_t)(millis() - lastFeed) > (int32_t)limitMs) {
      outputsAllOff();
      Serial.println("[watchdog] main loop stalled: outputs off, restarting");
      delay(200);
      ESP.restart();
    }
  }
}

void watchdogBegin(uint32_t timeoutS) {
  limitMs = timeoutS * 1000UL;
  lastFeed = millis();
  xTaskCreatePinnedToCore(guardTask, "guard", 2048, nullptr, 4, nullptr, 0);
}

void watchdogFeed() { lastFeed = millis(); }

// Allow one long blocking job (Wi-Fi setup hotspot): no reset for ms more.
void watchdogAllow(uint32_t ms) { lastFeed = millis() + ms; }
