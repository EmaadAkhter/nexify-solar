#include "solar.h"
#include <math.h>

static const float DEG = 0.017453292519943f;

SunPosition sunPosition(uint32_t t, float lat, float lon) {
  // NOAA low-precision algorithm (~0.5° accuracy, enough here).
  double jd = t / 86400.0 + 2440587.5;
  double n = jd - 2451545.0;
  double L = fmod(280.460 + 0.9856474 * n, 360.0);
  double g = fmod(357.528 + 0.9856003 * n, 360.0) * DEG;
  double lambda = (L + 1.915 * sin(g) + 0.020 * sin(2 * g)) * DEG;
  double eps = (23.439 - 0.0000004 * n) * DEG;
  double ra = atan2(cos(eps) * sin(lambda), cos(lambda));
  double dec = asin(sin(eps) * sin(lambda));
  double gmst = fmod(18.697374558 + 24.06570982441908 * n, 24.0);
  double lst = gmst * 15.0 * DEG + lon * DEG;
  double ha = lst - ra;
  double phi = lat * DEG;
  double sinEl = sin(phi) * sin(dec) + cos(phi) * cos(dec) * cos(ha);
  double el = asin(sinEl);
  double az = atan2(-sin(ha), tan(dec) * cos(phi) - sin(phi) * cos(ha));
  SunPosition sp;
  sp.elevationDeg = (float)(el / DEG);
  float azd = (float)(az / DEG);
  sp.azimuthDeg = azd < 0 ? azd + 360.0f : azd;
  return sp;
}

float clearSkyPoa(uint32_t t, float lat, float lon, float tilt, float panelAz) {
  SunPosition sp = sunPosition(t, lat, lon);
  if (sp.elevationDeg <= 0.5f) return 0;
  float zen = (90.0f - sp.elevationDeg) * DEG;
  float am = 1.0f / (cosf(zen) + 0.50572f * powf(96.07995f - zen / DEG, -1.6364f));
  float dni = 1353.0f * powf(0.7f, powf(am, 0.678f));
  float dhi = 0.1f * dni * cosf(zen);  // diffuse on horizontal
  float ghi = dni * cosf(zen) + dhi;
  float b = tilt * DEG;
  float cosAoi = cosf(zen) * cosf(b) +
                 sinf(zen) * sinf(b) * cosf((sp.azimuthDeg - panelAz) * DEG);
  float beam = cosAoi > 0 ? dni * cosAoi : 0;
  float diffuse = dhi * (1.0f + cosf(b)) * 0.5f;
  float ground = ghi * 0.2f * (1.0f - cosf(b)) * 0.5f;
  return beam + diffuse + ground;
}
