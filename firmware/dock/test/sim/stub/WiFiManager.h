#pragma once
#include <Arduino.h>
class WiFiManager {
 public:
  void setConfigPortalTimeout(unsigned long) {}
  void setConnectTimeout(unsigned long) {}
  bool autoConnect(const char *ap, const char *pass);
  bool startConfigPortal(const char *ap, const char *pass);
};
