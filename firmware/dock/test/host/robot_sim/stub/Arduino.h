// Minimal Arduino + FreeRTOS stand-ins so src/robot.cpp builds on a PC (robot_sim.cpp).
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#include <string>
#include <algorithm>
using std::min; using std::max;
#define LOW 0
#define HIGH 1
uint32_t millis();
int digitalRead(int pin);
struct SerialStub {
  void printf(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); }
  void println(const char *s) { ::printf("%s\n", s); }
};
extern SerialStub Serial;
struct Stream {};
struct String { std::string s; String(const char *c = "") : s(c) {} };
// FreeRTOS
typedef void *QueueHandle_t;
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) (void)(m)
#define portEXIT_CRITICAL(m) (void)(m)
#define pdTRUE 1
#define pdMS_TO_TICKS(x) (x)
QueueHandle_t xQueueCreate(int n, int sz);
int xQueueSend(QueueHandle_t q, const void *item, int wait);
int xQueueReceive(QueueHandle_t q, void *item, int wait);
void vTaskDelay(int ms);
void xTaskCreatePinnedToCore(void (*fn)(void *), const char *, int, void *, int, void *, int);
