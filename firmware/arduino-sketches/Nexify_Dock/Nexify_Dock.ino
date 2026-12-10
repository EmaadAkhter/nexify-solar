/*
  ============================================================================
  TEAM NEXIFY - DOCK CONTROLLER (ESP32 #1)
  Solar Panel Health, Performance & Autonomous Maintenance System
  Vishwakarma Awards 2026-27, Stage 3 prototype
  ----------------------------------------------------------------------------
  Board   : ESP32 Dev Module (ESP32-WROOM-32, 38-pin)
  Libraries (Arduino Library Manager):
            INA226 by Rob Tillaart
            Adafruit ADS1X15
            OneWire
            DallasTemperature
  ----------------------------------------------------------------------------
  What it does
   1. Every few seconds: reads panel V/I/P (INA226), sunlight from the clean
      and twin reference cells + dust sensor (ADS1115), temperatures (DS18B20).
   2. Works out the expected power and the performance ratio (PR).
   3. Diagnoses: normal / cloudy / dust / shade / electrical fault / ref-cell.
   4. Runs the cleaning robot (spray + rollers + limit switches), on command
      or automatically when dust is diagnosed.
   5. Optional I-V sweep (capacitor tracer).
   6. Creates Wi-Fi "Nexify-Solar". Phone -> http://192.168.4.1 = dashboard.
      The control box (ESP32 #2) reads http://192.168.4.1/csv
   7. Prints a LOG line on Serial (115200) every sample for data recording.
  ----------------------------------------------------------------------------
  Pin map matches "Team_Nexify_Wiring_Diagrams.pdf".
  ============================================================================
*/

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Adafruit_ADS1X15.h>
#include "INA226.h"

// ============================================================================
//  SETTINGS YOU MAY NEED TO CHANGE
// ============================================================================
#define DEMO_MODE 1          // 1 = fast timings for testing / video, 0 = real timings

const char* AP_SSID = "Nexify-Solar";
const char* AP_PASS = "nexify123";          // at least 8 characters

// INA226 shunt: on-board R100 (0.1) in parallel with 3 x 0.15 ohm  = 0.0333 ohm
// CALIBRATE: new = old x (INA226 amps / multimeter amps)
const float SHUNT_OHM = 0.0333f;
const float INA_MAX_A = 2.0f;

// Relay: set after the relay test. HIGH if it clicks ON when GPIO26 is HIGH.
const int  RELAY_ON_LEVEL = HIGH;

// Carriage: flip if the robot drives the wrong way
const bool OUT_IS_FORWARD = true;
const int  DRIVE_SPEED      = 200;   // 0-255, BO motors (dry passes)
const int  DRIVE_SPEED_WET  = 150;   // slower on the spray pass
const int  ROLLER_SPEED     = 180;   // 0-255, roller motor

// Temperature probes: swap 0/1 if panel and air are reversed
const int  TEMP_PANEL_INDEX = 0;

// Reference cell: volts across its 2.2 ohm resistor at 1000 W/m2
// (cell Isc 0.2 A x 2.2 ohm = 0.44 V). Fine-tune if you have a reference.
const float CELL_V_AT_1000 = 0.44f;

const float TEMP_COEFF  = -0.004f;   // power change per degC above 25 C
const float PR_LOW      = 0.90f;     // below this = output low
const float PR_HIGH     = 1.05f;     // above this = reference cell suspect
const float SR_DIRTY    = 0.95f;     // twin/clean below this = soiled
const float DUST_RISE_V = 0.05f;     // dust sensor rise above clean baseline
const float G_MIN       = 50.0f;     // W/m2, below = night / very low light
const float G_CLOUDY    = 400.0f;    // W/m2, below with normal PR = cloudy

#if DEMO_MODE
const uint32_t SAMPLE_MS             = 2000;
const int      LOW_SAMPLES           = 3;               // ~6 s of low PR
const uint32_t CLEAN_MIN_INTERVAL_MS = 2UL * 60 * 1000;  // 2 min between auto cleans
const uint32_t RECOVERY_WAIT_MS      = 20UL * 1000;
const uint32_t WIPE_INTERVAL_MS      = 0;                // 0 = no automatic cell wipe
#else
const uint32_t SAMPLE_MS             = 10000;
const int      LOW_SAMPLES           = 60;               // 10 minutes of low PR
const uint32_t CLEAN_MIN_INTERVAL_MS = 6UL * 3600 * 1000;
const uint32_t RECOVERY_WAIT_MS      = 10UL * 60 * 1000;
const uint32_t WIPE_INTERVAL_MS      = 24UL * 3600 * 1000; // daily clean-cell wipe
#endif

const uint32_t MAX_TRAVEL_MS  = 20000;  // safety stop if a switch is never reached
const uint32_t WIPE_TRAVEL_MS = 1500;   // short pass over the clean reference cell (tune)
const uint32_t PASS_PAUSE_MS  = 600;

// I-V tracer
const int      IV_MAX          = 250;
const uint32_t IV_WINDOW_MS    = 400;
const uint32_t IV_DISCHARGE_MS = 1500;

// ============================================================================
//  PINS (ESP32 #1)
// ============================================================================
const int PIN_SDA       = 21;
const int PIN_SCL       = 22;
const int PIN_ONEWIRE   = 4;
const int PIN_DUST_LED  = 25;   // BC547 base via 1 k
const int PIN_RELAY     = 26;   // relay K1 IN
const int PIN_Q1_CHARGE = 27;   // tracer charge MOSFET
const int PIN_Q2_DISCH  = 13;   // tracer discharge MOSFET
const int PIN_PUMP      = 16;   // pump MOSFET Q3
const int PIN_ROLL_EN   = 17;   // L298N ENA (PWM)
const int PIN_ROLL_IN1  = 18;
const int PIN_ROLL_IN2  = 19;
const int PIN_DRV_IA    = 23;   // HG7881 all IA
const int PIN_DRV_IB    = 14;   // HG7881 all IB
const int PIN_SW_PARK   = 32;   // limit switch at park end (to GND)
const int PIN_SW_FAR    = 33;   // limit switch at far end  (to GND)

// ADS1115 channels
const int ADC_CLEAN = 0;
const int ADC_TWIN  = 1;
const int ADC_DUST  = 2;

// ============================================================================
//  PWM helpers (work on ESP32 Arduino core 2.x and 3.x)
// ============================================================================
const int PWM_FREQ = 2000;
const int PWM_RES  = 8;
const int CH_ROLL = 0, CH_IA = 1, CH_IB = 2;

#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
void pwmInit(int pin, int ch) { ledcAttach(pin, PWM_FREQ, PWM_RES); }
void pwmOut(int pin, int ch, int duty) { ledcWrite(pin, duty); }
#else
void pwmInit(int pin, int ch) { ledcSetup(ch, PWM_FREQ, PWM_RES); ledcAttachPin(pin, ch); }
void pwmOut(int pin, int ch, int duty) { ledcWrite(ch, duty); }
#endif

// ============================================================================
//  OBJECTS AND STATE
// ============================================================================
INA226            ina(0x40);
Adafruit_ADS1115  ads;
OneWire           oneWire(PIN_ONEWIRE);
DallasTemperature temps(&oneWire);
WebServer         server(80);
Preferences       prefs;

bool inaOK = false, adsOK = false;
int  tempCount = 0;

// latest readings
float rV = NAN, rI = NAN, rP = NAN;     // panel
float rGc = NAN, rGt = NAN, rSR = NAN;  // sunlight clean/twin, soiling ratio
float rDust = NAN, rDustRise = NAN;     // dust sensor
float rTp = NAN, rTa = NAN;             // temperatures
float rPexp = NAN, rPR = NAN;           // expected power, performance ratio

// calibration (saved in flash)
float kClean    = 0.015f;   // W of panel output per W/m2 when clean (set by /cal)
float dustClean = 0.0f;     // dust signal when glass is clean
float cellMatch = 1.0f;     // twin/clean ratio when both are clean

// diagnosis
String verdict = "Starting";
int    lowCount = 0, highCount = 0;
bool   stepFlag = false;
float  prevPR = -1, prevG = -1;
bool   autoClean = true;

// history for the dashboard chart
const int HIST_N = 60;
float hist[HIST_N];
int   histCount = 0, histHead = 0;

// robot
#define R_IDLE    0
#define R_HOMING  1
#define R_MOVING  2
#define R_PAUSE   3
#define R_ERROR   4
#define MODE_FULL 0
#define MODE_WIPE 1
int      rs = R_IDLE;
int      cmode = MODE_FULL;
int      passIdx = 0, passTotal = 0;
uint32_t tState = 0;
uint32_t lastCleanMs = 0, lastWipeMs = 0;
int      cleanCount = 0;
String   robotMsg = "Parked";
float    prBefore = NAN;
bool     recoveryPending = false;
uint32_t doneMs = 0;
String   recoveryMsg = "-";

// I-V tracer
bool     ivBusy = false;
int      ivN = 0;
float    ivV[IV_MAX], ivI[IV_MAX];
float    ivPmax = NAN, ivVmp = NAN, ivImp = NAN, ivVoc = NAN, ivIsc = NAN;

uint32_t lastSample = 0;

// ============================================================================
//  OUTPUTS
// ============================================================================
void driveStop() { pwmOut(PIN_DRV_IA, CH_IA, 0); pwmOut(PIN_DRV_IB, CH_IB, 0); }

void driveDir(bool out, int spd) {
  bool fwd = (out == OUT_IS_FORWARD);
  if (fwd) { pwmOut(PIN_DRV_IB, CH_IB, 0); pwmOut(PIN_DRV_IA, CH_IA, spd); }
  else     { pwmOut(PIN_DRV_IA, CH_IA, 0); pwmOut(PIN_DRV_IB, CH_IB, spd); }
}

void roller(bool on) {
  digitalWrite(PIN_ROLL_IN1, on ? HIGH : LOW);
  digitalWrite(PIN_ROLL_IN2, LOW);
  pwmOut(PIN_ROLL_EN, CH_ROLL, on ? ROLLER_SPEED : 0);
}

void pump(bool on)     { digitalWrite(PIN_PUMP, on ? HIGH : LOW); }
void relaySet(bool on) { digitalWrite(PIN_RELAY, on ? RELAY_ON_LEVEL : !RELAY_ON_LEVEL); }

void allStop() { driveStop(); roller(false); pump(false); }

bool atPark() { return digitalRead(PIN_SW_PARK) == LOW; }
bool atFar()  { return digitalRead(PIN_SW_FAR)  == LOW; }

// ============================================================================
//  SENSORS
// ============================================================================
float adsVolts(int ch) {
  int16_t raw = ads.readADC_SingleEnded(ch);
  return ads.computeVolts(raw);
}

// TCRT5000: LED pulsed so sunlight cancels. Photo-transistor pulls the
// voltage DOWN when IR is reflected, so signal = Voff - Von (more dust = higher)
float readDust() {
  ads.setGain(GAIN_ONE);                 // +/-4.096 V range
  float sum = 0;
  for (int k = 0; k < 8; k++) {
    digitalWrite(PIN_DUST_LED, LOW);  delay(2);
    float vOff = adsVolts(ADC_DUST);
    digitalWrite(PIN_DUST_LED, HIGH); delay(2);
    float vOn = adsVolts(ADC_DUST);
    sum += (vOff - vOn);
  }
  digitalWrite(PIN_DUST_LED, LOW);
  return sum / 8.0f;
}

void readSensors() {
  // panel
  if (inaOK) {
    rV = ina.getBusVoltage();
    rI = ina.getCurrent();
    if (rI < 0) rI = 0;
    rP = rV * rI;
  }
  // reference cells and dust
  if (adsOK) {
    ads.setGain(GAIN_FOUR);              // +/-1.024 V range for the cells
    float vc = adsVolts(ADC_CLEAN);
    float vt = adsVolts(ADC_TWIN);
    rGc = max(0.0f, vc / CELL_V_AT_1000 * 1000.0f);
    rGt = max(0.0f, vt / CELL_V_AT_1000 * 1000.0f);
    rSR = (rGc > G_MIN) ? (rGt / rGc) / cellMatch : NAN;
    rDust = readDust();
    rDustRise = rDust - dustClean;
  }
  // temperatures
  if (tempCount > 0) {
    temps.requestTemperatures();
    float t0 = temps.getTempCByIndex(TEMP_PANEL_INDEX);
    float t1 = temps.getTempCByIndex(1 - TEMP_PANEL_INDEX);
    rTp = (t0 == DEVICE_DISCONNECTED_C) ? NAN : t0;
    rTa = (t1 == DEVICE_DISCONNECTED_C) ? NAN : t1;
  }
  // expected power and PR
  float tp = isnan(rTp) ? 25.0f : rTp;
  float tf = 1.0f + TEMP_COEFF * (tp - 25.0f);
  rPexp = (isnan(rGc)) ? NAN : kClean * rGc * tf;
  rPR   = (!isnan(rPexp) && rPexp > 0.05f && !isnan(rP)) ? rP / rPexp : NAN;
}

// ============================================================================
//  ROBOT
// ============================================================================
const char* robotStateName() {
  switch (rs) {
    case R_IDLE:   return "Parked";
    case R_HOMING: return "Homing";
    case R_MOVING: return "Cleaning";
    case R_PAUSE:  return "Cleaning";
    default:       return "Error";
  }
}

void beginPass() {
  bool out = (passIdx % 2 == 0);
  bool wet = (cmode == MODE_FULL && passIdx == 0);
  roller(true);
  pump(wet);
  driveDir(out, wet ? DRIVE_SPEED_WET : DRIVE_SPEED);
  rs = R_MOVING;
  tState = millis();
  robotMsg = String("Pass ") + (passIdx + 1) + "/" + passTotal + (out ? " out" : " back") + (wet ? " (spray)" : "");
}

void robotFail(const String& why) {
  allStop();
  rs = R_ERROR;
  robotMsg = why;
  Serial.println("ROBOT ERROR: " + why);
}

void robotFinish() {
  allStop();
  rs = R_IDLE;
  lastCleanMs = millis();
  if (cmode == MODE_FULL) {
    cleanCount++;
    recoveryPending = true;
    doneMs = millis();
    recoveryMsg = "Checking recovery...";
    robotMsg = "Clean complete";
  } else {
    lastWipeMs = millis();
    robotMsg = "Ref cell wiped";
  }
  Serial.println("ROBOT: " + robotMsg);
}

bool startClean(int mode) {
  if (ivBusy) return false;
  if (rs != R_IDLE && rs != R_ERROR) return false;
  cmode = mode;
  passIdx = 0;
  passTotal = (mode == MODE_FULL) ? 4 : 2;   // full: wet out, back, out, back
  prBefore = rPR;
  tState = millis();
  if (atPark()) {
    beginPass();
  } else {
    rs = R_HOMING;
    robotMsg = "Returning to park";
    driveDir(false, DRIVE_SPEED);
  }
  return true;
}

void robotTask() {
  if (atPark() && atFar()) {                 // both pressed = wiring fault
    if (rs == R_MOVING || rs == R_HOMING) robotFail("Both limit switches pressed");
    return;
  }
  switch (rs) {
    case R_HOMING:
      if (atPark()) { driveStop(); beginPass(); }
      else if (millis() - tState > MAX_TRAVEL_MS) robotFail("Homing timeout - check SW1");
      break;

    case R_MOVING: {
      bool out = (passIdx % 2 == 0);
      bool reached = out ? (atFar() || (cmode == MODE_WIPE && millis() - tState > WIPE_TRAVEL_MS))
                         : atPark();
      if (reached) {
        driveStop();
        pump(false);
        passIdx++;
        if (passIdx >= passTotal) robotFinish();
        else { rs = R_PAUSE; tState = millis(); }
      } else if (millis() - tState > MAX_TRAVEL_MS) {
        robotFail("Travel timeout - check switches");
      }
      break;
    }

    case R_PAUSE:
      if (millis() - tState > PASS_PAUSE_MS) beginPass();
      break;

    default: break;
  }
}

// ============================================================================
//  DIAGNOSIS
// ============================================================================
void maybeAutoClean() {
  if (!autoClean || rs != R_IDLE || ivBusy) return;
  if (lastCleanMs != 0 && millis() - lastCleanMs < CLEAN_MIN_INTERVAL_MS) return;
  if (startClean(MODE_FULL)) Serial.println("AUTO CLEAN started");
}

void diagnose() {
  if (!inaOK || !adsOK)        { verdict = "Sensor error - check I2C"; return; }
  if (isnan(rGc) || rGc < G_MIN) { verdict = "Low light / night"; lowCount = 0; stepFlag = false; return; }
  if (isnan(rPR))              { verdict = "Waiting for data"; return; }

  // sudden drop in PR while sunlight is steady -> electrical fault
  if (prevPR > 0 && prevG > 0 && (prevPR - rPR) > 0.25f && fabs(rGc - prevG) / prevG < 0.10f)
    stepFlag = true;
  prevPR = rPR; prevG = rGc;

  // panel making MORE than the reference allows -> reference cell problem
  if (rPR > PR_HIGH) highCount++; else highCount = 0;
  if (highCount >= 3) { verdict = "Ref cell check - clean ref cell"; return; }

  if (rPR >= PR_LOW) {
    lowCount = 0; stepFlag = false;
    verdict = (rGc < G_CLOUDY) ? "Cloudy - panel OK" : "Normal - panel healthy";
    return;
  }

  lowCount++;
  if (lowCount < LOW_SAMPLES) { verdict = "Output low - checking..."; return; }

  bool srDirty = (!isnan(rSR) && rSR < SR_DIRTY);
  bool dustHi  = (!isnan(rDustRise) && rDustRise > DUST_RISE_V);

  if (stepFlag && !srDirty && !dustHi) { verdict = "Electrical fault - call installer"; return; }
  if (srDirty && dustHi) { verdict = "Dust (confirmed) - cleaning"; maybeAutoClean(); return; }
  if (srDirty || dustHi) { verdict = "Dust (likely) - cleaning";    maybeAutoClean(); return; }
  verdict = "Shade/obstruction - check panel";
}

// ============================================================================
//  I-V SWEEP
// ============================================================================
void inaNormalMode() {
  ina.setAverage(3);                      // 64 samples
  ina.setBusVoltageConversionTime(4);     // 1.1 ms
  ina.setShuntVoltageConversionTime(4);
}

bool runIV() {
  if (!inaOK || ivBusy || rs != R_IDLE) return false;
  ivBusy = true;
  digitalWrite(PIN_Q2_DISCH, LOW);
  digitalWrite(PIN_Q1_CHARGE, LOW);

  ina.setAverage(0);                      // fastest: 1 sample, 140 us
  ina.setBusVoltageConversionTime(0);
  ina.setShuntVoltageConversionTime(0);

  relaySet(true);  delay(30);             // panel -> capacitor branch
  digitalWrite(PIN_Q1_CHARGE, HIGH);      // start charging
  uint32_t t0 = millis();
  ivN = 0;
  while (ivN < IV_MAX && millis() - t0 < IV_WINDOW_MS) {
    delayMicroseconds(400);
    ivV[ivN] = ina.getBusVoltage();
    ivI[ivN] = max(0.0f, ina.getCurrent());
    ivN++;
  }
  relaySet(false); delay(20);             // panel back to the load
  digitalWrite(PIN_Q2_DISCH, HIGH);       // empty the capacitors
  delay(IV_DISCHARGE_MS);
  digitalWrite(PIN_Q2_DISCH, LOW);
  digitalWrite(PIN_Q1_CHARGE, LOW);
  inaNormalMode();

  ivPmax = 0; ivVoc = 0; ivIsc = 0;
  for (int k = 0; k < ivN; k++) {
    float p = ivV[k] * ivI[k];
    if (p > ivPmax) { ivPmax = p; ivVmp = ivV[k]; ivImp = ivI[k]; }
    if (ivV[k] > ivVoc) ivVoc = ivV[k];
    if (k < 5 && ivI[k] > ivIsc) ivIsc = ivI[k];
  }
  ivBusy = false;
  Serial.printf("IV: %d pts  Isc=%.3f A  Voc=%.2f V  Pmax=%.2f W at %.2f V\n", ivN, ivIsc, ivVoc, ivPmax, ivVmp);
  return true;
}

// ============================================================================
//  WEB
// ============================================================================
String jnum(float x, int d) { return (isnan(x) || isinf(x)) ? String("null") : String(x, d); }
String cnum(float x, int d) { return (isnan(x) || isinf(x)) ? String("x")    : String(x, d); }

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Nexify Solar</title><style>
body{font-family:Arial,sans-serif;margin:0;background:#0F2438;color:#EAF1F5}
h1{font-size:18px;margin:0;padding:12px;background:#0B7F82}
.v{margin:10px;padding:14px;border-radius:10px;font-size:20px;font-weight:bold;text-align:center;background:#445}
.g{display:grid;grid-template-columns:1fr 1fr;gap:8px;margin:10px}
.c{background:#16324A;border-radius:8px;padding:10px}.c b{display:block;font-size:21px;margin-top:3px}.c span{font-size:12px;color:#A9C2D0}
button{margin:4px;padding:12px 14px;border:0;border-radius:8px;font-size:15px;background:#F2B544;color:#1B2B3A}
.r{margin:10px}canvas{width:100%;background:#fff;border-radius:8px}.s{color:#A9C2D0;font-size:13px;margin:6px 10px}
</style></head><body>
<h1>Team Nexify &middot; Solar Panel Health</h1>
<div id="verdict" class="v">Loading...</div>
<div class="g">
<div class="c"><span>Power</span><b id="p">-</b></div>
<div class="c"><span>Performance ratio</span><b id="pr">-</b></div>
<div class="c"><span>Sunlight (clean cell)</span><b id="gc">-</b></div>
<div class="c"><span>Soiling ratio (twin/clean)</span><b id="sr">-</b></div>
<div class="c"><span>Voltage / Current</span><b id="vi">-</b></div>
<div class="c"><span>Dust sensor rise</span><b id="du">-</b></div>
<div class="c"><span>Panel / Air temp</span><b id="t">-</b></div>
<div class="c"><span>Robot</span><b id="rb">-</b></div>
</div>
<div class="s" id="rec"></div><div class="s" id="msg"></div>
<div class="r">
<button onclick="cmd('clean')">Clean now</button>
<button onclick="cmd('wipe')">Wipe ref cell</button>
<button onclick="cmd('stop')" style="background:#E24B4A;color:#fff">STOP</button>
<button id="ab" onclick="tog()">Auto clean</button>
<button onclick="iv()">Run I-V sweep</button>
<button onclick="if(confirm('Panel and cells clean, sunny?'))cmd('cal')">Calibrate (clean)</button>
</div>
<div class="r"><div class="s">Power history (W)</div><canvas id="h" width="600" height="180"></canvas></div>
<div class="r"><div class="s">I-V curve</div><canvas id="ivc" width="600" height="220"></canvas><div class="s" id="ivs"></div></div>
<script>
let auto=true;const $=id=>document.getElementById(id);
function f(x,d,u){return(x===null||x===undefined)?'-':x.toFixed(d)+(u||'')}
function cmd(c){fetch('/'+c).then(r=>r.text()).then(t=>$('msg').textContent=t)}
function tog(){fetch('/auto?on='+(auto?0:1)).then(r=>r.text()).then(t=>$('msg').textContent=t)}
function col(v){if(/Normal|Cloudy/.test(v))return'#1D9E75';if(/Dust|low/.test(v))return'#D9881C';if(/fault|error|Ref/.test(v))return'#C0392B';if(/Shade/.test(v))return'#A86A14';return'#445'}
function plot(cv,xs,ys,xl,yl,c){const g=cv.getContext('2d'),W=cv.width,H=cv.height,m=34;g.clearRect(0,0,W,H);
 if(!ys.length)return;let x0=Math.min(...xs),x1=Math.max(...xs),y0=0,y1=Math.max(...ys)*1.1||1;if(x1==x0)x1=x0+1;
 g.strokeStyle='#999';g.beginPath();g.moveTo(m,4);g.lineTo(m,H-m);g.lineTo(W-4,H-m);g.stroke();
 g.fillStyle='#333';g.font='12px Arial';g.fillText(y1.toFixed(2),2,14);g.fillText(xl,W-60,H-8);g.fillText(yl,m+4,14);
 g.strokeStyle=c;g.lineWidth=2;g.beginPath();for(let k=0;k<xs.length;k++){const X=m+(xs[k]-x0)/(x1-x0)*(W-m-8),Y=(H-m)-(ys[k]-y0)/(y1-y0)*(H-m-8);k?g.lineTo(X,Y):g.moveTo(X,Y)}g.stroke()}
function upd(){fetch('/data').then(r=>r.json()).then(d=>{
 $('verdict').textContent=d.verdict;$('verdict').style.background=col(d.verdict);
 $('p').textContent=f(d.p,2,' W');$('pr').textContent=d.pr===null?'-':(d.pr*100).toFixed(0)+' %';
 $('gc').textContent=f(d.gc,0,' W/m²');$('sr').textContent=f(d.sr,3);
 $('vi').textContent=f(d.v,2,' V')+' / '+f(d.i,3,' A');$('du').textContent=f(d.dust_rise,3,' V');
 $('t').textContent=f(d.tp,1,'°')+' / '+f(d.ta,1,'°');$('rb').textContent=d.robot;
 $('rec').textContent='Robot: '+d.robot_msg+'  ·  Last clean recovery: '+d.recovery+'  ·  Cleans: '+d.cleans;
 auto=d.auto;$('ab').textContent='Auto clean: '+(auto?'ON':'OFF');
 plot($('h'),d.hist.map((_,k)=>k),d.hist,'samples','W','#0B7F82')}).catch(e=>$('verdict').textContent='Dock not reachable')}
function iv(){$('ivs').textContent='Sweeping...';fetch('/iv').then(r=>r.json()).then(d=>{if(!d.n){$('ivs').textContent='Sweep not possible now';return}
 plot($('ivc'),d.v,d.i,'volts','amps','#C0392B');
 $('ivs').textContent='Isc '+d.isc.toFixed(3)+' A · Voc '+d.voc.toFixed(2)+' V · Pmax '+d.pmax.toFixed(2)+' W at '+d.vmp.toFixed(2)+' V ('+d.n+' points)'})}
upd();setInterval(upd,2000);
</script></body></html>
)rawliteral";

void handleRoot() { server.send(200, "text/html", INDEX_HTML); }

void handleData() {
  String s = "{";
  s += "\"v\":" + jnum(rV, 2) + ",\"i\":" + jnum(rI, 3) + ",\"p\":" + jnum(rP, 2);
  s += ",\"gc\":" + jnum(rGc, 0) + ",\"gt\":" + jnum(rGt, 0) + ",\"sr\":" + jnum(rSR, 3);
  s += ",\"dust\":" + jnum(rDust, 3) + ",\"dust_rise\":" + jnum(rDustRise, 3);
  s += ",\"tp\":" + jnum(rTp, 1) + ",\"ta\":" + jnum(rTa, 1);
  s += ",\"pexp\":" + jnum(rPexp, 2) + ",\"pr\":" + jnum(rPR, 3);
  s += ",\"verdict\":\"" + verdict + "\"";
  s += ",\"robot\":\"" + String(robotStateName()) + "\",\"robot_msg\":\"" + robotMsg + "\"";
  s += ",\"recovery\":\"" + recoveryMsg + "\",\"cleans\":" + String(cleanCount);
  s += ",\"auto\":" + String(autoClean ? "true" : "false");
  s += ",\"ina\":" + String(inaOK ? "true" : "false") + ",\"ads\":" + String(adsOK ? "true" : "false");
  s += ",\"probes\":" + String(tempCount) + ",\"uptime\":" + String(millis() / 1000);
  s += ",\"hist\":[";
  for (int k = 0; k < histCount; k++) {
    int idx = (histHead - histCount + k + HIST_N) % HIST_N;
    if (k) s += ",";
    s += jnum(hist[idx], 2);
  }
  s += "]}";
  server.send(200, "application/json", s);
}

// for the control box: P,V,I,PR,Gc,SR,DustRise,Tp,Ta,Robot,Verdict,Recovery
void handleCsv() {
  String s = cnum(rP, 2) + "," + cnum(rV, 2) + "," + cnum(rI, 3) + "," + cnum(rPR, 3) + "," +
             cnum(rGc, 0) + "," + cnum(rSR, 3) + "," + cnum(rDustRise, 3) + "," +
             cnum(rTp, 1) + "," + cnum(rTa, 1) + "," + String(robotStateName()) + "," +
             verdict + "," + recoveryMsg;
  server.send(200, "text/plain", s);
}

void handleClean() { server.send(200, "text/plain", startClean(MODE_FULL) ? "Cleaning started" : "Busy - cannot start"); }
void handleWipe()  { server.send(200, "text/plain", startClean(MODE_WIPE) ? "Wiping reference cell" : "Busy - cannot start"); }
void handleStop()  { allStop(); rs = R_IDLE; robotMsg = "Stopped by user"; server.send(200, "text/plain", "Stopped"); }

void handleAuto() {
  if (server.hasArg("on")) {
    autoClean = server.arg("on") == "1";
    prefs.putBool("auto", autoClean);
  }
  server.send(200, "text/plain", String("Auto clean ") + (autoClean ? "ON" : "OFF"));
}

void handleCal() {
  if (isnan(rGc) || rGc < 300 || isnan(rP) || rP < 0.2f) {
    server.send(200, "text/plain", "Not calibrated: need sun (>300 W/m2) and panel output");
    return;
  }
  float tp = isnan(rTp) ? 25.0f : rTp;
  float tf = 1.0f + TEMP_COEFF * (tp - 25.0f);
  kClean    = rP / (rGc * tf);
  dustClean = rDust;
  cellMatch = (rGc > 0) ? (rGt / rGc) : 1.0f;
  prefs.putFloat("k", kClean);
  prefs.putFloat("dc", dustClean);
  prefs.putFloat("cm", cellMatch);
  lowCount = 0; stepFlag = false;
  String m = "Calibrated: k=" + String(kClean, 5) + " dustClean=" + String(dustClean, 3) + " cellMatch=" + String(cellMatch, 3);
  Serial.println(m);
  server.send(200, "text/plain", m);
}

String ivJson() {
  String s = "{\"n\":" + String(ivN);
  if (ivN > 0) {
    s += ",\"isc\":" + jnum(ivIsc, 3) + ",\"voc\":" + jnum(ivVoc, 2) + ",\"pmax\":" + jnum(ivPmax, 2) +
         ",\"vmp\":" + jnum(ivVmp, 2) + ",\"imp\":" + jnum(ivImp, 3) + ",\"v\":[";
    for (int k = 0; k < ivN; k++) { if (k) s += ","; s += String(ivV[k], 2); }
    s += "],\"i\":[";
    for (int k = 0; k < ivN; k++) { if (k) s += ","; s += String(ivI[k], 3); }
    s += "]";
  }
  return s + "}";
}

void handleIV() {
  if (!runIV()) { server.send(200, "application/json", "{\"n\":0}"); return; }
  server.send(200, "application/json", ivJson());
}
void handleIVData() { server.send(200, "application/json", ivJson()); }

// ============================================================================
//  SETUP / LOOP
// ============================================================================
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== Team Nexify - Dock controller ===");

  // outputs safe first
  pinMode(PIN_Q1_CHARGE, OUTPUT); digitalWrite(PIN_Q1_CHARGE, LOW);
  pinMode(PIN_Q2_DISCH,  OUTPUT); digitalWrite(PIN_Q2_DISCH,  LOW);
  pinMode(PIN_PUMP,      OUTPUT); digitalWrite(PIN_PUMP,      LOW);
  pinMode(PIN_DUST_LED,  OUTPUT); digitalWrite(PIN_DUST_LED,  LOW);
  pinMode(PIN_ROLL_IN1,  OUTPUT); digitalWrite(PIN_ROLL_IN1,  LOW);
  pinMode(PIN_ROLL_IN2,  OUTPUT); digitalWrite(PIN_ROLL_IN2,  LOW);
  pinMode(PIN_RELAY,     OUTPUT); relaySet(false);
  pwmInit(PIN_ROLL_EN, CH_ROLL);
  pwmInit(PIN_DRV_IA,  CH_IA);
  pwmInit(PIN_DRV_IB,  CH_IB);
  allStop();
  pinMode(PIN_SW_PARK, INPUT_PULLUP);
  pinMode(PIN_SW_FAR,  INPUT_PULLUP);

  // I2C sensors
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(400000);
  inaOK = ina.begin();
  if (inaOK) {
    int err = ina.setMaxCurrentShunt(INA_MAX_A, SHUNT_OHM);
    Serial.printf("INA226 OK (setMaxCurrentShunt code %d)\n", err);
    inaNormalMode();
  } else Serial.println("INA226 NOT FOUND at 0x40");

  adsOK = ads.begin(0x48);
  if (adsOK) { ads.setDataRate(RATE_ADS1115_860SPS); Serial.println("ADS1115 OK"); }
  else Serial.println("ADS1115 NOT FOUND at 0x48");

  temps.begin();
  temps.setResolution(10);
  tempCount = temps.getDeviceCount();
  Serial.printf("DS18B20 probes found: %d\n", tempCount);

  // saved calibration
  prefs.begin("nexify", false);
  kClean    = prefs.getFloat("k", 0.015f);
  dustClean = prefs.getFloat("dc", 0.0f);
  cellMatch = prefs.getFloat("cm", 1.0f);
  autoClean = prefs.getBool("auto", true);
  Serial.printf("Calibration: k=%.5f dustClean=%.3f cellMatch=%.3f auto=%d\n", kClean, dustClean, cellMatch, autoClean);

  // Wi-Fi access point
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  WiFi.setSleep(false);
  Serial.print("Wi-Fi: "); Serial.print(AP_SSID); Serial.print("  open http://"); Serial.println(WiFi.softAPIP());

  server.on("/",       handleRoot);
  server.on("/data",   handleData);
  server.on("/csv",    handleCsv);
  server.on("/clean",  handleClean);
  server.on("/wipe",   handleWipe);
  server.on("/stop",   handleStop);
  server.on("/auto",   handleAuto);
  server.on("/cal",    handleCal);
  server.on("/iv",     handleIV);
  server.on("/ivdata", handleIVData);
  server.begin();

  Serial.println("LOG,ms,V,I,P,Gclean,Gtwin,SR,DustRise,Tpanel,Tair,Pexp,PR,Robot,Verdict");
}

void loop() {
  server.handleClient();
  robotTask();

  bool robotBusy = (rs == R_HOMING || rs == R_MOVING || rs == R_PAUSE);

  // sample only when the robot is not moving (keeps limit-switch response fast)
  if (!robotBusy && !ivBusy && millis() - lastSample >= SAMPLE_MS) {
    lastSample = millis();
    readSensors();
    diagnose();

    hist[histHead] = isnan(rP) ? 0 : rP;
    histHead = (histHead + 1) % HIST_N;
    if (histCount < HIST_N) histCount++;

    if (recoveryPending && millis() - doneMs > RECOVERY_WAIT_MS && !isnan(rPR)) {
      recoveryPending = false;
      if (!isnan(prBefore))
        recoveryMsg = "PR " + String(prBefore * 100, 0) + "% -> " + String(rPR * 100, 0) + "% (" +
                      (rPR >= prBefore ? "+" : "") + String((rPR - prBefore) * 100, 0) + " pts)";
      else
        recoveryMsg = "PR now " + String(rPR * 100, 0) + "%";
      Serial.println("RECOVERY: " + recoveryMsg);
    }

    Serial.printf("LOG,%lu,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s\n",
      (unsigned long)millis(),
      cnum(rV,2).c_str(), cnum(rI,3).c_str(), cnum(rP,2).c_str(),
      cnum(rGc,0).c_str(), cnum(rGt,0).c_str(), cnum(rSR,3).c_str(), cnum(rDustRise,3).c_str(),
      cnum(rTp,1).c_str(), cnum(rTa,1).c_str(), cnum(rPexp,2).c_str(), cnum(rPR,3).c_str(),
      robotStateName(), verdict.c_str());
  }

  // daily wipe of the clean reference cell (real mode only)
  if (WIPE_INTERVAL_MS > 0 && rs == R_IDLE && !ivBusy &&
      millis() - lastWipeMs > WIPE_INTERVAL_MS && !isnan(rGc) && rGc > G_MIN) {
    startClean(MODE_WIPE);
  }
}
