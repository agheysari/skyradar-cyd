#include "settings.h"
#include "common.h"
#include <Preferences.h>
#include <time.h>

Settings gCfg;

static const float RANGES[3][RANGE_COUNT] = {
  {2, 5, 10, 20, 40, 80, 150},     // nm
  {5, 10, 20, 40, 80, 150, 250},   // km
  {2, 5, 10, 25, 50, 100, 150},    // mi
};

static uint32_t sDirtyAt = 0;

void settingsDefaults(Settings& s) {
  memset(&s, 0, sizeof(s));
  s.lat = 51.4700f;               // London Heathrow - change on the settings page
  s.lon = -0.4543f;
  strlcpy(s.locName, "Home", sizeof(s.locName));
  s.provider = PROV_ADSBLOL;
  strlcpy(s.customUrl, "http://192.168.1.10/tar1090/data/aircraft.json", sizeof(s.customUrl));
  s.refreshSec = 10;
  s.sweepSec = 0;
  s.onlineLookup = true;
  s.distUnit = DU_NM; s.altUnit = AU_FT; s.spdUnit = SU_KT;
  s.tempUnit = 0; s.weatherSrc = WS_OPENMETEO;
  s.rangeIdx = 3;
  s.overheadRadius = 3.0f;
  s.overheadMaxAltFt = 0;
  s.viewMask = 0x0F;
  s.startView = VIEW_RADAR;
  s.cycleSec = 0;
  s.autoOverhead = true;
  s.overheadHoldSec = 0;
  s.detailGoneSec = 10;
  s.minAltFt = 0; s.maxAltFt = 0;
  s.hideGround = true;
  s.sweep = true; s.labels = true; s.altLabels = true; s.trails = true; s.vectors = true;
  s.radarShow = RS_ALL;
  s.corner[CORNER_TL] = CI_CLOCK; s.corner[CORNER_TR] = CI_DATA_AGE;
  s.corner[CORNER_BL] = CI_WEATHER; s.corner[CORNER_BR] = CI_SUN;
  s.ohShow = OS_ALL;
  s.dtShow = DT_ALL;
  s.trendIcons = true;
  s.brightness = 200;
  s.colorStrength = 50;
  s.warmth = 50;
  s.theme = 0; s.nightTheme = false;
  s.nightDim = false; s.nightFrom = 22; s.nightTo = 7; s.nightBrightness = 20;
  s.flip = false; s.invert = false;
  s.chime = true; s.chimeVolume = 60; s.quietHours = true; s.quietFrom = 22; s.quietTo = 7;
  s.ledAlert = true;
  s.calX0 = 200; s.calX1 = 3700; s.calY0 = 240; s.calY1 = 3800;
  strlcpy(s.hostname, "skyradar", sizeof(s.hostname));
  strlcpy(s.tz, "<+00>0<+01>-1,M3.5.0/1,M10.5.0", sizeof(s.tz));
  strlcpy(s.tzName, "Europe/London", sizeof(s.tzName));
}

void settingsLoad() {
  settingsDefaults(gCfg);
  Preferences p;
  if (!p.begin("skyradar", true)) return;
  String js = p.getString("cfg", "");
  p.end();
  if (js.isEmpty()) return;
  JsonDocument doc;
  if (deserializeJson(doc, js)) return;
  settingsFromJson(gCfg, doc.as<JsonObjectConst>());
  // before rsVer 2 one switch covered type and registration: keep showing both
  int rsVer = doc["rsVer"] | 1;
  if (rsVer < 2 && (gCfg.radarShow & RS_P_TYPE)) gCfg.radarShow |= RS_P_REG;
  // rsVer 3 added the weather: start with it on, as in a new device
  if (rsVer < 3) gCfg.radarShow |= RS_WEATHER | RS_WX_WIND;
  // before rsVer 4 each corner had fixed content with a switch
  if (rsVer < 4) {
    const uint16_t m = gCfg.radarShow;
    gCfg.corner[CORNER_TL] = m & RS_CLOCK ? CI_CLOCK : CI_NONE;
    gCfg.corner[CORNER_TR] = m & RS_DATA_AGE ? CI_DATA_AGE : CI_NONE;
    gCfg.corner[CORNER_BL] = m & RS_WEATHER ? CI_WEATHER : m & RS_LOC_NAME ? CI_LOC_NAME : CI_NONE;
  }
  // secrets are only accepted from storage through these keys
  JsonObjectConst o = doc.as<JsonObjectConst>();
  strlcpy(gCfg.apiKey, o["apiKey"] | "", sizeof(gCfg.apiKey));
  strlcpy(gCfg.osClientSecret, o["osClientSecret"] | "", sizeof(gCfg.osClientSecret));
  strlcpy(gCfg.webPass, o["webPass"] | "", sizeof(gCfg.webPass));
}

bool settingsSave() {
  JsonDocument doc;
  settingsToJson(gCfg, doc.to<JsonObject>(), true);
  String js;
  serializeJson(doc, js);
  Preferences p;
  if (!p.begin("skyradar", false)) return false;
  bool ok = p.putString("cfg", js) > 0;
  p.end();
  sDirtyAt = 0;
  return ok;
}

void settingsMarkDirty() { sDirtyAt = millis() | 1; }

void settingsLoop() {
  if (sDirtyAt && millis() - sDirtyAt > 5000) settingsSave();
}

void settingsToJson(const Settings& s, JsonObject o, bool secrets) {
  o["lat"] = s.lat;
  o["lon"] = s.lon;
  o["locName"] = s.locName;
  o["provider"] = s.provider;
  o["customUrl"] = s.customUrl;
  o["apiHeader"] = s.apiHeader;
  o["osClientId"] = s.osClientId;
  o["refreshSec"] = s.refreshSec;
  o["sweepSec"] = s.sweepSec;
  o["onlineLookup"] = s.onlineLookup;
  o["distUnit"] = s.distUnit;
  o["altUnit"] = s.altUnit;
  o["spdUnit"] = s.spdUnit;
  o["tempUnit"] = s.tempUnit;
  o["weatherSrc"] = s.weatherSrc;
  o["rangeIdx"] = s.rangeIdx;
  o["overheadRadius"] = s.overheadRadius;
  o["overheadMaxAltFt"] = s.overheadMaxAltFt;
  o["viewMask"] = s.viewMask;
  o["startView"] = s.startView;
  o["cycleSec"] = s.cycleSec;
  o["autoOverhead"] = s.autoOverhead;
  o["overheadHoldSec"] = s.overheadHoldSec;
  o["detailGoneSec"] = s.detailGoneSec;
  o["minAltFt"] = s.minAltFt;
  o["maxAltFt"] = s.maxAltFt;
  o["hideGround"] = s.hideGround;
  o["sweep"] = s.sweep;
  o["labels"] = s.labels;
  o["altLabels"] = s.altLabels;
  o["trails"] = s.trails;
  o["vectors"] = s.vectors;
  o["radarShow"] = s.radarShow;
  o["cornerTL"] = s.corner[CORNER_TL];
  o["cornerTR"] = s.corner[CORNER_TR];
  o["cornerBL"] = s.corner[CORNER_BL];
  o["cornerBR"] = s.corner[CORNER_BR];
  o["rsVer"] = 4;
  o["ohShow"] = s.ohShow;
  o["dtShow"] = s.dtShow;
  o["trendIcons"] = s.trendIcons;
  o["brightness"] = s.brightness;
  o["colorStrength"] = s.colorStrength;
  o["warmth"] = s.warmth;
  o["theme"] = s.theme;
  o["nightTheme"] = s.nightTheme;
  o["nightDim"] = s.nightDim;
  o["nightFrom"] = s.nightFrom;
  o["nightTo"] = s.nightTo;
  o["nightBrightness"] = s.nightBrightness;
  o["flip"] = s.flip;
  o["chime"] = s.chime;
  o["chimeVolume"] = s.chimeVolume;
  o["quietHours"] = s.quietHours;
  o["quietFrom"] = s.quietFrom;
  o["quietTo"] = s.quietTo;
  o["invert"] = s.invert;
  o["ledAlert"] = s.ledAlert;
  o["calX0"] = s.calX0;
  o["calX1"] = s.calX1;
  o["calY0"] = s.calY0;
  o["calY1"] = s.calY1;
  o["hostname"] = s.hostname;
  o["tz"] = s.tz;
  o["tzName"] = s.tzName;
  if (secrets) {
    o["apiKey"] = s.apiKey;
    o["osClientSecret"] = s.osClientSecret;
    o["webPass"] = s.webPass;
  } else {
    o["apiKeySet"] = s.apiKey[0] != 0;
    o["osClientSecretSet"] = s.osClientSecret[0] != 0;
    o["webPassSet"] = s.webPass[0] != 0;
  }
}

// ---- parsing helpers: each returns true if the value changed ----
template <typename T>
static bool getNum(JsonObjectConst o, const char* k, T& dst, double mn, double mx) {
  JsonVariantConst v = o[k];
  double d;
  if (v.is<double>()) d = v.as<double>();
  else if (v.is<const char*>() && *v.as<const char*>()) d = atof(v.as<const char*>());
  else return false;
  if (isnan(d)) return false;
  if (d < mn) d = mn;
  if (d > mx) d = mx;
  T nv = (T)d;
  if (nv == dst) return false;
  dst = nv;
  return true;
}

static bool getBool(JsonObjectConst o, const char* k, bool& dst) {
  JsonVariantConst v = o[k];
  bool b;
  if (v.is<bool>()) b = v.as<bool>();
  else if (v.is<double>()) b = v.as<double>() != 0;
  else if (v.is<const char*>()) {
    const char* s = v.as<const char*>();
    b = !strcmp(s, "1") || !strcasecmp(s, "true") || !strcasecmp(s, "on");
  } else return false;
  if (b == dst) return false;
  dst = b;
  return true;
}

static bool getStr(JsonObjectConst o, const char* k, char* dst, size_t n) {
  JsonVariantConst v = o[k];
  if (!v.is<const char*>()) return false;
  const char* s = v.as<const char*>();
  // trim leading/trailing whitespace
  while (*s == ' ' || *s == '\t') s++;
  char tmp[200];
  strlcpy(tmp, s, min(n, sizeof(tmp)));
  size_t l = strlen(tmp);
  while (l && (tmp[l - 1] == ' ' || tmp[l - 1] == '\t' || tmp[l - 1] == '\r' || tmp[l - 1] == '\n')) tmp[--l] = 0;
  if (!strcmp(tmp, dst)) return false;
  strlcpy(dst, tmp, n);
  return true;
}

// Secrets: an empty string keeps the stored value, "<key>Clear": true erases it.
static bool getSecret(JsonObjectConst o, const char* k, char* dst, size_t n) {
  char clearKey[40];
  snprintf(clearKey, sizeof(clearKey), "%sClear", k);
  if (o[clearKey] | false) {
    bool had = dst[0] != 0;
    dst[0] = 0;
    return had;
  }
  JsonVariantConst v = o[k];
  if (!v.is<const char*>() || !*v.as<const char*>()) return false;
  return getStr(o, k, dst, n);
}

uint32_t settingsFromJson(Settings& s, JsonObjectConst o) {
  uint32_t chg = 0;
  if (getNum(o, "lat", s.lat, -90, 90)) chg |= CHG_FETCH;
  if (getNum(o, "lon", s.lon, -180, 180)) chg |= CHG_FETCH;
  getStr(o, "locName", s.locName, sizeof(s.locName));
  if (getNum(o, "provider", s.provider, 0, PROV_COUNT - 1)) chg |= CHG_FETCH;
  if (getStr(o, "customUrl", s.customUrl, sizeof(s.customUrl))) chg |= CHG_FETCH;
  if (getStr(o, "apiHeader", s.apiHeader, sizeof(s.apiHeader))) chg |= CHG_FETCH;
  if (getSecret(o, "apiKey", s.apiKey, sizeof(s.apiKey))) chg |= CHG_FETCH;
  if (getStr(o, "osClientId", s.osClientId, sizeof(s.osClientId))) chg |= CHG_FETCH;
  if (getSecret(o, "osClientSecret", s.osClientSecret, sizeof(s.osClientSecret))) chg |= CHG_FETCH;
  getSecret(o, "webPass", s.webPass, sizeof(s.webPass));
  getNum(o, "refreshSec", s.refreshSec, 5, 3600);
  getNum(o, "sweepSec", s.sweepSec, 0, 600);
  getBool(o, "onlineLookup", s.onlineLookup);
  if (getNum(o, "distUnit", s.distUnit, 0, 2)) chg |= CHG_FETCH;
  getNum(o, "altUnit", s.altUnit, 0, 1);
  getNum(o, "spdUnit", s.spdUnit, 0, 2);
  getNum(o, "tempUnit", s.tempUnit, 0, 1);
  getNum(o, "weatherSrc", s.weatherSrc, 0, WS_COUNT - 1);
  if (getNum(o, "rangeIdx", s.rangeIdx, 0, RANGE_COUNT - 1)) chg |= CHG_FETCH;
  if (getNum(o, "overheadRadius", s.overheadRadius, 0.2, 50)) chg |= CHG_FETCH;
  getNum(o, "overheadMaxAltFt", s.overheadMaxAltFt, 0, 60000);
  if (getNum(o, "viewMask", s.viewMask, 1, (1 << VIEW_COUNT) - 1)) chg |= CHG_VIEW;
  if (getNum(o, "startView", s.startView, 0, VIEW_COUNT - 1)) chg |= CHG_VIEW;
  getNum(o, "cycleSec", s.cycleSec, 0, 3600);
  getBool(o, "autoOverhead", s.autoOverhead);
  getNum(o, "overheadHoldSec", s.overheadHoldSec, 0, 3600);
  getNum(o, "detailGoneSec", s.detailGoneSec, 0, 3600);
  if (getNum(o, "minAltFt", s.minAltFt, 0, 60000)) chg |= CHG_FETCH;
  if (getNum(o, "maxAltFt", s.maxAltFt, 0, 60000)) chg |= CHG_FETCH;
  if (getBool(o, "hideGround", s.hideGround)) chg |= CHG_FETCH;
  getBool(o, "sweep", s.sweep);
  getBool(o, "labels", s.labels);
  getBool(o, "altLabels", s.altLabels);
  getBool(o, "trails", s.trails);
  getBool(o, "vectors", s.vectors);
  getNum(o, "radarShow", s.radarShow, 0, 0xFFFF);
  getNum(o, "cornerTL", s.corner[CORNER_TL], 0, CI_COUNT - 1);
  getNum(o, "cornerTR", s.corner[CORNER_TR], 0, CI_COUNT - 1);
  getNum(o, "cornerBL", s.corner[CORNER_BL], 0, CI_COUNT - 1);
  getNum(o, "cornerBR", s.corner[CORNER_BR], 0, CI_COUNT - 1);
  getNum(o, "ohShow", s.ohShow, 0, 0xFFFF);
  getNum(o, "dtShow", s.dtShow, 0, 0xFFFF);
  getBool(o, "trendIcons", s.trendIcons);
  if (getNum(o, "brightness", s.brightness, 5, 255)) chg |= CHG_DISPLAY;
  getNum(o, "colorStrength", s.colorStrength, 0, 100);  // both are read on every frame
  getNum(o, "warmth", s.warmth, 0, 100);
  if (getNum(o, "theme", s.theme, 0, 17)) chg |= CHG_DISPLAY;
  if (getBool(o, "nightTheme", s.nightTheme)) chg |= CHG_DISPLAY;
  if (getBool(o, "nightDim", s.nightDim)) chg |= CHG_DISPLAY;
  if (getNum(o, "nightFrom", s.nightFrom, 0, 23)) chg |= CHG_DISPLAY;
  if (getNum(o, "nightTo", s.nightTo, 0, 23)) chg |= CHG_DISPLAY;
  if (getNum(o, "nightBrightness", s.nightBrightness, 1, 255)) chg |= CHG_DISPLAY;
  if (getBool(o, "flip", s.flip)) chg |= CHG_DISPLAY;
  if (getBool(o, "invert", s.invert)) chg |= CHG_DISPLAY;
  getBool(o, "ledAlert", s.ledAlert);
  getBool(o, "chime", s.chime);
  getNum(o, "chimeVolume", s.chimeVolume, 1, 100);
  getBool(o, "quietHours", s.quietHours);
  getNum(o, "quietFrom", s.quietFrom, 0, 23);
  getNum(o, "quietTo", s.quietTo, 0, 23);
  getNum(o, "calX0", s.calX0, -1000, 5000);
  getNum(o, "calX1", s.calX1, -1000, 5000);
  getNum(o, "calY0", s.calY0, -1000, 5000);
  getNum(o, "calY1", s.calY1, -1000, 5000);
  if (getStr(o, "hostname", s.hostname, sizeof(s.hostname))) chg |= CHG_REBOOT;
  if (getStr(o, "tz", s.tz, sizeof(s.tz))) chg |= CHG_TZ;
  getStr(o, "tzName", s.tzName, sizeof(s.tzName));
  if (!s.hostname[0]) strlcpy(s.hostname, "skyradar", sizeof(s.hostname));
  if (!(s.viewMask & (1 << s.startView))) s.startView = __builtin_ctz(s.viewMask);
  return chg;
}

bool cornerShows(const Settings& s, uint8_t item) {
  for (uint8_t c : s.corner)
    if (c == item) return true;
  return false;
}

float rangePreset(uint8_t unit, uint8_t idx) {
  if (unit > 2) unit = 0;
  if (idx >= RANGE_COUNT) idx = RANGE_COUNT - 1;
  return RANGES[unit][idx];
}

float toNm(float v, uint8_t unit) {
  switch (unit) {
    case DU_KM: return v * 0.539957f;
    case DU_MI: return v * 0.868976f;
    default: return v;
  }
}

float fromNm(float nm, uint8_t unit) {
  switch (unit) {
    case DU_KM: return nm * 1.852f;
    case DU_MI: return nm * 1.150779f;
    default: return nm;
  }
}

float radarRangeNm(const Settings& s) { return toNm(rangePreset(s.distUnit, s.rangeIdx), s.distUnit); }
float overheadRadiusNm(const Settings& s) { return toNm(s.overheadRadius, s.distUnit); }

float fetchRadiusNm(const Settings& s) {
  float r = max(radarRangeNm(s), overheadRadiusNm(s));
  return constrain(r, 1.0f, 250.0f);
}

const char* distUnitStr(uint8_t u) { return u == DU_KM ? "km" : u == DU_MI ? "mi" : "nm"; }
const char* altUnitStr(uint8_t u) { return u == AU_M ? "m" : "ft"; }
const char* spdUnitStr(uint8_t u) { return u == SU_KMH ? "km/h" : u == SU_MPH ? "mph" : "kt"; }

const char* providerName(uint8_t p) {
  switch (p) {
    case PROV_ADSBLOL: return "adsb.lol";
    case PROV_ADSBFI: return "adsb.fi";
    case PROV_OPENSKY: return "OpenSky";
    case PROV_CUSTOM: return "Custom";
  }
  return "?";
}

const char* viewName(uint8_t v) {
  switch (v) {
    case VIEW_RADAR: return "Radar";
    case VIEW_OVERHEAD: return "Overhead";
    case VIEW_LIST: return "List";
    case VIEW_INFO: return "Info";
    case VIEW_COUNT: return "Details";
  }
  return "?";
}

bool nowInHours(uint8_t from, uint8_t to) {
  if (from == to) return false;
  time_t now = time(nullptr);
  if (now < 1700000000) return false;
  struct tm t;
  localtime_r(&now, &t);
  uint8_t h = t.tm_hour;
  return from < to ? (h >= from && h < to) : (h >= from || h < to);
}
