// Small geodesy helpers (distances in nautical miles).
#pragma once
#include <math.h>

static constexpr float EARTH_RADIUS_NM = 3440.065f;
static constexpr float DEG2RAD = 0.01745329252f;
static constexpr float RAD2DEG = 57.2957795131f;

inline void distBearing(float lat0, float lon0, float lat, float lon, float& distNm, float& bearingDeg) {
  float p1 = lat0 * DEG2RAD, p2 = lat * DEG2RAD;
  float dp = (lat - lat0) * DEG2RAD, dl = (lon - lon0) * DEG2RAD;
  float a = sinf(dp / 2) * sinf(dp / 2) + cosf(p1) * cosf(p2) * sinf(dl / 2) * sinf(dl / 2);
  distNm = 2 * EARTH_RADIUS_NM * atan2f(sqrtf(a), sqrtf(1 - a));
  float y = sinf(dl) * cosf(p2);
  float x = cosf(p1) * sinf(p2) - sinf(p1) * cosf(p2) * cosf(dl);
  bearingDeg = fmodf(atan2f(y, x) * RAD2DEG + 360.0f, 360.0f);
}

// Flat-earth offset of (lat,lon) from (lat0,lon0); fine for radar ranges.
inline void offsetNm(float lat0, float lon0, float lat, float lon, float& eastNm, float& northNm) {
  float dl = lon - lon0;
  if (dl > 180) dl -= 360;
  if (dl < -180) dl += 360;
  northNm = (lat - lat0) * 60.0f;
  eastNm = dl * 60.0f * cosf(lat0 * DEG2RAD);
}

inline const char* compass8(float deg) {
  static const char* const P[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  int i = (int)floorf(fmodf(deg + 22.5f + 360.0f, 360.0f) / 45.0f) & 7;
  return P[i];
}
