// Persistent settings (stored as JSON in NVS).
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

enum DistUnit : uint8_t { DU_NM = 0, DU_KM, DU_MI };
enum AltUnit  : uint8_t { AU_FT = 0, AU_M };
enum SpdUnit  : uint8_t { SU_KT = 0, SU_KMH, SU_MPH };

#define RANGE_COUNT 7

struct Settings {
  // Location
  float lat, lon;
  char locName[33];
  // Data source
  uint8_t provider;
  char customUrl[192];
  char apiHeader[33];       // optional HTTP header carrying the API key
  char apiKey[129];
  char osClientId[65];      // OpenSky OAuth2 client credentials (optional)
  char osClientSecret[129];
  uint16_t refreshSec;
  uint16_t sweepSec;         // seconds per radar sweep turn, 0 = one turn per data refresh
  bool onlineLookup;        // adsbdb.com route/airline/model lookups
  // Units
  uint8_t distUnit, altUnit, spdUnit;
  uint8_t tempUnit;         // 0 = C, 1 = F
  uint8_t weatherSrc;       // WeatherSrc; shown if a corner is set to CI_WEATHER
  // Views
  uint8_t rangeIdx;         // radar range preset
  float overheadRadius;     // in distUnit
  int32_t overheadMaxAltFt; // 0 = any altitude
  uint8_t viewMask;         // bit per ViewId
  uint8_t startView;
  uint16_t cycleSec;        // auto-cycle views, 0 = off
  bool autoOverhead;        // jump to Overhead view when something is overhead
  uint16_t overheadHoldSec; // how long that jump lasts, 0 = until the plane leaves
  uint16_t detailGoneSec;   // Details with its aircraft gone: back to the start-up view after this, 0 = stay
  // Filters
  int32_t minAltFt, maxAltFt;  // maxAlt 0 = none
  bool hideGround;
  // Radar look
  bool sweep, labels, altLabels, trails, vectors;
  uint8_t corner[4];        // CornerItem for each radar corner: top left, top right, bottom left, bottom right
  uint16_t radarShow;       // RS_* bits: optional radar screen elements
  uint16_t ohShow;          // OS_* bits: optional Overhead screen elements
  uint16_t dtShow;          // OS_* card bits + DT_* bits: Details page elements
  bool trendIcons;          // climb / descend / level icons next to the altitude (panel, Overhead, Details)
  // Display / hardware
  uint8_t brightness;
  uint8_t colorStrength;    // 0-100: paler to richer, 50 = standard for the display chip
  uint8_t warmth;           // 0-100: cooler to warmer, 50 = standard for the display chip
  uint8_t theme;            // colour theme (0 green, 1 amber, 2 blue, 3 high contrast, 4 night red, 5 midnight, 6 vintage CRT, 7 aurora, 8 sunset, 9 ocean, 10 synthwave, 11 spectrum, 12 neon, 13 ember, 14 graphite, 15 teal, 16 crimson, 17 sand)
  bool nightTheme;          // use the night red theme during night hours
  bool nightDim;            // dim the backlight during night hours
  uint8_t nightFrom, nightTo, nightBrightness;
  bool flip, invert;
  // Sound (speaker on the CYD's SPEAK connector)
  bool chime;               // play a chime when a plane comes overhead
  uint8_t chimeVolume;      // 1..100
  bool quietHours;
  uint8_t quietFrom, quietTo;
  bool ledAlert;
  int16_t calX0, calX1, calY0, calY1;  // raw touch values at screen edges
  // System
  char hostname[33];
  char tz[64];              // POSIX TZ rule used by the device
  char tzName[48];          // IANA name it was generated from (for display)
  char webPass[33];         // optional password for the settings page
};

// What a radar corner shows (Settings::corner). Stored: only add at the end.
enum CornerItem : uint8_t {
  CI_NONE = 0, CI_CLOCK, CI_WEATHER, CI_SUN, CI_CLOSEST, CI_SEEN, CI_ALT_KEY, CI_LOC_NAME, CI_DATA_AGE, CI_COUNT
};
enum : uint8_t { CORNER_TL = 0, CORNER_TR, CORNER_BL, CORNER_BR };

// Radar screen elements (Settings::radarShow). Clock, data age, location name and
// weather are only read when migrating to Settings::corner (rsVer 4).
enum : uint16_t {
  RS_RING_LABELS = 1 << 0, RS_COMPASS = 1 << 1, RS_CLOCK = 1 << 2, RS_DATA_AGE = 1 << 3,
  RS_LOC_NAME = 1 << 4, RS_COUNT = 1 << 5, RS_P_TYPE = 1 << 6, RS_P_AIRLINE = 1 << 7,
  RS_P_ALT = 1 << 8, RS_P_SPEED = 1 << 9, RS_P_DIST = 1 << 10, RS_P_ROUTE = 1 << 11,
  RS_P_REG = 1 << 12,  // registration on its own row (bit 6 is now the type only)
  RS_WEATHER = 1 << 13, RS_WX_WIND = 1 << 14,
  RS_ALL = 0x7FFF,
};
// Overhead screen elements (Settings::ohShow)
enum : uint16_t {
  OS_AIRLINE = 1 << 0, OS_ROUTE = 1 << 1, OS_MODEL = 1 << 2, OS_REG_TYPE = 1 << 3,
  OS_T_ALT = 1 << 4, OS_T_SPEED = 1 << 5, OS_T_HEADING = 1 << 6, OS_T_DIST = 1 << 7,
  OS_NEXT_CLOSEST = 1 << 8,
  OS_ALL = 0x01FF,
  // Details page only (Settings::dtShow; bits 0-7 are the OS_* card parts)
  DT_ICAO = 1 << 9, DT_SQUAWK = 1 << 10, DT_CAT = 1 << 11, DT_OWNER = 1 << 12, DT_POS = 1 << 13,
  DT_ALL = 0x3EFF,
};

enum : uint32_t {
  CHG_FETCH   = 1,   // location / source changed -> refetch
  CHG_DISPLAY = 2,   // brightness / rotation / invert
  CHG_TZ      = 4,
  CHG_REBOOT  = 8,   // hostname
  CHG_VIEW    = 16,
};

extern Settings gCfg;

void settingsDefaults(Settings& s);
void settingsLoad();
bool settingsSave();
void settingsMarkDirty();        // save a few seconds later (e.g. after zooming)
void settingsLoop();
// secrets=true for NVS storage, false for the web API (secrets replaced by *Set flags)
void settingsToJson(const Settings& s, JsonObject o, bool secrets);
uint32_t settingsFromJson(Settings& s, JsonObjectConst o);
bool cornerShows(const Settings& s, uint8_t item);  // is this CornerItem in any corner?

float rangePreset(uint8_t unit, uint8_t idx);   // in display units
float toNm(float v, uint8_t unit);
float fromNm(float nm, uint8_t unit);
float radarRangeNm(const Settings& s);
float overheadRadiusNm(const Settings& s);
float fetchRadiusNm(const Settings& s);
const char* distUnitStr(uint8_t u);
const char* altUnitStr(uint8_t u);
const char* spdUnitStr(uint8_t u);
const char* providerName(uint8_t p);
const char* viewName(uint8_t v);
// True if the local time is inside [from, to) (wraps past midnight). False if the clock isn't set.
bool nowInHours(uint8_t from, uint8_t to);
