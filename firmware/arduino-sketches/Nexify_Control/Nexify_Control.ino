/*
  ============================================================================
  TEAM NEXIFY - CONTROL BOX (ESP32 #2)
  Indoor display: shows the dock's diagnosis and readings, buttons to clean.
  ----------------------------------------------------------------------------
  Board   : ESP32 Dev Module (ESP32-WROOM-32, 38-pin)
  Display : 2.8" SPI TFT, ILI9341, 240x320 (touch not used)
  Libraries (Arduino Library Manager):
            Adafruit GFX Library
            Adafruit ILI9341
  ----------------------------------------------------------------------------
  Joins the dock's Wi-Fi "Nexify-Solar" and reads http://192.168.4.1/csv
  every 2 s.
  Button 1 (GPIO32): short press = Clean now, hold 2 s = STOP
  Button 2 (GPIO33): next screen
  ----------------------------------------------------------------------------
  TFT wiring (see wiring PDF):
   VCC 3V3 | GND | CS 15 | RESET 4 | DC 2 | SDI(MOSI) 23 | SCK 18 | LED 3V3 | SDO(MISO) 19
  ============================================================================
*/

#include <WiFi.h>
#include <HTTPClient.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>

const char* AP_SSID = "Nexify-Solar";
const char* AP_PASS = "nexify123";
const char* DOCK    = "http://192.168.4.1";

#define TFT_CS   15
#define TFT_DC   2
#define TFT_RST  4
const int BTN_CLEAN  = 32;
const int BTN_SCREEN = 33;

Adafruit_ILI9341 tft(TFT_CS, TFT_DC, TFT_RST);

// colours (RGB565)
#define C_BG     0x10A6   // dark navy
#define C_HEAD   0x0410   // teal
#define C_TEXT   0xFFFF
#define C_DIM    0xAD55
#define C_GREEN  0x1CEE
#define C_ORANGE 0xDC43
#define C_RED    0xC1C5
#define C_GREY   0x4228

// data from the dock
float dP = NAN, dV = NAN, dI = NAN, dPR = NAN, dGc = NAN, dSR = NAN, dDust = NAN, dTp = NAN, dTa = NAN;
String dRobot = "-", dVerdict = "Connecting...", dRecovery = "-";
bool   online = false;
int    screenNo = 0;
bool   needStatic = true;
String toast = "";
uint32_t toastUntil = 0;

uint32_t lastFetch = 0, lastWifiTry = 0;

// ----------------------------------------------------------------------------
String field(const String& s, int idx) {
  int start = 0;
  for (int k = 0; k < idx; k++) {
    start = s.indexOf(',', start);
    if (start < 0) return "";
    start++;
  }
  int end = s.indexOf(',', start);
  return (end < 0) ? s.substring(start) : s.substring(start, end);
}
float fnum(const String& s) { return (s == "x" || s.length() == 0) ? NAN : s.toFloat(); }

bool fetchDock() {
  if (WiFi.status() != WL_CONNECTED) return false;
  HTTPClient http;
  http.setTimeout(1500);
  http.begin(String(DOCK) + "/csv");
  int code = http.GET();
  if (code != 200) { http.end(); return false; }
  String s = http.getString();
  http.end();
  // P,V,I,PR,Gc,SR,DustRise,Tp,Ta,Robot,Verdict,Recovery
  dP = fnum(field(s, 0)); dV = fnum(field(s, 1)); dI = fnum(field(s, 2)); dPR = fnum(field(s, 3));
  dGc = fnum(field(s, 4)); dSR = fnum(field(s, 5)); dDust = fnum(field(s, 6));
  dTp = fnum(field(s, 7)); dTa = fnum(field(s, 8));
  dRobot = field(s, 9); dVerdict = field(s, 10); dRecovery = field(s, 11);
  return true;
}

bool sendCmd(const char* path) {
  if (WiFi.status() != WL_CONNECTED) return false;
  HTTPClient http;
  http.setTimeout(1500);
  http.begin(String(DOCK) + path);
  int code = http.GET();
  if (code == 200) toast = http.getString(); else toast = "Dock not reachable";
  http.end();
  toastUntil = millis() + 3000;
  return code == 200;
}

// ----------------------------------------------------------------------------
uint16_t verdictColour(const String& v) {
  if (!online) return C_GREY;
  if (v.indexOf("Normal") >= 0 || v.indexOf("Cloudy") >= 0) return C_GREEN;
  if (v.indexOf("Dust") >= 0 || v.indexOf("low") >= 0 || v.indexOf("Shade") >= 0) return C_ORANGE;
  if (v.indexOf("fault") >= 0 || v.indexOf("error") >= 0 || v.indexOf("Ref") >= 0) return C_RED;
  return C_GREY;
}

String fmt(float x, int d, const char* unit) {
  if (isnan(x)) return "-";
  return String(x, d) + unit;
}

void drawHeader() {
  tft.fillRect(0, 0, 320, 28, C_HEAD);
  tft.setTextColor(C_TEXT); tft.setTextSize(2);
  tft.setCursor(8, 6); tft.print("TEAM NEXIFY");
  tft.setTextSize(1); tft.setCursor(170, 11);
  tft.print(screenNo == 0 ? "Panel health" : "Details");
}

void drawFooter() {
  tft.fillRect(0, 222, 320, 18, C_BG);
  tft.setTextSize(1); tft.setTextColor(C_DIM);
  tft.setCursor(6, 228);
  if (millis() < toastUntil) { tft.setTextColor(C_TEXT); tft.print(toast.substring(0, 50)); }
  else tft.print("BTN1: clean (hold = STOP)   BTN2: next screen");
}

void drawVerdict() {
  uint16_t c = verdictColour(dVerdict);
  tft.fillRoundRect(6, 34, 308, 58, 8, c);
  tft.setTextColor(C_TEXT); tft.setTextSize(2);
  String v = online ? dVerdict : String("Dock offline - check power");
  int cut = v.indexOf(" - ");
  String l1 = (cut >= 0) ? v.substring(0, cut) : v;
  String l2 = (cut >= 0) ? v.substring(cut + 3) : "";
  tft.setCursor(14, 44); tft.print(l1.substring(0, 24));
  tft.setCursor(14, 68); tft.print(l2.substring(0, 24));
}

void row(int y, const char* label, const String& value) {
  tft.fillRect(0, y, 320, 22, C_BG);
  tft.setTextSize(2);
  tft.setTextColor(C_DIM);  tft.setCursor(10, y + 3);  tft.print(label);
  tft.setTextColor(C_TEXT); tft.setCursor(170, y + 3); tft.print(value);
}

void drawScreen() {
  if (needStatic) { tft.fillScreen(C_BG); drawHeader(); needStatic = false; }
  drawVerdict();
  if (screenNo == 0) {
    row(100, "Power",     fmt(dP, 2, " W"));
    row(124, "Perf ratio", isnan(dPR) ? String("-") : String(dPR * 100, 0) + " %");
    row(148, "Sunlight",  fmt(dGc, 0, " W/m2"));
    row(172, "Soiling",   fmt(dSR, 3, ""));
    row(196, "Robot",     dRobot);
  } else {
    row(100, "Voltage",   fmt(dV, 2, " V"));
    row(124, "Current",   fmt(dI, 3, " A"));
    row(148, "Panel temp", fmt(dTp, 1, " C"));
    row(172, "Air temp",  fmt(dTa, 1, " C"));
    row(196, "Dust rise", fmt(dDust, 3, " V"));
  }
  drawFooter();
}

void drawRecoveryLine() {
  // show the recovery result in the footer once, when it changes
  static String lastRec = "-";
  if (dRecovery != lastRec && dRecovery.length() > 1 && dRecovery != "-") {
    toast = "Recovery: " + dRecovery;
    toastUntil = millis() + 6000;
  }
  lastRec = dRecovery;
}

// ----------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  pinMode(BTN_CLEAN,  INPUT_PULLUP);
  pinMode(BTN_SCREEN, INPUT_PULLUP);

  tft.begin();
  tft.setRotation(1);               // landscape 320 x 240
  tft.fillScreen(C_BG);
  drawHeader();
  tft.setTextColor(C_TEXT); tft.setTextSize(2);
  tft.setCursor(10, 110); tft.print("Connecting to dock...");

  WiFi.mode(WIFI_STA);
  WiFi.begin(AP_SSID, AP_PASS);
  lastWifiTry = millis();
}

void loop() {
  // Wi-Fi reconnect
  if (WiFi.status() != WL_CONNECTED && millis() - lastWifiTry > 8000) {
    WiFi.disconnect(); WiFi.begin(AP_SSID, AP_PASS);
    lastWifiTry = millis();
  }

  // Button 1: short = clean, hold 2 s = stop
  static bool b1Prev = HIGH; static uint32_t b1Down = 0; static bool b1Long = false;
  bool b1 = digitalRead(BTN_CLEAN);
  if (b1Prev == HIGH && b1 == LOW) { b1Down = millis(); b1Long = false; }
  if (b1 == LOW && !b1Long && millis() - b1Down > 2000) { sendCmd("/stop"); b1Long = true; drawFooter(); }
  if (b1Prev == LOW && b1 == HIGH && !b1Long && millis() - b1Down > 50) { sendCmd("/clean"); drawFooter(); }
  b1Prev = b1;

  // Button 2: next screen
  static bool b2Prev = HIGH; static uint32_t b2Down = 0;
  bool b2 = digitalRead(BTN_SCREEN);
  if (b2Prev == HIGH && b2 == LOW) b2Down = millis();
  if (b2Prev == LOW && b2 == HIGH && millis() - b2Down > 50) {
    screenNo = (screenNo + 1) % 2; needStatic = true; drawScreen();
  }
  b2Prev = b2;

  // refresh every 2 s
  if (millis() - lastFetch > 2000) {
    lastFetch = millis();
    online = fetchDock();
    if (online && dRobot == "Parked") drawRecoveryLine();
    drawScreen();
    Serial.printf("online=%d P=%.2f PR=%.2f verdict=%s\n", online, dP, dPR, dVerdict.c_str());
  }
}
