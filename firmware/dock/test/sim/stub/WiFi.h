// Wi-Fi stand-in: connected or not as the scenario says.
#pragma once
#include <Arduino.h>
typedef enum { WL_IDLE_STATUS = 0, WL_CONNECTED = 3, WL_DISCONNECTED = 6 } wl_status_t;
typedef enum { WIFI_OFF = 0, WIFI_STA = 1, WIFI_AP = 2, WIFI_AP_STA = 3 } wifi_mode_t;
typedef enum { WIFI_IF_STA = 0, WIFI_IF_AP = 1 } wifi_interface_t;
class WiFiClass {
 public:
  wl_status_t status();
  bool mode(wifi_mode_t) { return true; }
  bool setSleep(bool) { return true; }
  bool reconnect();
  String SSID();
  String macAddress();
  uint8_t *macAddress(uint8_t *mac);
  int32_t channel() { return 6; }
};
extern WiFiClass WiFi;
// configTzTime lives in esp32-hal-time in the real core.
void configTzTime(const char *tz, const char *server1, const char *server2 = nullptr, const char *server3 = nullptr);
