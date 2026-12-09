// iv_tracer.h — the capacitor I–V sweep (wiring sheet §2).
//
//   0. Pre-empty C1: Q1 + Q2 on for a moment (panel still on the load).
//   1. Relay ON (panel → C1+), Q1 still OFF: the panel is open, read Voc.
//   2. Q1 ON → C1 charges from 0 V to Voc in ≈130 ms; log V and I fast.
//   3. Relay OFF (panel back to the load).
//   4. Q2 ON ≈1.2 s with Q1 still ON → C1 empties through R3.
//   5. Q1, Q2 OFF.
// Whatever happens, the sweep always ends at steps 3–5.
#pragma once
#include <Arduino.h>
#include "iv_analysis.h"
#include "config.h"

struct IvSweep {
  bool ok = false;
  const char *error = "";
  uint32_t epoch = 0;
  uint16_t n = 0;                       // raw points captured
  uint16_t durationMs = 0;              // charge time
  float vocOpen = 0;                    // Voc read with the panel open (step 1)
  float g = 0, tCell = 0;               // conditions during the sweep
  IvSummary summary;
  float expectedPmax = 0;
  uint16_t nOut = 0;                    // downsampled points for upload
  float vOut[TRACER_UPLOAD_POINTS];
  float iOut[TRACER_UPLOAD_POINTS];
};

// Blocking, ~2 s. Do not call while the robot is moving.
bool runIvSweep(IvSweep &out, float g, float tCell, float expectedPmax);
bool tracerBusy();
