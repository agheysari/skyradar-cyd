// Shared types and state for SkyRadar.
#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#define FW_NAME     "SkyRadar"
#define FW_VERSION  "1.4.0"

#define MAX_AIRCRAFT  100   // nearest N aircraft kept per update
#define TRAIL_LEN     6     // positions remembered per aircraft
#define ENRICH_CACHE  16    // adsbdb.com lookups cached
#define ENRICH_WANT   4     // aircraft the UI wants details for at once

// CYD hardware pins
#define PIN_LED_R     4     // RGB LED, active LOW
#define PIN_LED_G     16
#define PIN_LED_B     17
#define PIN_BOOT_BTN  0
#define PIN_BACKLIGHT 21

enum ViewId : uint8_t { VIEW_RADAR = 0, VIEW_OVERHEAD, VIEW_LIST, VIEW_INFO, VIEW_COUNT };
enum ProviderId : uint8_t { PROV_ADSBLOL = 0, PROV_ADSBFI, PROV_OPENSKY, PROV_CUSTOM, PROV_COUNT };

struct Aircraft {
  char hex[7];        // ICAO 24-bit address
  char flight[9];     // callsign, trimmed
  char reg[11];       // registration
  char type[5];       // ICAO type designator (B738, A20N...)
  char desc[32];      // type description if the feed has one
  char squawk[5];
  char category[3];
  float lat, lon;
  float distNm;       // from home
  float bearing;      // degrees from home
  float gsKt;         // NAN if unknown
  float track;        // NAN if unknown
  int32_t altFt;      // barometric altitude
  int16_t vrateFpm;
  bool hasAlt, onGround, hasVrate;
  uint8_t trailLen;
  float trailLat[TRAIL_LEN], trailLon[TRAIL_LEN];  // oldest first, last = current
};

struct FlightState {
  Aircraft ac[MAX_AIRCRAFT];  // sorted nearest first
  uint16_t count;
  uint16_t totalInRadius;     // before the MAX_AIRCRAFT cap
  uint32_t updatedMs;         // millis() of last good update, 0 = never
  uint32_t lastFetchMs;       // duration of last fetch
  int lastHttp;
  bool lastOk;
  char status[64];
  uint32_t okCount, errCount;
  float radiusNm;
};

// Extra details from adsbdb.com (route, airline, aircraft model)
struct EnrichInfo {
  char hex[7];
  char callsign[9];
  uint32_t ts;              // millis() when looked up, 0 = empty slot
  bool hasAircraft, hasRoute;
  char manufacturer[24];
  char model[32];
  char icaoType[5];
  char reg[11];
  char owner[40];
  char airline[40];
  char airlineIata[4];
  char origIata[5], origIcao[5], origCity[28];
  char destIata[5], destIcao[5], destCity[28];
};

// Since midnight or the last restart, for the configured location
struct DayStats {
  uint16_t seen;            // different aircraft
  char closest[11];         // callsign (or registration) of the closest pass; empty = none yet
  float closestNm;
};

// Weather at the configured location
enum WeatherCond : uint8_t { WX_CLEAR = 0, WX_PARTLY, WX_CLOUDY, WX_FOG, WX_RAIN, WX_SNOW, WX_STORM, WX_COUNT };
enum WeatherSrc : uint8_t { WS_OPENMETEO = 0, WS_METAR, WS_COUNT };
struct Weather {
  uint32_t ts;              // millis() of the last good update, 0 = none
  uint8_t cond;
  float tempC, windKt;      // NAN if unknown
  float windDir;            // degrees the wind comes from, NAN if variable
  char from[12];            // "Open-Meteo", or the airport's ICAO code
};
#define WEATHER_MAX_AGE_MS 7200000UL  // older than this is not shown

struct EnrichReq { char hex[7]; char callsign[9]; };

extern SemaphoreHandle_t gLock;     // guards gFlights, gWeather, gDay, enrichment cache, settings writes
extern FlightState gFlights;
extern Weather gWeather;
extern DayStats gDay;
extern volatile uint32_t gCfgGen;   // bumped when location/source changes

inline void lockData()   { xSemaphoreTake(gLock, portMAX_DELAY); }
inline void unlockData() { xSemaphoreGive(gLock); }

// Actions requested from the web server, executed by the main loop
enum PendingAction : uint8_t { ACT_NONE = 0, ACT_REBOOT, ACT_WIFI_RESET, ACT_CALIBRATE, ACT_NEXT_VIEW };
extern volatile uint8_t gPendingAction;
