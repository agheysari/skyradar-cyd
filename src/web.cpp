#include "web.h"
#include "common.h"
#include "settings.h"
#include "fetcher.h"
#include "ui.h"
#include "sound.h"
#include "rollback.h"
#include "web_page.h"
#include <WiFi.h>
#include <WebServer.h>
#include <Update.h>
#include <ArduinoJson.h>
#include <time.h>

static WebServer server(80);
static bool sUpdateOk = false;

// Optional password: user "admin", password from settings.
static bool authed() {
  if (!gCfg.webPass[0]) return true;
  if (server.authenticate("admin", gCfg.webPass)) return true;
  server.requestAuthentication(BASIC_AUTH, FW_NAME);
  return false;
}

static void sendJson(JsonDocument& doc, int code = 200) {
  String out;
  serializeJson(doc, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", out);
}

static void handleIndex() {
  if (!authed()) return;
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "text/html", INDEX_HTML);
}

static void handleGetConfig() {
  if (!authed()) return;
  JsonDocument doc;
  settingsToJson(gCfg, doc.to<JsonObject>(), false);
  sendJson(doc);
}

static void handlePostConfig() {
  if (!authed()) return;
  JsonDocument in;
  if (deserializeJson(in, server.arg("plain"))) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad JSON\"}");
    return;
  }
  lockData();
  uint32_t chg = settingsFromJson(gCfg, in.as<JsonObjectConst>());
  if (chg & CHG_FETCH) {
    gCfgGen++;
    gFlights.count = 0;  // old positions are meaningless for a new location
    gFlights.updatedMs = 0;
  }
  unlockData();
  bool saved = settingsSave();
  if (chg & CHG_FETCH) fetcherForceRefresh();
  if (chg & CHG_DISPLAY) uiApplyDisplay();
  if (chg & CHG_TZ) {
    setenv("TZ", gCfg.tz, 1);
    tzset();
  }
  if (chg & CHG_VIEW) uiResetView();
  JsonDocument out;
  out["ok"] = saved;
  out["reboot"] = (chg & CHG_REBOOT) != 0;
  sendJson(out);
}

static void handleStatus() {
  if (!authed()) return;
  JsonDocument doc;
  doc["fw"] = FW_VERSION;
  doc["update"] = rollbackState();
  doc["ip"] = WiFi.localIP().toString();
  doc["host"] = String(gCfg.hostname) + ".local";
  doc["ssid"] = WiFi.SSID();
  doc["rssi"] = WiFi.RSSI();
  doc["uptime"] = millis() / 1000;
  doc["heap"] = ESP.getFreeHeap();
  doc["minHeap"] = ESP.getMinFreeHeap();
  doc["view"] = viewName(uiCurrentView());
  doc["panel"] = uiPanel();
  doc["frameMs"] = uiFrameUs() / 1000;
  doc["pushMs"] = uiPushUs() / 1000;
  time_t now = time(nullptr);
  if (now > 1700000000) {
    char tb[40];
    struct tm t;
    localtime_r(&now, &t);
    strftime(tb, sizeof(tb), "%Y-%m-%d %H:%M:%S %Z", &t);
    doc["time"] = tb;
  }
  doc["provider"] = providerName(gCfg.provider);
  lockData();
  doc["ok"] = gFlights.lastOk;
  doc["status"] = gFlights.status;
  doc["http"] = gFlights.lastHttp;
  doc["count"] = gFlights.count;
  doc["total"] = gFlights.totalInRadius;
  doc["age"] = gFlights.updatedMs ? (long)((millis() - gFlights.updatedMs) / 1000) : -1;
  doc["fetchMs"] = gFlights.lastFetchMs;
  doc["radiusNm"] = gFlights.radiusNm;
  doc["okCount"] = gFlights.okCount;
  doc["errCount"] = gFlights.errCount;
  doc["seenToday"] = gDay.seen;
  if (gDay.closest[0]) {
    doc["closestToday"] = gDay.closest;
    doc["closestNm"] = gDay.closestNm;
  }
  if (cornerShows(gCfg, CI_WEATHER) && gWeather.ts) {
    JsonObject w = doc["weather"].to<JsonObject>();
    w["cond"] = weatherCondName(gWeather.cond);
    w["tempC"] = gWeather.tempC;
    w["windKt"] = gWeather.windKt;
    w["windDir"] = gWeather.windDir;
    w["from"] = gWeather.from;
    w["age"] = (millis() - gWeather.ts) / 1000;
  }
  unlockData();
  sendJson(doc);
}

static void handleAircraft() {
  if (!authed()) return;
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  lockData();
  int n = min<int>(gFlights.count, 40);
  for (int i = 0; i < n; i++) {
    const Aircraft& a = gFlights.ac[i];
    const EnrichInfo* e = enrichFind(a.hex);
    JsonObject o = arr.add<JsonObject>();
    o["hex"] = a.hex;
    o["flight"] = a.flight;
    o["reg"] = a.reg[0] ? a.reg : (e ? e->reg : "");
    o["type"] = a.type[0] ? a.type : (e ? e->icaoType : "");
    o["sq"] = a.squawk;
    if (a.onGround) o["alt"] = "ground";
    else if (a.hasAlt) o["alt"] = a.altFt;
    if (!isnan(a.gsKt)) o["gs"] = (int)a.gsKt;
    if (!isnan(a.track)) o["trk"] = (int)a.track;
    o["dist"] = serialized(String(a.distNm, 2));
    o["brg"] = (int)a.bearing;
    if (e && e->hasRoute) {
      o["route"] = String(e->origIata[0] ? e->origIata : e->origIcao) + "-" +
                   (e->destIata[0] ? e->destIata : e->destIcao);
      o["airline"] = e->airline;
    }
  }
  unlockData();
  sendJson(doc);
}

// What the display shows right now, as a 16-bit BMP.
static void handleScreen() {
  if (!authed()) return;
  static const uint32_t PIXELS = 320 * 240 * 2;
  uint8_t h[66] = {'B', 'M'};
  auto u32 = [&](int at, uint32_t v) { memcpy(h + at, &v, 4); };
  u32(2, sizeof(h) + PIXELS);
  u32(10, sizeof(h));
  u32(14, 40);
  u32(18, 320);
  u32(22, (uint32_t)-240);  // negative: top row first
  h[26] = 1;
  h[28] = 16;
  h[30] = 3;  // the three colour masks follow
  u32(34, PIXELS);
  u32(54, 0xF800);
  u32(58, 0x07E0);
  u32(62, 0x001F);
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(sizeof(h) + PIXELS);
  server.send(200, "image/bmp", "");
  server.sendContent((const char*)h, sizeof(h));
  uiScreenshot([](const uint8_t* data, size_t len) { server.sendContent((const char*)data, len); });
}

static void handleAction() {
  if (!authed()) return;
  String a = server.arg("do");
  uint8_t act = ACT_NONE;
  if (a == "reboot") act = ACT_REBOOT;
  else if (a == "wifireset") act = ACT_WIFI_RESET;
  else if (a == "calibrate") act = ACT_CALIBRATE;
  else if (a == "nextview") act = ACT_NEXT_VIEW;
  else if (a == "tap") {  // as if the screen was touched there
    uiTap(constrain(server.arg("x").toInt(), 0, 319), constrain(server.arg("y").toInt(), 0, 239));
    server.send(200, "application/json", "{\"ok\":true}");
    return;
  } else if (a == "testsound") {
    soundChime(false);
    server.send(200, "application/json", "{\"ok\":true}");
    return;
  } else if (a == "factory") {
    // Every setting back to its default. Wi-Fi (kept by WiFiManager), touch
    // calibration and colour inversion belong to this board, so they stay.
    Settings d;
    settingsDefaults(d);
    lockData();
    d.calX0 = gCfg.calX0; d.calX1 = gCfg.calX1; d.calY0 = gCfg.calY0; d.calY1 = gCfg.calY1;
    d.invert = gCfg.invert;
    gCfg = d;
    unlockData();
    bool ok = settingsSave();
    server.send(200, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
    if (ok) gPendingAction = ACT_REBOOT;
    return;
  } else if (a == "refresh") {
    fetcherForceRefresh();
    server.send(200, "application/json", "{\"ok\":true}");
    return;
  }
  if (act == ACT_NONE) {
    server.send(400, "application/json", "{\"ok\":false}");
    return;
  }
  gPendingAction = act;
  server.send(200, "application/json", "{\"ok\":true}");
}

static void handleUpdateUpload() {
  if (!authed()) return;
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    Serial.printf("[ota] %s\n", up.filename.c_str());
    sUpdateOk = false;
    if (rollbackOnTrial()) return;  // the upload would overwrite the version to go back to
    fetcherPause(true);  // HTTPS requests during the upload crash the device
    sUpdateOk = Update.begin(UPDATE_SIZE_UNKNOWN);
    if (sUpdateOk) uiMessage("Updating", "Receiving firmware...", nullptr, "Do not power off");
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (sUpdateOk && Update.write(up.buf, up.currentSize) != up.currentSize) sUpdateOk = false;
  } else if (up.status == UPLOAD_FILE_END) {
    if (sUpdateOk) sUpdateOk = Update.end(true);
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    sUpdateOk = false;
    fetcherPause(false);
  }
}

static void handleUpdateDone() {
  if (!authed()) return;
  if (sUpdateOk) {
    server.send(200, "application/json", "{\"ok\":true}");
    gPendingAction = ACT_REBOOT;
  } else {
    fetcherPause(false);
    if (rollbackOnTrial()) {
      server.send(409, "application/json", "{\"ok\":false,\"error\":\"Still checking the last update - try again in a minute\"}");
      return;
    }
    server.send(500, "application/json", String("{\"ok\":false,\"error\":\"") + Update.errorString() + "\"}");
  }
}

void webBegin() {
  server.on("/", HTTP_GET, handleIndex);
  server.on("/api/config", HTTP_GET, handleGetConfig);
  server.on("/api/config", HTTP_POST, handlePostConfig);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/aircraft", HTTP_GET, handleAircraft);
  server.on("/api/action", HTTP_POST, handleAction);
  server.on("/api/screen", HTTP_GET, handleScreen);
  server.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  server.onNotFound([]() {
    // captive-portal style redirect for anything unknown
    server.sendHeader("Location", "/");
    server.send(302, "text/plain", "");
  });
  server.begin();
}

void webLoop() { server.handleClient(); }
