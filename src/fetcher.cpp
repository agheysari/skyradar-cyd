// Flight data fetcher. Runs as its own FreeRTOS task on core 0 so the
// display keeps animating while HTTPS requests are in flight.
//
// Providers:
//   adsb.lol / adsb.fi / custom  -> readsb-style JSON ({"ac":[...]} or {"aircraft":[...]})
//   OpenSky Network              -> {"states":[[...],...]}
// Responses are parsed one aircraft at a time from the network stream, so a
// 250 nm query over a busy area does not need a huge JSON buffer.
#include "fetcher.h"
#include "settings.h"
#include "geo.h"
#include "lookup.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

static Aircraft sWork[MAX_AIRCRAFT];
static uint16_t sCount = 0, sTotal = 0;
static float sRadiusNm = 0;
static Settings sCfg;                 // snapshot used for the current fetch
static volatile bool sForce = false;

static String sOsToken;
static uint32_t sOsTokenExp = 0;

static EnrichInfo sCache[ENRICH_CACHE];
static EnrichReq sWants[ENRICH_WANT];
static uint8_t sWantCount = 0;

static WiFiClientSecure sTls;
static WiFiClient sTcp;

void fetcherForceRefresh() { sForce = true; }
static volatile bool sNorth = false;
static volatile uint32_t sSweepSeen = 0;
void fetcherSweepNorth() { sNorth = true; }
static volatile bool sPaused = false, sBusy = false;
void fetcherPause(bool on) {
  sPaused = on;
  // let a request that is already running finish
  for (uint32_t t0 = millis(); on && sBusy && millis() - t0 < 10000;) delay(20);
}
void fetcherSweepAlive() { sSweepSeen = millis() | 1; }

// ---------------------------------------------------------------- helpers

static void setStatus(bool ok, int http, const char* fmt, ...) {
  char buf[64];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  lockData();
  strlcpy(gFlights.status, buf, sizeof(gFlights.status));
  gFlights.lastHttp = http;
  gFlights.lastOk = ok;
  if (ok) gFlights.okCount++;
  else gFlights.errCount++;
  unlockData();
  if (!ok) Serial.printf("[fetch] %s\n", buf);
}

static void copyTrim(char* dst, size_t n, const char* src) {
  if (!src) src = "";
  while (*src == ' ') src++;
  strlcpy(dst, src, n);
  size_t l = strlen(dst);
  while (l && dst[l - 1] == ' ') dst[--l] = 0;
}

static String urlEncode(const char* s) {
  String o;
  const char* hex = "0123456789ABCDEF";
  for (; *s; s++) {
    char c = *s;
    if (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.' || c == '~') o += c;
    else {
      o += '%';
      o += hex[(c >> 4) & 15];
      o += hex[c & 15];
    }
  }
  return o;
}

// Buffered, blocking reader for an HTTP/1.1 response body. Reading the TLS
// client one byte at a time is slow, so this pulls 512-byte chunks, and it
// strips "Transfer-Encoding: chunked" framing when the server uses it.
class BufStream : public Stream {
 public:
  BufStream(WiFiClient& c, bool chunked, uint32_t timeoutMs = 10000) : _c(c), _to(timeoutMs), _chunked(chunked) {}
  int available() override { return (_peek >= 0) + (int)(_len - _pos) + _c.available(); }
  int read() override {
    if (_peek >= 0) {
      int c = _peek;
      _peek = -1;
      return c;
    }
    return next();
  }
  int peek() override {
    if (_peek < 0) _peek = next();
    return _peek;
  }
  size_t write(uint8_t) override { return 0; }
  void flush() override {}

 private:
  int raw() { return fill() ? _buf[_pos++] : -1; }

  int next() {
    if (!_chunked) return raw();
    if (_chunkLeft == 0) {
      if (_eof) return -1;
      // chunk header: hex size [;ext] CRLF  (preceded by CRLF after the previous chunk)
      long size = 0;
      bool digits = false, ext = false;
      int c;
      while ((c = raw()) >= 0) {
        if (c == '\n') {
          if (digits) break;
          continue;  // the CRLF that ends the previous chunk
        }
        if (c == ';') ext = true;
        if (ext || !isxdigit(c)) continue;
        digits = true;
        size = size * 16 + (isdigit(c) ? c - '0' : (tolower(c) - 'a' + 10));
      }
      if (c < 0 || size == 0) {
        _eof = true;
        return -1;
      }
      _chunkLeft = size;
    }
    _chunkLeft--;
    return raw();
  }

  bool fill() {
    if (_pos < _len) return true;
    uint32_t t0 = millis();
    while (millis() - t0 < _to) {
      int av = _c.available();
      if (av > 0) {
        int n = _c.read(_buf, min(av, (int)sizeof(_buf)));
        if (n > 0) {
          _pos = 0;
          _len = n;
          return true;
        }
      } else if (!_c.connected()) {
        return false;
      }
      delay(2);
    }
    return false;
  }
  WiFiClient& _c;
  uint32_t _to;
  uint8_t _buf[512];
  size_t _pos = 0, _len = 0;
  bool _chunked, _eof = false;
  long _chunkLeft = 0;
  int _peek = -1;
};

static bool isChunked(HTTPClient& http) {
  return http.header("Transfer-Encoding").equalsIgnoreCase("chunked");
}

// Skip forward to the '[' that opens the aircraft array.
static bool seekArray(Stream& s) {
  char tail[16] = {0};
  uint8_t len = 0;
  int c;
  while ((c = s.read()) >= 0) {
    if (c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
    if (len == sizeof(tail) - 1) {
      memmove(tail, tail + 1, len - 1);
      len--;
    }
    tail[len++] = (char)c;
    tail[len] = 0;
    if (c == '[') {
      static const char* const keys[] = {"\"ac\":[", "\"aircraft\":[", "\"states\":["};
      for (const char* k : keys) {
        size_t kl = strlen(k);
        if (len >= kl && !strcmp(tail + len - kl, k)) return true;
      }
    }
  }
  return false;
}

static int nextNonWs(Stream& s, bool consume) {
  for (;;) {
    int c = s.peek();
    if (c < 0) return -1;
    if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
      s.read();
      continue;
    }
    if (consume) s.read();
    return c;
  }
}

// Calls fn(doc) for each element of the array the stream is positioned in.
template <typename F>
static bool forEachElement(Stream& s, JsonDocument* filter, F fn) {
  JsonDocument doc;
  uint32_t n = 0;
  for (;;) {
    int c = nextNonWs(s, false);
    if (c < 0) return false;
    if (c == ']') {
      s.read();
      return true;
    }
    DeserializationError err = filter ? deserializeJson(doc, s, DeserializationOption::Filter(*filter))
                                      : deserializeJson(doc, s);
    if (err) {
      Serial.printf("[fetch] JSON error: %s\n", err.c_str());
      return false;
    }
    fn(doc);
    if ((++n & 31) == 0) vTaskDelay(1);
    c = nextNonWs(s, true);
    if (c == ',') continue;
    return c == ']';
  }
}

// Keep the nearest MAX_AIRCRAFT that pass the filters.
static void consider(const Aircraft& a) {
  if (a.distNm > sRadiusNm) return;
  if (sCfg.hideGround && a.onGround) return;
  if (a.hasAlt && !a.onGround) {
    if (a.altFt < sCfg.minAltFt) return;
    if (sCfg.maxAltFt > 0 && a.altFt > sCfg.maxAltFt) return;
  }
  sTotal++;
  if (sCount < MAX_AIRCRAFT) {
    sWork[sCount++] = a;
    return;
  }
  int far = 0;
  for (int i = 1; i < sCount; i++)
    if (sWork[i].distNm > sWork[far].distNm) far = i;
  if (a.distNm < sWork[far].distNm) sWork[far] = a;
}

static float numOr(JsonVariantConst v, float def) { return v.is<float>() ? v.as<float>() : def; }

// ---------------------------------------------------------------- readsb-style feeds

static void handleReadsb(JsonDocument& doc) {
  JsonObjectConst o = doc.as<JsonObjectConst>();
  if (!o["lat"].is<float>() || !o["lon"].is<float>()) return;
  Aircraft a;
  memset(&a, 0, sizeof(a));
  a.lat = o["lat"];
  a.lon = o["lon"];
  copyTrim(a.hex, sizeof(a.hex), o["hex"] | "");
  copyTrim(a.flight, sizeof(a.flight), o["flight"] | "");
  copyTrim(a.reg, sizeof(a.reg), o["r"] | "");
  copyTrim(a.type, sizeof(a.type), o["t"] | "");
  asciiCopy(a.desc, o["desc"] | "", sizeof(a.desc));
  copyTrim(a.squawk, sizeof(a.squawk), o["squawk"] | "");
  copyTrim(a.category, sizeof(a.category), o["category"] | "");
  JsonVariantConst alt = o["alt_baro"];
  if (alt.is<const char*>()) {
    a.onGround = !strcmp(alt.as<const char*>(), "ground");
    a.hasAlt = a.onGround;
  } else if (alt.is<float>()) {
    a.altFt = alt.as<int32_t>();
    a.hasAlt = true;
  } else if (o["alt_geom"].is<float>()) {
    a.altFt = o["alt_geom"].as<int32_t>();
    a.hasAlt = true;
  }
  a.gsKt = numOr(o["gs"], NAN);
  a.track = numOr(o["track"], numOr(o["true_heading"], numOr(o["mag_heading"], NAN)));
  JsonVariantConst vr = o["baro_rate"].is<float>() ? o["baro_rate"] : o["geom_rate"];
  if (vr.is<float>()) {
    a.vrateFpm = (int16_t)constrain(vr.as<int>(), -32000, 32000);
    a.hasVrate = true;
  }
  distBearing(sCfg.lat, sCfg.lon, a.lat, a.lon, a.distNm, a.bearing);
  consider(a);
}

static bool beginGet(HTTPClient& http, const String& url) {
  bool https = url.startsWith("https://");
  if (https) sTls.setInsecure();  // no CA bundle on the device; data is public anyway
  http.useHTTP10(false);          // adsb.lol answers HTTP/1.0 with "426 Upgrade Required"
  http.setReuse(false);           // "Connection: close" - the body ends when the socket closes
  http.setTimeout(15000);
  http.setConnectTimeout(8000);
  http.setUserAgent("SkyRadar-CYD/" FW_VERSION);
  if (!http.begin(https ? (WiFiClient&)sTls : sTcp, url)) return false;
  http.addHeader("Accept", "application/json");
  static const char* kHeaders[] = {"Transfer-Encoding"};
  http.collectHeaders(kHeaders, 1);
  return true;
}

static String buildReadsbUrl() {
  int r = constrain((int)ceilf(sRadiusNm), 1, 250);
  char lat[16], lon[16];
  snprintf(lat, sizeof(lat), "%.5f", sCfg.lat);
  snprintf(lon, sizeof(lon), "%.5f", sCfg.lon);
  String u;
  switch (sCfg.provider) {
    case PROV_ADSBFI:
      u = String("https://opendata.adsb.fi/api/v2/lat/") + lat + "/lon/" + lon + "/dist/" + r;
      break;
    case PROV_CUSTOM:
      u = sCfg.customUrl;
      u.replace("{lat}", lat);
      u.replace("{lon}", lon);
      u.replace("{radius}", String(r));
      u.replace("{radius_nm}", String(r));
      u.replace("{radius_km}", String((int)ceilf(sRadiusNm * 1.852f)));
      u.replace("{key}", urlEncode(sCfg.apiKey));
      break;
    default:
      u = String("https://api.adsb.lol/v2/point/") + lat + "/" + lon + "/" + r;
  }
  return u;
}

static bool fetchReadsb() {
  String url = buildReadsbUrl();
  if (!url.startsWith("http")) {
    setStatus(false, 0, "Invalid custom URL");
    return false;
  }
  HTTPClient http;
  if (!beginGet(http, url)) {
    setStatus(false, 0, "Bad URL");
    return false;
  }
  if (sCfg.apiHeader[0] && sCfg.apiKey[0]) http.addHeader(sCfg.apiHeader, sCfg.apiKey);
  int code = http.GET();
  if (code != 200) {
    if (code == 429) setStatus(false, code, "Rate limited - raise refresh");
    else if (code == 401 || code == 403) setStatus(false, code, "Rejected (%d) - check API key", code);
    else if (code < 0) setStatus(false, code, "%s", HTTPClient::errorToString(code).c_str());
    else setStatus(false, code, "HTTP %d from %s", code, providerName(sCfg.provider));
    http.end();
    return false;
  }
  JsonDocument filter;
  JsonObject f = filter.to<JsonObject>();
  for (const char* k : {"hex", "flight", "r", "t", "desc", "alt_baro", "alt_geom", "gs", "track", "true_heading",
                        "mag_heading", "baro_rate", "geom_rate", "lat", "lon", "squawk", "category"})
    f[k] = true;
  BufStream bs(*http.getStreamPtr(), isChunked(http));
  bool ok = seekArray(bs) && forEachElement(bs, &filter, handleReadsb);
  http.end();
  if (!ok) setStatus(false, 200, "Could not parse response");
  return ok;
}

// ---------------------------------------------------------------- OpenSky

static bool ensureOpenSkyToken() {
  if (!sCfg.osClientId[0] || !sCfg.osClientSecret[0]) {
    sOsToken = "";
    return true;  // anonymous access
  }
  if (sOsToken.length() && (int32_t)(sOsTokenExp - millis()) > 60000) return true;
  HTTPClient http;
  if (!beginGet(http, "https://auth.opensky-network.org/auth/realms/opensky-network/protocol/openid-connect/token"))
    return false;
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  String body = "grant_type=client_credentials&client_id=" + urlEncode(sCfg.osClientId) +
                "&client_secret=" + urlEncode(sCfg.osClientSecret);
  int code = http.POST(body);
  if (code != 200) {
    setStatus(false, code, "OpenSky login failed (%d)", code);
    http.end();
    return false;
  }
  JsonDocument filter, doc;
  filter["access_token"] = true;
  filter["expires_in"] = true;
  BufStream bs(*http.getStreamPtr(), isChunked(http));
  DeserializationError err = deserializeJson(doc, bs, DeserializationOption::Filter(filter));
  http.end();
  if (err || !doc["access_token"].is<const char*>()) {
    setStatus(false, code, "OpenSky token parse error");
    return false;
  }
  sOsToken = doc["access_token"].as<const char*>();
  sOsTokenExp = millis() + (doc["expires_in"] | 1800) * 1000UL;
  return true;
}

static void handleOpenSky(JsonDocument& doc) {
  JsonArrayConst s = doc.as<JsonArrayConst>();
  if (s.size() < 15 || !s[5].is<float>() || !s[6].is<float>()) return;
  Aircraft a;
  memset(&a, 0, sizeof(a));
  copyTrim(a.hex, sizeof(a.hex), s[0] | "");
  copyTrim(a.flight, sizeof(a.flight), s[1] | "");
  a.lon = s[5];
  a.lat = s[6];
  a.onGround = s[8] | false;
  if (s[7].is<float>()) {
    a.altFt = (int32_t)(s[7].as<float>() * 3.28084f);
    a.hasAlt = true;
  } else if (s[13].is<float>()) {
    a.altFt = (int32_t)(s[13].as<float>() * 3.28084f);
    a.hasAlt = true;
  }
  if (a.onGround) a.hasAlt = true;
  a.gsKt = s[9].is<float>() ? s[9].as<float>() * 1.943844f : NAN;
  a.track = numOr(s[10], NAN);
  if (s[11].is<float>()) {
    a.vrateFpm = (int16_t)constrain((int)(s[11].as<float>() * 196.85f), -32000, 32000);
    a.hasVrate = true;
  }
  copyTrim(a.squawk, sizeof(a.squawk), s[14] | "");
  distBearing(sCfg.lat, sCfg.lon, a.lat, a.lon, a.distNm, a.bearing);
  consider(a);
}

static bool fetchOpenSky() {
  if (!ensureOpenSkyToken()) return false;
  float dLat = sRadiusNm / 60.0f;
  float dLon = sRadiusNm / (60.0f * max(cosf(sCfg.lat * DEG2RAD), 0.05f));
  char url[200];
  snprintf(url, sizeof(url),
           "https://opensky-network.org/api/states/all?lamin=%.4f&lomin=%.4f&lamax=%.4f&lomax=%.4f",
           sCfg.lat - dLat, sCfg.lon - dLon, sCfg.lat + dLat, sCfg.lon + dLon);
  HTTPClient http;
  if (!beginGet(http, url)) return false;
  if (sOsToken.length()) http.addHeader("Authorization", "Bearer " + sOsToken);
  int code = http.GET();
  if (code != 200) {
    if (code == 401) sOsToken = "";
    if (code == 429) setStatus(false, code, "OpenSky credits used up");
    else setStatus(false, code, "OpenSky HTTP %d", code);
    http.end();
    return false;
  }
  BufStream bs(*http.getStreamPtr(), isChunked(http));
  bool ok = true;
  if (seekArray(bs)) ok = forEachElement(bs, nullptr, handleOpenSky);  // "states":null -> nothing in range
  http.end();
  if (!ok) setStatus(false, 200, "Could not parse OpenSky response");
  return ok;
}

// ---------------------------------------------------------------- main fetch

static void finishList() {
  // sort nearest first (insertion sort, n <= 100)
  for (int i = 1; i < sCount; i++) {
    Aircraft t = sWork[i];
    int j = i - 1;
    while (j >= 0 && sWork[j].distNm > t.distNm) {
      sWork[j + 1] = sWork[j];
      j--;
    }
    sWork[j + 1] = t;
  }
  // carry over position trails from the previous update (only this task writes gFlights.ac)
  for (int i = 0; i < sCount; i++) {
    Aircraft& a = sWork[i];
    a.trailLen = 0;
    for (int k = 0; k < gFlights.count; k++) {
      const Aircraft& p = gFlights.ac[k];
      if (strcmp(p.hex, a.hex)) continue;
      a.trailLen = p.trailLen;
      memcpy(a.trailLat, p.trailLat, sizeof(a.trailLat));
      memcpy(a.trailLon, p.trailLon, sizeof(a.trailLon));
      break;
    }
    if (a.trailLen && a.trailLat[a.trailLen - 1] == a.lat && a.trailLon[a.trailLen - 1] == a.lon) continue;
    if (a.trailLen == TRAIL_LEN) {
      memmove(a.trailLat, a.trailLat + 1, sizeof(float) * (TRAIL_LEN - 1));
      memmove(a.trailLon, a.trailLon + 1, sizeof(float) * (TRAIL_LEN - 1));
      a.trailLen--;
    }
    a.trailLat[a.trailLen] = a.lat;
    a.trailLon[a.trailLen] = a.lon;
    a.trailLen++;
  }
}

static bool doFetch() {
  uint32_t gen = gCfgGen;
  lockData();
  sCfg = gCfg;
  unlockData();
  sRadiusNm = fetchRadiusNm(sCfg);
  sCount = sTotal = 0;
  uint32_t t0 = millis();
  bool ok = sCfg.provider == PROV_OPENSKY ? fetchOpenSky() : fetchReadsb();
  if (!ok) return false;
  finishList();
  lockData();
  if (gen == gCfgGen) {
    memcpy(gFlights.ac, sWork, sizeof(Aircraft) * sCount);
    gFlights.count = sCount;
    gFlights.totalInRadius = sTotal;
    gFlights.updatedMs = millis();
    gFlights.lastFetchMs = millis() - t0;
    gFlights.radiusNm = sRadiusNm;
  }
  unlockData();
  setStatus(true, 200, "OK - %u aircraft", sTotal);
  return true;
}

static uint32_t intervalSec(bool lastOk);
static bool sLastOk = true;
uint32_t fetcherIntervalSec() { return intervalSec(sLastOk); }

static uint32_t intervalSec(bool lastOk) {
  uint32_t s = max<uint32_t>(sCfg.refreshSec, 5);
  // OpenSky: ~400 credits/day anonymous, ~4000 with an account
  if (sCfg.provider == PROV_OPENSKY) s = max<uint32_t>(s, sOsToken.length() ? 25 : 240);
  if (!lastOk) s = max<uint32_t>(s, 15);
  return s;
}

// ---------------------------------------------------------------- adsbdb.com enrichment

void enrichSetWants(const EnrichReq* reqs, uint8_t n) {
  if (n > ENRICH_WANT) n = ENRICH_WANT;
  memcpy(sWants, reqs, sizeof(EnrichReq) * n);
  sWantCount = n;
}

static EnrichInfo* cacheFind(const char* hex) {
  for (auto& e : sCache)
    if (e.ts && !strcasecmp(e.hex, hex)) return &e;
  return nullptr;
}

const EnrichInfo* enrichFind(const char* hex) { return (hex && *hex) ? cacheFind(hex) : nullptr; }

static bool adsbdbGet(const String& url, JsonDocument& doc, JsonDocument& filter) {
  HTTPClient http;
  if (!beginGet(http, url)) return false;
  int code = http.GET();
  bool ok = false;
  if (code == 200) {
    BufStream bs(*http.getStreamPtr(), isChunked(http));
    ok = !deserializeJson(doc, bs, DeserializationOption::Filter(filter));
  }
  http.end();
  return ok;
}

static void lookupAdsbdb(const EnrichReq& req, EnrichInfo& info) {
  JsonDocument filter, doc;
  JsonObject fa = filter["response"]["aircraft"].to<JsonObject>();
  for (const char* k : {"type", "icao_type", "manufacturer", "registration", "registered_owner"}) fa[k] = true;
  JsonObject fr = filter["response"]["flightroute"].to<JsonObject>();
  fr["airline"]["name"] = true;
  fr["airline"]["iata"] = true;
  for (const char* side : {"origin", "destination"}) {
    fr[side]["iata_code"] = true;
    fr[side]["icao_code"] = true;
    fr[side]["municipality"] = true;
  }

  // 1) the airframe
  if (adsbdbGet(String("https://api.adsbdb.com/v0/aircraft/") + req.hex, doc, filter)) {
    JsonObjectConst a = doc["response"]["aircraft"];
    if (!a.isNull()) {
      info.hasAircraft = true;
      asciiCopy(info.manufacturer, a["manufacturer"] | "", sizeof(info.manufacturer));
      asciiCopy(info.model, a["type"] | "", sizeof(info.model));
      copyTrim(info.icaoType, sizeof(info.icaoType), a["icao_type"] | "");
      copyTrim(info.reg, sizeof(info.reg), a["registration"] | "");
      asciiCopy(info.owner, a["registered_owner"] | "", sizeof(info.owner));
    }
  }
  // 2) the scheduled route for this callsign
  if (isAirlineCallsign(req.callsign) &&
      adsbdbGet(String("https://api.adsbdb.com/v0/callsign/") + req.callsign, doc, filter)) {
    JsonObjectConst r = doc["response"]["flightroute"];
    if (!r.isNull()) {
      info.hasRoute = true;
      asciiCopy(info.airline, r["airline"]["name"] | "", sizeof(info.airline));
      copyTrim(info.airlineIata, sizeof(info.airlineIata), r["airline"]["iata"] | "");
      copyTrim(info.origIata, sizeof(info.origIata), r["origin"]["iata_code"] | "");
      copyTrim(info.origIcao, sizeof(info.origIcao), r["origin"]["icao_code"] | "");
      asciiCopy(info.origCity, r["origin"]["municipality"] | "", sizeof(info.origCity));
      copyTrim(info.destIata, sizeof(info.destIata), r["destination"]["iata_code"] | "");
      copyTrim(info.destIcao, sizeof(info.destIcao), r["destination"]["icao_code"] | "");
      asciiCopy(info.destCity, r["destination"]["municipality"] | "", sizeof(info.destCity));
    }
  }
}

static void processEnrichment() {
  static uint32_t lastLookup = 0;
  if (!gCfg.onlineLookup || millis() - lastLookup < 1000) return;
  EnrichReq req;
  bool found = false;
  lockData();
  for (uint8_t i = 0; i < sWantCount && !found; i++) {
    const EnrichReq& w = sWants[i];
    if (!w.hex[0] || w.hex[0] == '~') continue;  // non-ICAO (TIS-B) targets have no record
    EnrichInfo* e = cacheFind(w.hex);
    bool need = !e ||
                (strcmp(e->callsign, w.callsign) && isAirlineCallsign(w.callsign)) ||
                (!e->hasAircraft && !e->hasRoute && millis() - e->ts > 600000UL);
    if (need) {
      req = w;
      found = true;
    }
  }
  unlockData();
  if (!found) return;
  lastLookup = millis();

  EnrichInfo info;
  memset(&info, 0, sizeof(info));
  strlcpy(info.hex, req.hex, sizeof(info.hex));
  strlcpy(info.callsign, req.callsign, sizeof(info.callsign));
  lookupAdsbdb(req, info);
  info.ts = millis() | 1;

  lockData();
  EnrichInfo* slot = cacheFind(info.hex);
  if (!slot) {
    slot = &sCache[0];
    for (auto& e : sCache) {
      if (!e.ts) { slot = &e; break; }
      if (e.ts < slot->ts) slot = &e;
    }
  }
  *slot = info;
  unlockData();
}

// ---------------------------------------------------------------- task

static void fetchTask(void*) {
  uint32_t nextFetch = 0;
  bool lastOk = true;
  for (;;) {
    sBusy = false;
    if (sPaused) {
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    sBusy = true;
    if (sPaused) continue;  // paused between the two lines above
    if (WiFi.status() != WL_CONNECTED) {
      lockData();
      strlcpy(gFlights.status, "Wi-Fi disconnected", sizeof(gFlights.status));
      gFlights.lastOk = false;
      unlockData();
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }
    uint32_t now = millis();
    bool due = (int32_t)(now - nextFetch) >= 0;
    bool synced = sSweepSeen && now - sSweepSeen < 2000;
    if (synced) {
      // fetch as the beam passes north once a refresh is (nearly) due; never
      // wait more than a whole extra interval for it
      bool north = sNorth;
      sNorth = false;
      due = (north && (int32_t)(now - nextFetch) >= -700) ||
            (int32_t)(now - nextFetch) >= (int32_t)(intervalSec(lastOk) * 1000UL);
    }
    if (sForce || due) {
      sForce = false;
      uint32_t start = millis();  // timed from the request, so the next north pass lines up
      lastOk = doFetch();
      sLastOk = lastOk;
      nextFetch = start + intervalSec(lastOk) * 1000UL;
    }
    processEnrichment();
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

void fetcherBegin() {
  memset(&gFlights, 0, sizeof(gFlights));
  strlcpy(gFlights.status, "Waiting for first update", sizeof(gFlights.status));
  gFlights.lastOk = true;
  xTaskCreatePinnedToCore(fetchTask, "fetch", 12288, nullptr, 1, nullptr, 0);
}
