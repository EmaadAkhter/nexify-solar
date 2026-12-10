#include "sensors.h"
#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <time.h>
#include "pins.h"
#include "config.h"
#include "settings.h"

Sensors sensors;
static OneWire oneWire(PIN_ONEWIRE);
static DallasTemperature dallas(&oneWire);
static DeviceAddress probeAddr[2];

bool Sensors::begin() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
  inaOk_ = ina_.begin(Wire, I2C_ADDR_INA226);
  adsOk_ = ads_.begin(Wire, I2C_ADDR_ADS1115);

  pinMode(PIN_DUST_LED, OUTPUT);
  digitalWrite(PIN_DUST_LED, LOW);

  dallas.begin();
  dallas.setWaitForConversion(false);   // never block the loop for 750 ms
  probes_ = 0;
  for (int k = 0; k < 2; k++)
    if (dallas.getAddress(probeAddr[k], k)) { dallas.setResolution(probeAddr[k], 12); probes_++; }
  if (probes_) { dallas.requestTemperatures(); tempRequested_ = true; }

  Serial.printf("[sensors] INA226 %s, ADS1115 %s, DS18B20 x%d\n",
                inaOk_ ? "ok" : "MISSING", adsOk_ ? "ok" : "MISSING", probes_);
  return inaOk_ && adsOk_;
}

float Sensors::readDustRaw() {
  if (!adsOk_) return NAN;
  // LED pulsed: read with it off, then on; ambient light cancels out.
  float sum = 0;
  const int N = 6;
  for (int k = 0; k < N; k++) {
    float off, on;
    digitalWrite(PIN_DUST_LED, LOW);
    delayMicroseconds(300);
    if (!ads_.readVolts(ADS_CH_DUST, AdsGain::FS_4V096, AdsRate::SPS_860, off)) { digitalWrite(PIN_DUST_LED, LOW); return NAN; }
    digitalWrite(PIN_DUST_LED, HIGH);
    delayMicroseconds(300);
    bool ok = ads_.readVolts(ADS_CH_DUST, AdsGain::FS_4V096, AdsRate::SPS_860, on);
    digitalWrite(PIN_DUST_LED, LOW);
    if (!ok) return NAN;
    sum += off - on;          // more dust → more IR back → photo pulls A2 lower when ON
  }
  return sum / N;
}

Reading Sensors::read() {
  Reading r;
  r.ms = millis();
  time_t now = time(nullptr);
  r.epoch = now > 1700000000 ? (uint32_t)now : 0;

  // Panel
  if (inaOk_) {
    r.panelOk = ina_.read(r.panelV, r.panelI, settings.shuntOhms, settings.currentCal);
    if (r.panelI < 0 && r.panelI > -0.01f) r.panelI = 0;  // tiny offset at night
    r.panelP = r.panelV * r.panelI;
  }

  // Reference cells: ±1.024 V range, 128 SPS, average 4
  if (adsOk_) {
    bool a = ads_.readAverage(ADS_CH_CLEAN_CELL, AdsGain::FS_1V024, AdsRate::SPS_128, 4, r.vClean);
    bool b = ads_.readAverage(ADS_CH_TWIN_CELL, AdsGain::FS_1V024, AdsRate::SPS_128, 4, r.vTwin);
    r.refOk = a && b;
    if (r.refOk) {
      r.gClean = max(0.0f, r.vClean * settings.cleanWm2PerV);
      r.gTwin = max(0.0f, r.vTwin * settings.twinWm2PerV);
      if (r.gClean > (settings.demoMode ? DEMO_G_JUDGE_MIN : 150.0f) && settings.ratioBaseline > 0)
        r.soilingRatio = (r.gTwin / r.gClean) / settings.ratioBaseline;
    }
    r.dustRaw = readDustRaw();
    r.dustOk = !isnan(r.dustRaw);
    if (r.dustOk && settings.dustBaseline > 0.005f)
      r.dustIndex = (r.dustRaw / settings.dustBaseline - 1.0f) * 100.0f;
  }

  // Temperatures: read the conversion requested last time, then start the next one.
  if (probes_ && tempRequested_) {
    float t[2] = {NAN, NAN};
    for (int k = 0; k < probes_; k++) {
      float c = dallas.getTempC(probeAddr[k]);
      if (c > -55 && c < 125 && c != 85.0f) t[k] = c;   // 85 °C = power-on value, not a reading
    }
    uint8_t p = settings.panelProbe < 2 ? settings.panelProbe : 0;
    r.tPanel = t[p];
    r.tAir = probes_ > 1 ? t[1 - p] : NAN;
    r.tempOk = !isnan(r.tPanel);
  }
  if (probes_) { dallas.requestTemperatures(); tempRequested_ = true; }
  return r;
}

bool Sensors::readPanelFast(float &v, float &i) {
  return ina_.read(v, i, settings.shuntOhms, settings.currentCal);
}

void Sensors::i2cScan(Stream &s) {
  s.println("I2C scan (expect 0x40 INA226 and 0x48 ADS1115; 0x68 clock and 0x57 its memory, if fitted):");
  int found = 0;
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) { s.printf("  found 0x%02X\n", a); found++; }
  }
  if (!found) s.println("  nothing found: check SDA=21, SCL=22, 3.3 V and GND");
}

String Sensors::probeRom(int k) {
  if (k < 0 || k >= probes_) return "";
  char b[17];
  for (int i = 0; i < 8; i++) snprintf(b + 2 * i, 3, "%02x", probeAddr[k][i]);
  return String(b);
}
