// NVS stand-in: one in-memory store per simulated dock (kept across a simulated restart).
#pragma once
#include <Arduino.h>

class Preferences {
 public:
  bool begin(const char *ns, bool readOnly = false);
  void end() {}
  size_t getBytesLength(const char *key);
  size_t getBytes(const char *key, void *buf, size_t n);
  size_t putBytes(const char *key, const void *buf, size_t n);
  String getString(const char *key, const String &dflt = String());
  size_t putString(const char *key, const String &v);
  uint16_t getUShort(const char *key, uint16_t dflt = 0);
  size_t putUShort(const char *key, uint16_t v);
  uint32_t getUInt(const char *key, uint32_t dflt = 0);
  size_t putUInt(const char *key, uint32_t v);
  uint8_t getUChar(const char *key, uint8_t dflt = 0);
  size_t putUChar(const char *key, uint8_t v);
  bool getBool(const char *key, bool dflt = false);
  size_t putBool(const char *key, bool v);
  bool remove(const char *key);
  bool clear();
  bool isKey(const char *key);
 private:
  std::string ns_;
  bool ro_ = false;
};
