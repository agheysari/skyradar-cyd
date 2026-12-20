// A soft two-tone "ding-dong" synthesised on the ESP32 DAC (GPIO26), which
// feeds the CYD's speaker amplifier. Plug an 8 ohm speaker into the 2-pin
// "SPEAK" connector. Runs in its own task so the display keeps animating.
#include "sound.h"
#include "settings.h"
#include <esp_timer.h>

#define PIN_SPEAKER 26
#define SAMPLE_US   50   // 20 kHz

static TaskHandle_t sTask = nullptr;
static int8_t sSine[64];

static void playNote(float freq, uint32_t ms, float amp) {
  uint32_t samples = ms * 1000 / SAMPLE_US;
  uint32_t phase = 0;
  uint32_t step = (uint32_t)(freq * 64.0f * 65536.0f * SAMPLE_US / 1e6f);  // 16.16 fixed point
  int64_t next = esp_timer_get_time();
  for (uint32_t i = 0; i < samples; i++) {
    float env = expf(-4.5f * i / samples);                      // bell-like decay
    float attack = i < 200 ? i / 200.0f : 1.0f;                 // avoid a click
    int v = 128 + (int)(sSine[(phase >> 16) & 63] * amp * env * attack);
    dacWrite(PIN_SPEAKER, constrain(v, 0, 255));
    phase += step;
    next += SAMPLE_US;
    while (esp_timer_get_time() < next) {}
  }
}

static void soundTask(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    float amp = gCfg.chimeVolume / 100.0f;
    dacWrite(PIN_SPEAKER, 128);
    playNote(1318.5f, 450, amp);  // E6
    playNote(1046.5f, 750, amp);  // C6
    dacWrite(PIN_SPEAKER, 128);
    dacDisable(PIN_SPEAKER);
  }
}

void soundBegin() {
  for (int i = 0; i < 64; i++) sSine[i] = (int8_t)(127 * sinf(i * 2 * PI / 64));
  xTaskCreatePinnedToCore(soundTask, "sound", 3072, nullptr, 1, &sTask, 0);
}

void soundChime(bool honourQuiet) {
  if (!sTask) return;
  if (honourQuiet && (!gCfg.chime || (gCfg.quietHours && nowInHours(gCfg.quietFrom, gCfg.quietTo)))) return;
  xTaskNotifyGive(sTask);
}
