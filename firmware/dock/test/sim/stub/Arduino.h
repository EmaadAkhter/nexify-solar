// Arduino-ESP32 stand-ins for the whole-device simulation (test/sim). Just enough
// of the core for the dock firmware to build and run on a PC against simulated
// hardware: time comes from the simulation clock, pins and buses from sim_world.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <string>
#include <algorithm>
#include <time.h>
#include <sys/time.h>

using std::min;
using std::max;

#define ARDUINO 10819
#define ESP_ARDUINO_VERSION_MAJOR 2
#define LOW 0
#define HIGH 1
#define INPUT 0x01
#define OUTPUT 0x03
#define INPUT_PULLUP 0x05
#define F(s) (s)
#define PROGMEM
#define IRAM_ATTR

// ---------------------------------------------------------------- time
uint32_t millis();
uint32_t micros();
void delay(uint32_t ms);
void delayMicroseconds(uint32_t us);
static inline void yield() { delay(0); }

// ---------------------------------------------------------------- pins
void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t level);
int digitalRead(uint8_t pin);
void ledcSetup(uint8_t ch, uint32_t freq, uint8_t bits);
void ledcAttachPin(uint8_t pin, uint8_t ch);
void ledcWrite(uint8_t ch, uint32_t duty);

// ---------------------------------------------------------------- String
class String {
 public:
  String() {}
  String(const char *c) : s_(c ? c : "") {}
  String(const std::string &s) : s_(s) {}
  String(char c) : s_(1, c) {}
  String(int v) : s_(std::to_string(v)) {}
  String(unsigned v) : s_(std::to_string(v)) {}
  String(long v) : s_(std::to_string(v)) {}
  String(unsigned long v) : s_(std::to_string(v)) {}
  String(long long v) : s_(std::to_string(v)) {}
  String(unsigned long long v) : s_(std::to_string(v)) {}
  String(float v, int dp = 2) { fmt(v, dp); }
  String(double v, int dp = 2) { fmt(v, dp); }
  const char *c_str() const { return s_.c_str(); }
  unsigned length() const { return (unsigned)s_.size(); }
  void reserve(unsigned n) { s_.reserve(n); }
  bool concat(const String &o) { s_ += o.s_; return true; }
  String &operator+=(const String &o) { s_ += o.s_; return *this; }
  String &operator+=(const char *o) { s_ += o ? o : ""; return *this; }
  String &operator+=(char c) { s_ += c; return *this; }
  String &operator+=(int v) { s_ += std::to_string(v); return *this; }
  String &operator+=(unsigned v) { s_ += std::to_string(v); return *this; }
  String &operator+=(long v) { s_ += std::to_string(v); return *this; }
  String &operator+=(unsigned long v) { s_ += std::to_string(v); return *this; }
  String &operator+=(float v) { s_ += String(v).s_; return *this; }
  String &operator+=(double v) { s_ += String(v).s_; return *this; }
  bool operator==(const String &o) const { return s_ == o.s_; }
  bool operator==(const char *o) const { return s_ == (o ? o : ""); }
  bool operator!=(const String &o) const { return s_ != o.s_; }
  bool operator!=(const char *o) const { return !(*this == o); }
  bool operator<(const String &o) const { return s_ < o.s_; }
  char operator[](unsigned i) const { return i < s_.size() ? s_[i] : 0; }
  char &operator[](unsigned i) { return s_[i]; }
  char charAt(unsigned i) const { return (*this)[i]; }
  int indexOf(char c, unsigned from = 0) const { size_t p = s_.find(c, from); return p == std::string::npos ? -1 : (int)p; }
  int indexOf(const String &t, unsigned from = 0) const { size_t p = s_.find(t.s_, from); return p == std::string::npos ? -1 : (int)p; }
  int lastIndexOf(char c) const { size_t p = s_.rfind(c); return p == std::string::npos ? -1 : (int)p; }
  int lastIndexOf(const String &t) const { size_t p = s_.rfind(t.s_); return p == std::string::npos ? -1 : (int)p; }
  String substring(unsigned a) const { return a >= s_.size() ? String() : String(s_.substr(a)); }
  String substring(unsigned a, unsigned b) const {
    if (a > b) std::swap(a, b);
    if (a >= s_.size()) return String();
    return String(s_.substr(a, std::min<size_t>(b, s_.size()) - a));
  }
  bool startsWith(const String &p) const { return s_.compare(0, p.s_.size(), p.s_) == 0; }
  bool endsWith(const String &p) const { return s_.size() >= p.s_.size() && s_.compare(s_.size() - p.s_.size(), p.s_.size(), p.s_) == 0; }
  void trim() {
    size_t a = 0, b = s_.size();
    while (a < b && isspace((unsigned char)s_[a])) a++;
    while (b > a && isspace((unsigned char)s_[b - 1])) b--;
    s_ = s_.substr(a, b - a);
  }
  void replace(const String &f, const String &t) {
    if (f.s_.empty()) return;
    size_t p = 0;
    while ((p = s_.find(f.s_, p)) != std::string::npos) { s_.replace(p, f.s_.size(), t.s_); p += t.s_.size(); }
  }
  void toLowerCase() { for (auto &c : s_) c = (char)tolower((unsigned char)c); }
  void toUpperCase() { for (auto &c : s_) c = (char)toupper((unsigned char)c); }
  long toInt() const { return atol(s_.c_str()); }
  float toFloat() const { return (float)atof(s_.c_str()); }
  bool isEmpty() const { return s_.empty(); }
  void remove(unsigned i) { if (i < s_.size()) s_.erase(i); }
  void remove(unsigned i, unsigned n) { if (i < s_.size()) s_.erase(i, n); }
  // ArduinoJson writer support
  size_t write(uint8_t c) { s_ += (char)c; return 1; }
  const std::string &str() const { return s_; }
 private:
  void fmt(double v, int dp) { char b[64]; snprintf(b, sizeof b, "%.*f", dp, v); s_ = b; }
  std::string s_;
};
inline String operator+(const String &a, const String &b) { String r(a); r += b; return r; }
inline String operator+(const String &a, const char *b) { String r(a); r += b; return r; }
inline String operator+(const char *a, const String &b) { String r(a); r += b; return r; }
inline String operator+(const String &a, char b) { String r(a); r += b; return r; }
inline String operator+(const String &a, int b) { String r(a); r += b; return r; }
inline String operator+(const String &a, unsigned b) { String r(a); r += b; return r; }
inline String operator+(const String &a, long b) { String r(a); r += b; return r; }
inline String operator+(const String &a, unsigned long b) { String r(a); r += b; return r; }
inline String operator+(const String &a, float b) { String r(a); r += b; return r; }
inline String operator+(const String &a, double b) { String r(a); r += b; return r; }

// ---------------------------------------------------------------- Print / Stream
class Print {
 public:
  virtual ~Print() {}
  virtual size_t write(uint8_t c) = 0;
  virtual size_t write(const uint8_t *b, size_t n) { size_t k = 0; while (k < n) write(b[k++]); return n; }
  size_t write(const char *s) { return write((const uint8_t *)s, strlen(s)); }
  size_t print(const char *s) { return write(s); }
  size_t print(const String &s) { return write(s.c_str()); }
  size_t print(char c) { return write((uint8_t)c); }
  size_t print(int v) { return print(String(v)); }
  size_t print(unsigned v) { return print(String(v)); }
  size_t print(long v) { return print(String(v)); }
  size_t print(unsigned long v) { return print(String(v)); }
  size_t print(double v, int dp = 2) { return print(String(v, dp)); }
  size_t println() { return write("\n"); }
  template <typename T> size_t println(const T &v) { size_t n = print(v); return n + write("\n"); }
  size_t printf(const char *f, ...) __attribute__((format(printf, 2, 3))) {
    char b[1024]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a);
    write((const uint8_t *)b, strlen(b)); return n;
  }
  virtual void flush() {}
};

class Printable {
 public:
  virtual ~Printable() {}
  virtual size_t printTo(Print &p) const = 0;
};

class Stream : public Print {
 public:
  virtual int available() = 0;
  virtual int read() = 0;
  virtual int peek() { return -1; }
  void setTimeout(unsigned long) {}
  size_t readBytes(char *buf, size_t n) { size_t k = 0; int c; while (k < n && (c = read()) >= 0) buf[k++] = (char)c; return k; }
  String readStringUntil(char t) { std::string s; int c; while ((c = read()) >= 0 && c != t) s += (char)c; return String(s); }
};

class HardwareSerial : public Stream {
 public:
  void begin(unsigned long) {}
  size_t write(uint8_t c) override;
  size_t write(const uint8_t *b, size_t n) override;
  using Print::write;
  int available() override;
  int read() override;
};
extern HardwareSerial Serial;

// ---------------------------------------------------------------- ESP
struct EspClass {
  void restart();
  uint32_t getFreeHeap() { return 180000; }
};
extern EspClass ESP;

// ---------------------------------------------------------------- FreeRTOS
typedef void *QueueHandle_t;
typedef void *TaskHandle_t;
typedef int portMUX_TYPE;
typedef int BaseType_t;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) (void)(m)
#define portEXIT_CRITICAL(m) (void)(m)
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define pdMS_TO_TICKS(x) (x)
#define portMAX_DELAY 0xFFFFFFFFu
QueueHandle_t xQueueCreate(int n, int size);
int xQueueSend(QueueHandle_t q, const void *item, uint32_t wait);
int xQueueReceive(QueueHandle_t q, void *item, uint32_t wait);
void vTaskDelay(uint32_t ms);
BaseType_t xTaskCreatePinnedToCore(void (*fn)(void *), const char *name, uint32_t stack, void *arg, int prio,
                                   TaskHandle_t *handle, int core);
