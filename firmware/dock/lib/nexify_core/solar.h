// solar.h — where the sun is, and how much sunlight a clear sky would put on
// the panel. This is the offline half of reference layer 4 (sky data): it
// works with no internet. Pure C++.
#pragma once
#include <stdint.h>

struct SunPosition {
  float elevationDeg;   // above the horizon
  float azimuthDeg;     // compass bearing, 0 = north, 90 = east
};

SunPosition sunPosition(uint32_t unixTime, float latDeg, float lonDeg);

// Clear-sky irradiance on a tilted plane, W/m². panelAzimuthDeg uses compass
// bearings (180 = facing south). A simple model (Meinel beam + isotropic
// diffuse): good to ~10% on clear days, which is all a cross-check needs.
float clearSkyPoa(uint32_t unixTime, float latDeg, float lonDeg,
                  float tiltDeg, float panelAzimuthDeg);
