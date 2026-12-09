// iv_analysis.h — reads the shape of an I–V sweep.
//
// What the shape tells us:
//  * Pmax against the model's expected Pmax → how much output is lost.
//  * Two or more humps in the P–V curve → part of the panel is shaded and a
//    bypass diode has switched in (a "step" in the I–V curve).
//  * A flatter slope near Voc → more series resistance: a corroded or loose
//    connector, a cracked ribbon. Dust lowers the current evenly and does
//    neither of these things.
// Pure C++.
#pragma once
#include <stdint.h>

struct IvSummary {
  bool  valid = false;
  int   points = 0;
  float isc = 0, voc = 0;
  float pmax = 0, vmp = 0, imp = 0;
  float fillFactor = 0;
  float rsOhm = 0;     // series resistance estimate from the slope near Voc
  int   humps = 0;     // local maxima in P–V with real prominence
};

// v[] and i[] as sampled during the capacitor charge (v rising). n points.
// work[] must hold n floats (scratch, used for smoothing).
IvSummary analyseIv(const float *v, const float *i, int n, float *work);

// Pick up to outN points evenly spaced in voltage, for upload and display.
int downsampleIv(const float *v, const float *i, int n,
                 float *outV, float *outI, int outN);
