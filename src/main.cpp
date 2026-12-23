// SkyRadar - live flight radar for the ESP32 "Cheap Yellow Display".
//
// Boot: load settings -> display -> Wi-Fi (captive setup portal on first run)
//       -> mDNS + NTP -> settings web server -> fetch task.
// Loop: web server, touch, BOOT button, pending web actions, rendering.
#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WiFiManager.h>
#include "common.h"
#include "settings.h"
#include "fetcher.h"
#include "touch.h"
#include "ui.h"
#include "web.h"
#include "sound.h"
#include "rollback.h"

SemaphoreHandle_t gLock;
FlightState gFlights;
Weather gWeather;
DayStats gDay;
volatile uint32_t gCfgGen = 0;
volatile uint8_t gPendingAction = ACT_NONE;

static void idleWork() { webLoop(); }

static void startWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(gCfg.hostname);
  WiFiManager wm;
  wm.setHostname(gCfg.hostname);
  // A saved network that blips at power-on shouldn't strand the device in
  // setup mode: retry it a few times, and if the portal does open, give up
  // after 3 minutes and reboot to try the saved network again.
  bool haveSaved = wm.getWiFiIsSaved();
  wm.setConnectRetries(5);
  wm.setConnectTimeout(20);
  wm.setConfigPortalTimeout(haveSaved ? 180 : 900);
  wm.setTitle(FW_NAME);
  wm.setAPCallback([](WiFiManager* m) { uiWifiSetup(m->getConfigPortalSSID().c_str()); });

  char ap[24];
  uint64_t mac = ESP.getEfuseMac();
  snprintf(ap, sizeof(ap), "SkyRadar-%04X", (uint16_t)(mac >> 32));
  uiMessage(FW_NAME, "Connecting to Wi-Fi...", WiFi.SSID().length() ? WiFi.SSID().c_str() : nullptr);
  if (!wm.autoConnect(ap)) {
    uiMessage(FW_NAME, "Wi-Fi setup timed out", "Restarting...");
    delay(2000);
    ESP.restart();
  }
  WiFi.setSleep(false);  // snappier web server
  WiFi.setAutoReconnect(true);
}

static void handlePendingAction() {
  uint8_t act = gPendingAction;
  if (act == ACT_NONE) return;
  gPendingAction = ACT_NONE;
  // a restart asked for on the settings page is not a failed start
  if (act == ACT_REBOOT || act == ACT_WIFI_RESET) rollbackAccept();
  switch (act) {
    case ACT_REBOOT:
      uiMessage("Restarting", "See you in a moment");
      delay(800);  // let the HTTP response go out
      ESP.restart();
      break;
    case ACT_WIFI_RESET: {
      uiMessage("Wi-Fi reset", "Starting setup hotspot...");
      delay(800);
      WiFiManager wm;
      wm.resetSettings();
      ESP.restart();
      break;
    }
    case ACT_CALIBRATE:
      uiCalibrate(idleWork);
      break;
    case ACT_NEXT_VIEW:
      uiNextView();
      break;
  }
}

static void handleInput() {
  // touch: act on press-down, ignore until released
  static bool wasDown = false;
  static uint32_t lastTap = 0;
  int x, y;
  bool down = touchRead(x, y);
  if (down && !wasDown && millis() - lastTap > 150) {
    lastTap = millis();
    uiTap(x, y);
  }
  wasDown = down;

  // BOOT button (GPIO0) = next view
  static bool btnPrev = true;
  static uint32_t btnMs = 0;
  bool btn = digitalRead(PIN_BOOT_BTN);
  if (!btn && btnPrev && millis() - btnMs > 200) {
    btnMs = millis();
    uiNextView();
  }
  btnPrev = btn;
}

void setup() {
  Serial.begin(115200);
  Serial.printf("\n%s %s\n", FW_NAME, FW_VERSION);
  rollbackBegin();
  gLock = xSemaphoreCreateMutex();

  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  digitalWrite(PIN_LED_R, HIGH);  // LED is active low -> off
  digitalWrite(PIN_LED_G, HIGH);
  digitalWrite(PIN_LED_B, HIGH);
  pinMode(PIN_BOOT_BTN, INPUT_PULLUP);

  settingsLoad();
  uiBegin();
  touchBegin();
  soundBegin();
  uiMessage(FW_NAME, "Starting...", FW_VERSION);

  startWifi();

  if (MDNS.begin(gCfg.hostname)) MDNS.addService("http", "tcp", 80);
  configTzTime(gCfg.tz, "pool.ntp.org", "time.google.com");
  webBegin();
  fetcherBegin();
  uiResetView();
  uiShowAddress(15000);
  rollbackReady();
  Serial.printf("Settings page: http://%s  (http://%s.local)\n", WiFi.localIP().toString().c_str(), gCfg.hostname);
}

void loop() {
  webLoop();
  handleInput();
  handlePendingAction();
  settingsLoop();
  uiLoop();
  delay(2);
}
