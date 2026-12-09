#include "iv_tracer.h"
#include <time.h>
#include "outputs.h"
#include "sensors.h"
#include "compat.h"

static float vBuf[TRACER_MAX_POINTS];
static float iBuf[TRACER_MAX_POINTS];
static float work[TRACER_MAX_POINTS];
static volatile bool busy = false;

bool tracerBusy() { return busy; }

static void finish() {
  // Steps 3–5, always.
  relayToCapacitor(false);           // panel back to the load first
  delay(TRACER_RELAY_SETTLE_MS);
  tracerCharge(true);                // Q1 on so Q2 + R3 can empty C1
  tracerDischarge(true);
  uint32_t t0 = millis();
  while (millis() - t0 < TRACER_DISCHARGE_MS) { delay(50); watchdogFeed(); }
  tracerDischarge(false);
  tracerCharge(false);
  sensors.ina().setNormalMode();
  busy = false;
}

bool runIvSweep(IvSweep &out, float g, float tCell, float expectedPmax) {
  out = IvSweep();
  out.g = g; out.tCell = tCell; out.expectedPmax = expectedPmax;
  time_t now = time(nullptr);
  out.epoch = now > 1700000000 ? (uint32_t)now : 0;
  if (busy) { out.error = "busy"; return false; }
  if (pumpIsOn() || driveGet() != 0) { out.error = "robot is moving"; return false; }
  busy = true;

  // 0. Make sure C1 starts empty (panel still on the load).
  tracerCharge(true);
  tracerDischarge(true);
  delay(TRACER_DISCHARGE_MS / 2);
  watchdogFeed();
  tracerDischarge(false);
  tracerCharge(false);
  delay(5);

  // 1. Panel → C1+, but Q1 off: no current flows, read open-circuit voltage.
  sensors.ina().setFastMode();
  relayToCapacitor(true);
  delay(TRACER_RELAY_SETTLE_MS + 20);
  float v, i;
  if (!sensors.readPanelFast(v, i)) { out.error = "INA226 read failed"; finish(); return false; }
  out.vocOpen = v;
  if (v < 2.0f) { out.error = "no panel voltage (night or open circuit)"; finish(); return false; }

  // 2. Charge C1 and log as fast as the INA226 allows.
  uint16_t n = 0;
  uint32_t t0 = millis();
  tracerCharge(true);
  delayMicroseconds(200);
  float lastV = -1; uint32_t stableSince = 0;
  while (n < TRACER_MAX_POINTS) {
    if (!sensors.readPanelFast(v, i)) break;
    vBuf[n] = v; iBuf[n] = i < 0 ? 0 : i; n++;
    uint32_t el = millis() - t0;
    // Stop once the voltage has stopped rising (C1 at Voc) or on timeout.
    if (fabsf(v - lastV) < 0.02f) { if (!stableSince) stableSince = el; }
    else stableSince = 0;
    lastV = v;
    if (stableSince && el - stableSince > 25 && v > 0.9f * out.vocOpen) break;
    if (el > TRACER_CHARGE_MAX_MS) break;
  }
  out.durationMs = millis() - t0;
  out.n = n;

  // 3–5. Back to the load and empty C1.
  finish();

  if (n < 30) { out.error = "too few points"; return false; }
  // The INA226 in continuous mode can return the same conversion twice; drop exact repeats.
  uint16_t m = 1;
  for (uint16_t k = 1; k < n; k++)
    if (vBuf[k] != vBuf[m - 1] || iBuf[k] != iBuf[m - 1]) { vBuf[m] = vBuf[k]; iBuf[m] = iBuf[k]; m++; }
  out.n = m;
  out.summary = analyseIv(vBuf, iBuf, m, work);
  out.nOut = downsampleIv(vBuf, iBuf, m, out.vOut, out.iOut, TRACER_UPLOAD_POINTS);
  out.ok = out.summary.valid;
  if (!out.ok) out.error = "curve could not be read";
  return out.ok;
}
