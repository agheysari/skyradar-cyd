// The bootloader starts a newly uploaded version once, marked "pending". If the
// device restarts for any reason while it is still pending, the bootloader goes
// back to the previous version. So a crash needs no code here; this file
// decides when to accept the new version, and restarts if that takes too long.
#include "rollback.h"
#include "ui.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_ota_ops.h>

#ifndef TRIAL_LIMIT_MS
#define TRIAL_LIMIT_MS 300000UL  // not healthy by then: go back. Longer than the Wi-Fi retries and setup portal.
#endif
#define TRIAL_STEADY_MS 30000UL  // must stay healthy this long, which covers the first few fetches

static volatile bool sTrial = false, sReady = false;

// Arduino accepts a new version before setup() unless this returns true.
extern "C" bool verifyRollbackLater() { return true; }

// The settings page has to answer: without it no further update could be sent.
static bool pageAnswers() {
  WiFiClient c;
  if (!c.connect(WiFi.localIP(), 80, 3000)) return false;
  c.print("GET /api/status HTTP/1.0\r\n\r\n");
  c.setTimeout(3);  // seconds
  char b[9] = "";
  size_t n = c.readBytes(b, 7);
  c.stop();
  return n == 7 && !strncmp(b, "HTTP/1.", 7);  // a password prompt (401) is an answer too
}

static bool healthy() {
#if TEST_BAD_UPDATE == 2
  return false;
#endif
  return sReady && uiFrameUs() > 0 && WiFi.isConnected() && pageAnswers();
}

static void trialTask(void*) {
  uint32_t start = millis(), good = 0;
  while (sTrial) {
    vTaskDelay(pdMS_TO_TICKS(3000));
    uint32_t now = millis();
    if (!healthy()) good = 0;
    else if (!good) good = now | 1;
    else if (now - good >= TRIAL_STEADY_MS) rollbackAccept();
    if (sTrial && now - start >= TRIAL_LIMIT_MS) {
      Serial.println("[update] new version is not healthy, going back");
      ESP.restart();
    }
  }
  vTaskDelete(nullptr);
}

void rollbackBegin() {
  esp_ota_img_states_t st;
  sTrial = esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK &&
           st == ESP_OTA_IMG_PENDING_VERIFY;
#if TEST_BAD_UPDATE == 1
  // Crash at start-up. Gives up after 3 crashes, so a board that can't go back stays usable.
  RTC_NOINIT_ATTR static uint32_t magic, crashes;
  if (magic != 0x5AFE7E57) { magic = 0x5AFE7E57; crashes = 0; }
  if (crashes++ < 3) abort();
#endif
  if (sTrial) xTaskCreatePinnedToCore(trialTask, "trial", 4096, nullptr, 1, nullptr, 0);
}

void rollbackReady() { sReady = true; }

void rollbackAccept() {
  if (!sTrial) return;
  if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) sTrial = false;
}

bool rollbackOnTrial() { return sTrial; }

const char* rollbackState() {
  static const bool failed = esp_ota_get_last_invalid_partition() != nullptr;  // fixed until the next upload
  return sTrial ? "checking" : failed ? "failed" : "ok";
}
