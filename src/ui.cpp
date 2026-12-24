// SkyRadar screens, laid out for the CYD's 2.8" 320x240 panel in landscape.
//
//  RADAR     240x240 scope (rings, sweep, altitude-coloured aircraft, trails,
//            1-minute heading vectors) + 80px side panel (zoom -/+, selected or
//            nearest flight, VIEW button, settings address)
//  OVERHEAD  full-screen card for aircraft inside the overhead radius
//  LIST      nearest aircraft table
//  INFO      settings URL, network and feed status
//
// Everything is drawn into one 320x240 8-bit sprite and pushed in one go, so
// there is no flicker. If the sprite can't be allocated we draw directly.
#include "ui.h"
#include "common.h"
#include "settings.h"
#include "fetcher.h"
#include "lookup.h"
#include "geo.h"
#include "touch.h"
#include "sound.h"
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <time.h>

static TFT_eSPI tft;
static TFT_eSprite spr(&tft);
static bool sSprOk = false;

// The frame is drawn in 320x30 strips through two 19 KB 16-bit buffers: while
// one strip is being sent to the panel by DMA the next is drawn into the
// other, so drawing and the SPI transfer overlap. (A full-screen buffer would
// leave too little heap for TLS connections.)
// fn(g) draws the whole screen in screen coordinates and is called once per
// strip; the viewport offset makes each call land in the right strip.
static const int STRIP_H = 30;
static TFT_eSprite spr2(&tft);
static bool sDma = false;      // second buffer + DMA available
static uint32_t sFrameUs = 0, sPushUs = 0;  // last frame's total time, and time spent waiting for the panel
// rows of the strip being drawn: drawing code skips work that can't land in it
static int sStripY0 = 0, sStripY1 = 240;
static uint32_t sFrameNo = 0;  // per-frame caches are rebuilt when this changes
static inline bool inStrip(int y0, int y1) { return y1 >= sStripY0 && y0 < sStripY1; }

// Corrects for the panel, on a finished strip of byte-swapped pixels just before
// it is sent (ADR-0015). k is the strength: above 0, middle shades get a little
// darker and colours move away from grey; below 0, the opposite. warm above 0
// takes out blue, below 0 red, and either way a little green.
static bool sSt7789 = false;  // an ST7789 that uiBegin() found and set up

static uint16_t correctPixel(uint16_t px, int k, int warm) {
  uint16_t v = __builtin_bswap16(px);
  int c[3] = {(v >> 11) * 255 / 31, ((v >> 5) & 63) * 255 / 63, (v & 31) * 255 / 31};
  int lo = min(c[0], min(c[1], c[2])), hi = max(c[0], max(c[1], c[2]));
  for (int& x : c) x -= x * (255 - x) / 255 * k / 300;
  if (hi - lo > 12) {  // less than this is a grey, give or take rounding
    int lum = (c[0] * 77 + c[1] * 150 + c[2] * 29) >> 8;
    lo = min(c[0], min(c[1], c[2]));
    int gain = min(k * 256 / 120, lo * 256 / max(lum - lo, 1));  // stop at fully saturated: the hue stays
    for (int& x : c) x = constrain(x + (x - lum) * gain / 256, 0, 255);
  }
  c[1] -= c[1] * abs(warm) / 1000;
  if (warm > 0) c[2] -= c[2] * warm / 200;
  else c[0] += c[0] * warm / 200;
  return __builtin_bswap16(((c[0] * 31 + 127) / 255) << 11 | ((c[1] * 63 + 127) / 255) << 5 | ((c[2] * 31 + 127) / 255));
}

static void IRAM_ATTR correctStrip(uint16_t* p, int n, int k, int warm) {
  // A screen has few different colours, so results are kept, one per slot.
  // All zeros is a valid start: black stays black.
  static struct { uint16_t in, out; } cache[512];
  static int cacheK = 0, cacheWarm = 0;
  if (k != cacheK || warm != cacheWarm) {
    memset(cache, 0, sizeof(cache));
    cacheK = k;
    cacheWarm = warm;
  }
  auto look = [&](uint16_t px) {
    auto& e = cache[(px ^ px >> 7) & 511];
    if (e.in != px) {
      e.in = px;
      e.out = correctPixel(px, k, warm);
    }
    return e.out;
  };
  // two pixels at a time: neighbours are mostly the same colours
  uint32_t last = 0, out = 0;
  for (uint32_t *w = (uint32_t*)p, *end = w + n / 2; w < end; w++) {
    uint32_t v = *w;
    if (v != last) {
      last = v;
      out = look(v & 0xFFFF) | (uint32_t)look(v >> 16) << 16;
    }
    if (v) *w = out;
  }
}

template <typename F>
static void frame(F fn) {
  if (!sSprOk) {
    sStripY0 = 0;
    sStripY1 = 240;
    fn((TFT_eSPI&)tft);
    return;
  }
  uint32_t t0 = micros(), wait = 0;
  // 50 on both sliders is the standard: a mild correction on an ST7789, which
  // looks a little pale and bluish, and no change on others
  const int k = gCfg.colorStrength - 50 + (sSt7789 ? 25 : 0);
  const int warm = (gCfg.warmth - 50) * 8 / 5 + (sSt7789 ? 20 : 0);
  sFrameNo++;
  if (sDma) tft.startWrite();
  for (int y = 0, n = 0; y < 240; y += STRIP_H, n++) {
    TFT_eSprite& s = (sDma && (n & 1)) ? spr2 : spr;
    sStripY0 = y;
    sStripY1 = y + STRIP_H;
    s.setViewport(0, -y, 320, 240, true);
    fn((TFT_eSPI&)s);
    s.resetViewport();
    if (k || warm) correctStrip((uint16_t*)s.getPointer(), 320 * STRIP_H, k, warm);
    uint32_t p = micros();
    // the sprite already holds byte-swapped pixels; pushImageDMA first waits
    // for the previous strip, whose buffer is the one drawn into next
    if (sDma) tft.pushImageDMA(0, y, 320, STRIP_H, (uint16_t*)s.getPointer());
    else s.pushSprite(0, y);
    wait += micros() - p;
  }
  if (sDma) {
    uint32_t p = micros();
    tft.dmaWait();
    tft.endWrite();
    wait += micros() - p;
  }
  sStripY0 = 0;
  sStripY1 = 240;
  sFrameUs = micros() - t0;
  sPushUs = wait;
}

// ---- palette ----
static constexpr uint16_t RGB(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}
// Colour themes, as 0xRRGGBB. C_RED (emergencies) is the same in all of them.
// Keep in step with THEMES in web/index.html (the settings page previews).
struct Theme {
  uint32_t scope;  // sweep beam; the trailing wedge fades from it (towards glow) into bg
  uint32_t bg, ring, ringDim, gridTxt, panel, btn, head, text, dim, acc, sel, rowSel, rowAlt;
  bool mono;       // aircraft drawn in the theme colour instead of by altitude
  uint32_t glow;   // afterglow colour of the wedge; 0 = same as the beam
  bool flat;       // no filled panels: header, side panel, buttons and tiles are outlined on bg
};
static const Theme THEMES[] = {
  // Military green: monochrome phosphor, olive panels
  {0x6CFF6C, 0x000000, 0x2F6B2F, 0x163316, 0x6FBF6F, 0x10160C, 0x27321D, 0x10160C, 0x9CF29C, 0x5E8A5E,
   0xD4BE5C, 0xE6FFE6, 0x27321D, 0x070B05, true},
  // Amber
  {0xFFB347, 0x000000, 0x8A5A00, 0x3F2A00, 0xE0A040, 0x171007, 0x33240F, 0x171007, 0xFFD8A0, 0xA88660,
   0xFFC24D, 0xFFFFFF, 0x33240F, 0x0D0904, false},
  // Arctic blue
  {0x5AB4E0, 0x000000, 0x2A5F80, 0x15304A, 0x7FB2D6, 0x101820, 0x22344A, 0x101820, 0xE6EEF5, 0x8597A8,
   0xE8C547, 0xFFFFFF, 0x22344A, 0x080D12, false},
  // High contrast
  {0xFFFFFF, 0x000000, 0xBFBFBF, 0x5A5A5A, 0xFFFFFF, 0x1A1A1A, 0x404040, 0x1A1A1A, 0xFFFFFF, 0xD0D0D0,
   0xFFFF00, 0x00FFFF, 0x404040, 0x0D0D0D, false},
  // Night red: the original colours
  {0xFF0000, 0x000000, 0x920000, 0x490000, 0xB60000, 0x240000, 0x6D0000, 0x240000, 0xDB2400, 0x920000,
   0xFF6D00, 0xFF6D00, 0x490000, 0x240000, true},
  // Midnight
  {0x9F8CE0, 0x000000, 0x4E4790, 0x221F44, 0x9890D0, 0x141228, 0x2A2652, 0x141228, 0xECEAF8, 0x938FB8,
   0x6FD6E8, 0xFFFFFF, 0x2A2652, 0x0A0916, false},
  // Vintage CRT: high-contrast green CRT - pure green beam on black, outlines instead of panels
  {0x00FF00, 0x000000, 0x009200, 0x004900, 0x00DB00, 0x000000, 0x000000, 0x000000, 0x00FF00, 0x00B400,
   0x9CFF9C, 0xFFFFFF, 0x000000, 0x000000, true, 0, true},
  // Aurora: green aurora melting into violet over dark spruce, lilac highlights
  {0x3CFFA0, 0x03110D, 0x1F7A5C, 0x0E3A2C, 0x6FE3B8, 0x0A1E19, 0x164036, 0x0A1E19, 0xEFFFF8, 0x8DB5A8,
   0xC49BFF, 0xFFE66D, 0x164036, 0x061410, false, 0x8E6CFF},
  // Sunset: gold beam melting into coral red over dark ember brown
  {0xFFB347, 0x1A0905, 0x8A3A1E, 0x3F1A0D, 0xFFB07A, 0x26100A, 0x4A2214, 0x2E130B, 0xFFF1E6, 0xC49A86,
   0xFFD166, 0xFFFFFF, 0x4A2214, 0x120604, false, 0xFF4E50},
  // Ocean: teal beam melting into deep blue, coral highlights
  {0x2DE2C9, 0x031420, 0x1E6F8C, 0x0E3446, 0x6FD8E8, 0x082233, 0x124A63, 0x0A2B40, 0xEAFBFF, 0x8FB4C4,
   0xFF7F66, 0xFFD166, 0x124A63, 0x051A28, false, 0x2F7DE1},
  // Synthwave: hot pink beam melting into cyan on dark violet
  {0xFF3EA5, 0x0E0520, 0x7B2CBF, 0x3A1466, 0xFF79C6, 0x1A0B33, 0x3D1A6E, 0x24104A, 0xF8F0FF, 0xA99BC9,
   0x2DE2FF, 0xFFE14D, 0x3D1A6E, 0x12072A, false, 0x2DE2FF},
  // Spectrum (black background): blue beam melting into violet, amber and pink highlights
  {0x3A86FF, 0x000000, 0x2F5FB3, 0x15294D, 0x8EC5FF, 0x141414, 0x2C2C2C, 0x141414, 0xFFFFFF, 0xA0A0A0,
   0xFFB703, 0xFF006E, 0x2C2C2C, 0x0A0A0A, false, 0x8338EC},
  // Neon (black background): green beam melting into cyan, magenta rings, yellow highlights
  {0x39FF14, 0x000000, 0xC026D3, 0x4A0F52, 0xFF6BE6, 0x121212, 0x262626, 0x121212, 0xFFFFFF, 0x9E9E9E,
   0xFFE600, 0x00E5FF, 0x262626, 0x080808, false, 0x00E5FF},
  // Ember (black background): yellow beam melting into red, cyan highlights
  {0xFFD60A, 0x000000, 0x8A5A2B, 0x3D2814, 0xFFB45C, 0x161616, 0x303030, 0x161616, 0xF5F5F5, 0x9A9A9A,
   0x4CC9F0, 0xFFFFFF, 0x303030, 0x0B0B0B, false, 0xE63946},
  // Graphite: neutral greys, orange highlights
  {0xE0E0E0, 0x000000, 0x6B6B6B, 0x303030, 0xB0B0B0, 0x171717, 0x333333, 0x171717, 0xFFFFFF, 0x9A9A9A,
   0xFF9F1C, 0xFFD60A, 0x333333, 0x0B0B0B, false, 0},
  // Teal
  {0x2EC4B6, 0x000000, 0x1B7F76, 0x0B3B37, 0x5FD9CC, 0x0A1C1A, 0x163B37, 0x0A1C1A, 0xECFFFC, 0x86ADA8,
   0xFFBF69, 0xFFFFFF, 0x163B37, 0x061210, false, 0},
  // Crimson
  {0xFF4D6D, 0x000000, 0x8C1C34, 0x3F0C18, 0xFF8FA3, 0x1C0A0F, 0x3D1520, 0x1C0A0F, 0xFFF0F3, 0xB58A94,
   0xFFD166, 0xFFFFFF, 0x3D1520, 0x10060A, false, 0},
  // Sand: desert khaki
  {0xE9C46A, 0x000000, 0x8A7540, 0x3E341C, 0xE9D8A6, 0x1A160C, 0x3A3220, 0x1A160C, 0xFFF8E7, 0xB3A888,
   0xF4A261, 0xFFFFFF, 0x3A3220, 0x0F0D07, false, 0},
};
static const uint8_t THEME_COUNT = sizeof(THEMES) / sizeof(THEMES[0]);
static const uint8_t THEME_NIGHT = 4;

static constexpr uint16_t hexc(uint32_t c) { return RGB(c >> 16, (c >> 8) & 0xFF, c & 0xFF); }
// blend from a to b, t = 0..255
static uint32_t mix24(uint32_t a, uint32_t b, int t) {
  uint32_t o = 0;
  for (int s = 0; s <= 16; s += 8) {
    int x = (a >> s) & 0xFF, y = (b >> s) & 0xFF;
    o |= (uint32_t)(x + (y - x) * t / 255) << s;
  }
  return o;
}
static uint16_t mix(uint32_t a, uint32_t b, int t) {
  auto ch = [&](int s) { return (int)((a >> s) & 0xFF) + ((((int)((b >> s) & 0xFF)) - (int)((a >> s) & 0xFF)) * t) / 255; };
  return RGB(ch(16), ch(8), ch(0));
}

static const Theme* sTheme = &THEMES[0];
static uint16_t C_BG, C_RING, C_RING_DIM, C_GRIDTXT, C_PANEL, C_BTN, C_HEAD, C_TEXT, C_DIM, C_ACC, C_SEL, C_ROWSEL,
    C_ROWALT;
static constexpr uint16_t C_RED = RGB(255, 36, 0);

static void applyTheme(uint8_t id) {
  sTheme = &THEMES[id < THEME_COUNT ? id : 0];
  const Theme& t = *sTheme;
  C_BG = hexc(t.bg); C_RING = hexc(t.ring); C_RING_DIM = hexc(t.ringDim); C_GRIDTXT = hexc(t.gridTxt);
  C_PANEL = hexc(t.panel); C_BTN = hexc(t.btn); C_HEAD = hexc(t.head); C_TEXT = hexc(t.text); C_DIM = hexc(t.dim);
  C_ACC = hexc(t.acc); C_SEL = hexc(t.sel); C_ROWSEL = hexc(t.rowSel); C_ROWALT = hexc(t.rowAlt);
}

// ---- UI state ----
static uint8_t sView = VIEW_RADAR;
static bool sDetail = false;          // Details page for the selected aircraft
static char sSelHex[7] = "";
static uint8_t sOverIdx = 0;
static char sOverHex[7] = "";         // aircraft kept on the Overhead card; empty = the nearest
static uint32_t sLastTouchMs = 0, sLastCycleMs = 0;
static bool sAutoSwitched = false;    // Overhead was opened by an arrival, not by the user
static uint32_t sAutoSince = 0;       // start of the current stay after an automatic switch
static uint32_t sGoneSince = 0;       // Details: when its aircraft went missing, 0 = still there
static uint8_t sPrevView = VIEW_RADAR;
static int sPrevOverheadCount = 0;
static const int OVER_MAX = 12;       // aircraft handled as overhead at once
static char sPrevOverHex[OVER_MAX][7];
static uint32_t sOverlayUntil = 0;
static uint32_t sLastFrame = 0;
static uint8_t sCurBrightness = 0;
static char sIp[20] = "0.0.0.0";
static bool sMask = false;            // drawing a screenshot: leave out network details and coordinates

// list view row -> aircraft hex, filled while rendering
static char sRowHex[9][7];

// =====================================================================
// helpers
// =====================================================================

static uint16_t hsv(float h, float s, float v) {
  h = fmodf(h, 360.0f);
  float c = v * s, x = c * (1 - fabsf(fmodf(h / 60.0f, 2) - 1)), m = v - c;
  float r, g, b;
  if (h < 60) { r = c; g = x; b = 0; }
  else if (h < 120) { r = x; g = c; b = 0; }
  else if (h < 180) { r = 0; g = c; b = x; }
  else if (h < 240) { r = 0; g = x; b = c; }
  else if (h < 300) { r = x; g = 0; b = c; }
  else { r = c; g = 0; b = x; }
  return RGB((r + m) * 255, (g + m) * 255, (b + m) * 255);
}

static bool isEmergency(const Aircraft& a) {
  return !strcmp(a.squawk, "7500") || !strcmp(a.squawk, "7600") || !strcmp(a.squawk, "7700");
}

// orange (low) -> yellow -> green -> cyan -> blue -> magenta (40,000 ft+)
static uint16_t altColor(const Aircraft& a) {
  if (isEmergency(a)) return C_RED;
  if (sTheme->mono) return a.onGround ? C_DIM : C_TEXT;  // keep night vision: no rainbow
  if (a.onGround) return RGB(146, 146, 146);
  if (!a.hasAlt) return RGB(219, 219, 219);
  float t = constrain(a.altFt / 40000.0f, 0.0f, 1.0f);
  return hsv(25 + t * 275, 1.0f, 1.0f);
}

static const int LEVEL_FPM = 300;  // vertical rates up to this count as level flight

static uint16_t dimColor(uint16_t c) { return (c >> 1) & 0x7BEF; }

// Filled triangle that only visits the rows of the strip being drawn.
static void triStrip(TFT_eSPI& g, int x0, int y0, int x1, int y1, int x2, int y2, uint16_t col) {
  if (y0 > y1) { std::swap(y0, y1); std::swap(x0, x1); }
  if (y1 > y2) { std::swap(y1, y2); std::swap(x1, x2); }
  if (y0 > y1) { std::swap(y0, y1); std::swap(x0, x1); }
  int ya = max(y0, sStripY0), yb = min(y2, sStripY1 - 1);
  for (int y = ya; y <= yb; y++) {
    int xa = y2 == y0 ? x0 : x0 + (x2 - x0) * (y - y0) / (y2 - y0);
    int xb;
    if (y < y1) xb = x0 + (x1 - x0) * (y - y0) / (y1 - y0);
    else xb = y2 == y1 ? x1 : x1 + (x2 - x1) * (y - y1) / (y2 - y1);
    if (xa > xb) std::swap(xa, xb);
    g.drawFastHLine(xa, y, xb - xa + 1, col);
  }
}

static bool climbsOrSinks(const Aircraft& a) { return a.hasVrate && !a.onGround && abs(a.vrateFpm) > LEVEL_FPM; }

// Up triangle = climbing, down triangle = descending, bar = level. 9x9 px around (cx, cy).
// Nothing on the ground or without a vertical rate. The radar panel leaves out the bar.
static void trendIcon(TFT_eSPI& g, int cx, int cy, const Aircraft& a, uint16_t col) {
  if (!gCfg.trendIcons || !a.hasVrate || a.onGround || !inStrip(cy - 4, cy + 4)) return;
  if (!climbsOrSinks(a)) g.fillRect(cx - 4, cy - 1, 9, 3, col);
  else if (a.vrateFpm > 0) triStrip(g, cx - 4, cy + 4, cx + 4, cy + 4, cx, cy - 4, col);
  else triStrip(g, cx - 4, cy - 4, cx + 4, cy - 4, cx, cy + 4, col);
}

// Circle outline that only visits the rows of the strip being drawn
// (drawCircle walks every pixel of the circle on every strip).
static void ring(TFT_eSPI& g, int cx, int cy, int r, uint16_t col) {
  int y0 = max(cy - r, sStripY0), y1 = min(cy + r, sStripY1 - 1);
  for (int y = y0; y <= y1; y++) {
    int dy = abs(y - cy);
    int xo = (int)lroundf(sqrtf((float)(r * r - dy * dy)));
    // the row nearer the horizontal axis sets how far this row's arc extends inward/outward
    int xi = dy ? (int)lroundf(sqrtf((float)(r * r - (dy - 1) * (dy - 1)))) - 1 : xo;
    if (xi < xo) xi = xo;
    g.drawFastHLine(cx + xo, y, xi - xo + 1, col);
    g.drawFastHLine(cx - xi, y, xi - xo + 1, col);
  }
}

static int fontH(uint8_t font) { return font == 1 ? 8 : font == 2 ? 16 : font == 4 ? 26 : 48; }

static void text(TFT_eSPI& g, const char* s, int x, int y, uint16_t col, uint8_t font, uint8_t datum = TL_DATUM) {
  int h = fontH(font);
  if (!inStrip(y - h, y + h)) return;  // can't reach the strip being drawn, whatever the datum
  g.setTextFont(font);
  g.setTextColor(col);
  g.setTextDatum(datum);
  g.drawString(s, x, y);
}

static void ftext(TFT_eSPI& g, const char* s, int x, int y, uint16_t col, const GFXfont* f, uint8_t datum = TL_DATUM) {
  if (!inStrip(y - 40, y + 40)) return;
  g.setFreeFont(f);
  g.setTextColor(col);
  g.setTextDatum(datum);
  g.drawString(s, x, y);
  g.setTextFont(1);
}

// Shorten s (in place) until it fits maxW pixels with the current font.
static void fitText(TFT_eSPI& g, char* s, int maxW) {
  size_t l = strlen(s);
  if (g.textWidth(s) <= maxW) return;
  while (l > 1) {
    s[--l] = 0;
    s[l - 1] = '.';
    if (g.textWidth(s) <= maxW) return;
  }
}

static void textFit(TFT_eSPI& g, const char* s, int x, int y, int maxW, uint16_t col, uint8_t font,
                    uint8_t datum = TL_DATUM) {
  int h = fontH(font);
  if (!inStrip(y - h, y + h)) return;
  char b[64];
  strlcpy(b, s, sizeof(b));
  g.setTextFont(font);
  fitText(g, b, maxW);
  text(g, b, x, y, col, font, datum);
}

static void button(TFT_eSPI& g, int x, int y, int w, int h, const char* label, uint8_t font) {
  if (!inStrip(y, y + h)) return;
  if (sTheme->flat) g.drawRoundRect(x, y, w, h, 4, C_RING);
  else g.fillRoundRect(x, y, w, h, 4, C_BTN);
  text(g, label, x + w / 2, y + h / 2 + 1, C_TEXT, font, MC_DATUM);
}

static bool clockStr(char* b, size_t n) {
  static time_t last = 0;
  static char cache[8] = "--:--";
  time_t now = time(nullptr);
  if (now < 1700000000) {
    strlcpy(b, "--:--", n);
    return false;
  }
  if (now != last) {  // formatted once a second, not once per strip
    last = now;
    struct tm t;
    localtime_r(&now, &t);
    strftime(cache, sizeof(cache), "%H:%M", &t);
  }
  strlcpy(b, cache, n);
  return true;
}

// Day and month, e.g. "23 Dec"; empty until the clock is set.
static const char* dateStr() {
  static time_t last = 0;
  static char cache[12] = "";
  time_t now = time(nullptr);
  if (now >= 1700000000 && now != last) {
    last = now;
    struct tm t;
    localtime_r(&now, &t);
    char mon[6];
    strftime(mon, sizeof(mon), "%b", &t);
    snprintf(cache, sizeof(cache), "%d %s", t.tm_mday, mon);
  }
  return cache;
}

static void fmtAlt(char* b, size_t n, const Aircraft& a, bool unit) {
  if (a.onGround) { strlcpy(b, "GND", n); return; }
  if (!a.hasAlt) { strlcpy(b, "---", n); return; }
  long v = gCfg.altUnit == AU_M ? lroundf(a.altFt * 0.3048f) : a.altFt;
  snprintf(b, n, unit ? "%ld %s" : "%ld", v, altUnitStr(gCfg.altUnit));
}

static void fmtSpd(char* b, size_t n, float kt, bool unit) {
  if (isnan(kt)) { strlcpy(b, "---", n); return; }
  float v = gCfg.spdUnit == SU_KMH ? kt * 1.852f : gCfg.spdUnit == SU_MPH ? kt * 1.150779f : kt;
  snprintf(b, n, unit ? "%d %s" : "%d", (int)lroundf(v), spdUnitStr(gCfg.spdUnit));
}

static void fmtDist(char* b, size_t n, float nm, bool unit) {
  float v = fromNm(nm, gCfg.distUnit);
  const char* f = v < 10 ? (unit ? "%.1f %s" : "%.1f") : (unit ? "%.0f %s" : "%.0f");
  snprintf(b, n, f, v, distUnitStr(gCfg.distUnit));
}

static const char* callsignOf(const Aircraft& a) {
  return a.flight[0] ? a.flight : a.reg[0] ? a.reg : a.hex;
}

static const char* airlineOf(const Aircraft& a, const EnrichInfo* e) {
  if (e && e->airline[0]) return e->airline;
  const char* n = airlineByCallsign(a.flight);
  if (n) return n;
  if (e && e->owner[0]) return e->owner;
  return nullptr;
}

static const char* icaoTypeOf(const Aircraft& a, const EnrichInfo* e) {
  if (a.type[0]) return a.type;
  if (e && e->icaoType[0]) return e->icaoType;
  return "";
}

static void typeNameOf(const Aircraft& a, const EnrichInfo* e, char* b, size_t n) {
  const char* t = typeName(icaoTypeOf(a, e));
  if (t) { strlcpy(b, t, n); return; }
  if (a.desc[0]) { strlcpy(b, a.desc, n); return; }
  if (e && e->model[0]) { snprintf(b, n, "%s %s", e->manufacturer, e->model); return; }
  strlcpy(b, icaoTypeOf(a, e)[0] ? icaoTypeOf(a, e) : "Unknown type", n);
}

static const char* regOf(const Aircraft& a, const EnrichInfo* e) {
  if (a.reg[0]) return a.reg;
  if (e && e->reg[0]) return e->reg;
  return "";
}

static int findHex(const char* hex) {
  if (!hex[0]) return -1;
  for (int i = 0; i < gFlights.count; i++)
    if (!strcmp(gFlights.ac[i].hex, hex)) return i;
  return -1;
}

// indices of aircraft currently "overhead" (airborne, inside radius/ceiling)
static int overheadList(int* out, int maxN) {
  float r = overheadRadiusNm(gCfg);
  int n = 0;
  for (int i = 0; i < gFlights.count && n < maxN; i++) {
    const Aircraft& a = gFlights.ac[i];
    if (a.distNm > r) break;  // sorted by distance
    if (a.onGround) continue;
    if (gCfg.overheadMaxAltFt > 0 && a.hasAlt && a.altFt > gCfg.overheadMaxAltFt) continue;
    out[n++] = i;
  }
  return n;
}

static uint8_t mainView() {
  return (gCfg.viewMask & (1 << gCfg.startView)) ? gCfg.startView : __builtin_ctz(gCfg.viewMask);
}

// back: draw a back arrow before the title. anyTap (Details): a tap anywhere
// goes back, so say that instead of showing the screen dots.
static const int BACK_W = 110;  // tap width of the arrow and title
static void header(TFT_eSPI& g, const char* title, const char* extra, bool back = false, bool anyTap = false) {
  g.fillRect(0, 0, 320, 24, C_HEAD);
  if (sTheme->flat) g.drawFastHLine(0, 24, 320, C_RING);
  int tx = 6;
  if (back) {
    g.fillTriangle(13, 6, 13, 18, 5, 12, C_ACC);
    tx = 20;
  }
  text(g, title, tx, 4, C_TEXT, 2);
  if (extra) text(g, extra, tx + g.textWidth(title, 2) + 8, 4, C_ACC, 2);
  char clk[8];
  clockStr(clk, sizeof(clk));
  text(g, clk, 160, 4, C_TEXT, 2, TC_DATUM);
  if (anyTap) {
    text(g, "tap to go back", 316, 8, C_DIM, 1, TR_DATUM);
    return;
  }
  // one dot per screen in the cycle, the current one filled: tap the header for the next
  int n = __builtin_popcount(gCfg.viewMask & ((1 << VIEW_COUNT) - 1));
  int x = 308 - (n - 1) * 11;
  for (int v = 0; v < VIEW_COUNT; v++) {
    if (!(gCfg.viewMask & (1 << v))) continue;
    if (v == sView) g.fillCircle(x, 12, 3, C_ACC);
    else g.drawCircle(x, 12, 3, C_DIM);
    x += 11;
  }
}

// =====================================================================
// RADAR
// =====================================================================

static const int RCX = 120, RCY = 120, RR = 114;

static void drawPlane(TFT_eSPI& g, int x, int y, float trk, uint16_t col, bool ground) {
  if (ground) { g.fillRect(x - 2, y - 2, 5, 5, col); return; }
  if (isnan(trk)) { g.fillCircle(x, y, 3, col); return; }
  float r = trk * DEG2RAD, s = sinf(r), c = cosf(r);
  auto P = [&](float px, float py, int& ox, int& oy) {
    ox = x + (int)lroundf(px * c - py * s);
    oy = y + (int)lroundf(px * s + py * c);
  };
  int nx, ny, lx, ly, rx, ry, tx, ty;
  P(0, -7, nx, ny);
  P(-6, 5, lx, ly);
  P(6, 5, rx, ry);
  P(0, 2, tx, ty);
  g.fillTriangle(nx, ny, lx, ly, tx, ty, col);
  g.fillTriangle(nx, ny, rx, ry, tx, ty, col);
}

static void radarScope(TFT_eSPI& g) {
  const Settings& c = gCfg;
  // sweep: a fading wedge trailing the beam
  if (c.sweep) {
    // beam angle, worked out once per frame; each time it passes north the
    // fetcher is asked for fresh data (it decides whether a refresh is due)
    static uint32_t angFrame = 0;
    static float a0 = 0;
    if (angFrame != sFrameNo) {
      angFrame = sFrameNo;
      uint32_t turnMs = (c.sweepSec ? c.sweepSec : fetcherIntervalSec()) * 1000UL;
      if (turnMs < 1000) turnMs = 1000;
      float a = (millis() % turnMs) * 360.0f / turnMs;
      if (a < a0) fetcherSweepNorth();
      fetcherSweepAlive();
      a0 = a;
    }
    for (int k = 23; k >= 0; k--) {
      float a1 = (a0 - k * 1.5f) * DEG2RAD, a2 = (a0 - (k - 1) * 1.5f) * DEG2RAD;
      // beam at full strength, then a quadratic fade to the background
      int f = (23 - k) * (23 - k) * 110 / (23 * 23);
      uint32_t tint = sTheme->glow ? mix24(sTheme->scope, sTheme->glow, min(255, k * 40)) : sTheme->scope;
      uint16_t col = k == 0 ? hexc(sTheme->scope) : mix(sTheme->bg, tint, f);
      int y1 = RCY - RR * cosf(a1), y2 = RCY - RR * cosf(a2);
      if (!inStrip(min(RCY, min(y1, y2)), max(RCY, max(y1, y2)))) continue;
      triStrip(g, RCX, RCY, RCX + RR * sinf(a1), y1, RCX + RR * sinf(a2), y2, col);
    }
  }
  for (int i = 1; i <= 4; i++) ring(g, RCX, RCY, RR * i / 4, i == 4 ? C_RING : C_RING_DIM);
  g.drawFastHLine(RCX - RR, RCY, 2 * RR, C_RING_DIM);
  g.drawFastVLine(RCX, RCY - RR, 2 * RR, C_RING_DIM);
  for (int d = 0; d < 360; d += 30) {
    float r = d * DEG2RAD;
    g.drawLine(RCX + (RR - 5) * sinf(r), RCY - (RR - 5) * cosf(r), RCX + RR * sinf(r), RCY - RR * cosf(r), C_RING);
  }
  if (c.radarShow & RS_COMPASS) {
    text(g, "N", RCX, RCY - RR + 7, C_GRIDTXT, 1, TC_DATUM);
    text(g, "E", RCX + RR - 7, RCY, C_GRIDTXT, 1, MR_DATUM);
    text(g, "S", RCX, RCY + RR - 7, C_GRIDTXT, 1, BC_DATUM);
    text(g, "W", RCX - RR + 7, RCY, C_GRIDTXT, 1, ML_DATUM);
  }
  if (!(c.radarShow & RS_RING_LABELS)) return;
  // ring distances along the 135 deg radial
  float rng = rangePreset(c.distUnit, c.rangeIdx);
  for (int i = 2; i <= 4; i += 2) {
    char b[12];
    float v = rng * i / 4;
    snprintf(b, sizeof(b), v < 10 && v != (int)v ? "%.1f" : "%.0f", v);
    int r = RR * i / 4;
    text(g, b, RCX + r * 0.707f + 2, RCY + r * 0.707f - 2, C_GRIDTXT, 1, TL_DATUM);
  }
}

static void radarAircraft(TFT_eSPI& g) {
  const Settings& c = gCfg;
  float scale = RR / radarRangeNm(c);
  // screen positions are worked out once per frame, not once per strip
  static uint32_t cacheFrame = 0;
  static int16_t sx[MAX_AIRCRAFT], sy[MAX_AIRCRAFT], tx[MAX_AIRCRAFT][TRAIL_LEN], ty[MAX_AIRCRAFT][TRAIL_LEN];
  static int16_t ymin[MAX_AIRCRAFT], ymax[MAX_AIRCRAFT];  // everything drawn for the aircraft
  static bool vis[MAX_AIRCRAFT];
  static int sel = -1;
  if (cacheFrame != sFrameNo) {
    cacheFrame = sFrameNo;
    sel = findHex(sSelHex);
    for (int i = 0; i < gFlights.count; i++) {
      const Aircraft& a = gFlights.ac[i];
      float e, n;
      offsetNm(c.lat, c.lon, a.lat, a.lon, e, n);
      int x = RCX + (int)lroundf(e * scale), y = RCY - (int)lroundf(n * scale);
      sx[i] = x;
      sy[i] = y;
      vis[i] = (x - RCX) * (x - RCX) + (y - RCY) * (y - RCY) <= (RR + 3) * (RR + 3);
      ymin[i] = y - 12;
      ymax[i] = y + 12;
      if (!vis[i]) continue;
      if (c.trails) {
        for (int k = 0; k < a.trailLen; k++) {
          float te, tn;
          offsetNm(c.lat, c.lon, a.trailLat[k], a.trailLon[k], te, tn);
          tx[i][k] = RCX + (int)lroundf(te * scale);
          ty[i][k] = RCY - (int)lroundf(tn * scale);
          ymin[i] = min<int>(ymin[i], ty[i][k]);
          ymax[i] = max<int>(ymax[i], ty[i][k]);
        }
      }
      if (c.vectors && !isnan(a.track) && !isnan(a.gsKt)) {
        int vy = y - (int)(a.gsKt / 60.0f * scale * cosf(a.track * DEG2RAD));
        ymin[i] = min<int>(ymin[i], vy);
        ymax[i] = max<int>(ymax[i], vy);
      }
    }
  }
  for (int i = gFlights.count - 1; i >= 0; i--) {  // farthest first, nearest on top
    if (!vis[i] || !inStrip(ymin[i], ymax[i])) continue;
    const Aircraft& a = gFlights.ac[i];
    int x = sx[i], y = sy[i];
    uint16_t col = altColor(a);

    if (c.trails && a.trailLen > 1) {
      for (int k = 1; k < a.trailLen; k++) {
        int py = ty[i][k - 1], qy = ty[i][k];
        if (inStrip(min(py, qy), max(py, qy)))
          g.drawLine(tx[i][k - 1], py, tx[i][k], qy, i == sel ? col : dimColor(col));
      }
    }
    if (c.vectors && !a.onGround && !isnan(a.track) && !isnan(a.gsKt) && a.gsKt > 40) {
      float len = a.gsKt / 60.0f * scale;  // one minute ahead
      float r = a.track * DEG2RAD;
      g.drawLine(x, y, x + len * sinf(r), y - len * cosf(r), dimColor(col));
    }
    if (!inStrip(y - 12, y + 12)) continue;  // symbol and labels are within +-12 px
    drawPlane(g, x, y, a.track, col, a.onGround);

    bool emerg = isEmergency(a);
    if (i == sel || emerg) {
      g.drawRect(x - 9, y - 9, 19, 19, emerg ? C_RED : C_SEL);
    }
    if ((c.labels && i < 25) || i == sel) {
      bool left = x > 185;
      int lx = left ? x - 9 : x + 9;
      uint8_t datum = left ? TR_DATUM : TL_DATUM;
      text(g, emerg ? a.squawk : callsignOf(a), lx, y - 9, emerg ? C_RED : C_TEXT, 1, datum);
      if (c.altLabels) {
        char b[12];
        if (a.onGround) strlcpy(b, "GND", sizeof(b));
        else if (!a.hasAlt) b[0] = 0;
        else if (c.altUnit == AU_M) snprintf(b, sizeof(b), "%.1fk", a.altFt * 0.0003048f);
        else snprintf(b, sizeof(b), "%03ld", (long)((a.altFt + 50) / 100));
        size_t l = strlen(b);
        if (l && a.hasVrate && abs(a.vrateFpm) > LEVEL_FPM && l + 1 < sizeof(b)) {
          b[l] = a.vrateFpm > 0 ? '\x18' : '\x19';  // up / down arrow glyphs
          b[l + 1] = 0;
        }
        text(g, b, lx, y + 1, col, 1, datum);
      }
    }
  }
  // home
  g.drawCircle(RCX, RCY, 3, C_TEXT);
  g.drawPixel(RCX, RCY, C_TEXT);
}

// Is the sun down at the configured location? (within a quarter of an hour)
static bool isDark() {
  static uint32_t at = 0;
  static bool dark = false;
  time_t now = time(nullptr);
  if (now < 1700000000 || (at && millis() - at < 60000)) return dark;
  at = millis() | 1;
  struct tm t;
  gmtime_r(&now, &t);
  float decl = -23.44f * DEG2RAD * cosf(6.28319f * (t.tm_yday + 10) / 365.25f);
  float ha = ((t.tm_hour + t.tm_min / 60.0f - 12) * 15 + gCfg.lon) * DEG2RAD;
  float la = gCfg.lat * DEG2RAD;
  dark = sinf(la) * sinf(decl) + cosf(la) * cosf(decl) * cosf(ha) < -0.0145f;
  return dark;
}

static void cloud(TFT_eSPI& g, int x, int y, uint16_t col, int grow = 0) {
  g.fillCircle(x - 5, y + 1, 3 + grow, col);
  g.fillCircle(x, y - 2, 4 + grow, col);
  g.fillCircle(x + 5, y + 1, 3 + grow, col);
  g.fillRect(x - 5, y, 11, 5 + grow, col);
}

// Weather symbol, 18x16 px around (x, y).
static void weatherIcon(TFT_eSPI& g, int x, int y, uint8_t cond) {
  if (!inStrip(y - 9, y + 9)) return;
  auto sun = [&](int cx, int cy, int r) {
    g.fillCircle(cx, cy, r, C_ACC);
    for (int d = 0; d < 360; d += 45) {
      float s = sinf(d * DEG2RAD), c = cosf(d * DEG2RAD);
      g.drawLine(cx + lroundf((r + 2) * s), cy + lroundf((r + 2) * c), cx + lroundf((r + 4) * s),
                 cy + lroundf((r + 4) * c), C_ACC);
    }
  };
  auto moon = [&](int cx, int cy, int r, int side) {  // side: which way the crescent opens
    g.fillCircle(cx, cy, r, C_ACC);
    g.fillCircle(cx + side * (r / 2 + 1), cy - r / 3, r - 1, C_BG);
  };
  switch (cond) {
    case WX_CLEAR:
      if (isDark()) moon(x, y, 7, 1);
      else sun(x, y, 4);
      break;
    case WX_PARTLY:
      if (isDark()) moon(x + 5, y - 3, 5, -1);  // open towards the cloud, which hides that side
      else sun(x + 3, y - 3, 3);
      cloud(g, x - 1, y + 3, C_BG, 1);  // gap between the two
      cloud(g, x - 1, y + 3, C_GRIDTXT);
      break;
    case WX_CLOUDY: cloud(g, x, y, C_GRIDTXT); break;
    case WX_FOG:
      for (int i = 0; i < 4; i++) g.fillRect(x - 8 + (i & 1) * 2, y - 6 + i * 4, 15, 2, C_GRIDTXT);
      break;
    case WX_RAIN:
      cloud(g, x, y - 3, C_GRIDTXT);
      for (int i = -1; i <= 1; i++) g.drawLine(x + i * 5 + 1, y + 4, x + i * 5 - 1, y + 8, C_ACC);
      break;
    case WX_SNOW:
      cloud(g, x, y - 3, C_GRIDTXT);
      for (int i = -1; i <= 1; i++) {
        int sx = x + i * 5, sy = y + (i ? 5 : 7);
        g.drawFastHLine(sx - 1, sy, 3, C_TEXT);
        g.drawFastVLine(sx, sy - 1, 3, C_TEXT);
      }
      break;
    default:
      cloud(g, x, y - 3, C_GRIDTXT);
      g.fillTriangle(x + 2, y + 1, x - 3, y + 5, x + 1, y + 5, C_ACC);
      g.fillTriangle(x + 3, y + 4, x - 1, y + 4, x - 2, y + 8, C_ACC);
      break;
  }
}

// Today's sunrise and sunset at the configured location, local time (sunrise
// equation, good to a minute or two). "--:--" when the sun doesn't rise or set.
static void sunTimes(const char*& rise, const char*& set) {
  static char r[6] = "--:--", s[6] = "--:--";
  static uint32_t at = 0;
  static float lat = NAN, lon = NAN;
  rise = r;
  set = s;
  time_t now = time(nullptr);
  if (now < 1700000000 || (at && millis() - at < 60000 && lat == gCfg.lat && lon == gCfg.lon)) return;
  at = millis() | 1;
  lat = gCfg.lat;
  lon = gCfg.lon;
  struct tm t;
  localtime_r(&now, &t);
  // days from 2000-01-01 to today's local date
  int y = t.tm_year + 1899;  // last year
  int n = (y - 1999) * 365 + (y / 4 - 499) - (y / 100 - 19) + (y / 400 - 4) + t.tm_yday;
  const double R = 0.017453292519943295;
  double js = n - lon / 360.0;
  double M = fmod(357.5291 + 0.98560028 * js, 360.0) * R;
  double L = M + (1.9148 * sin(M) + 0.02 * sin(2 * M) + 0.0003 * sin(3 * M) + 282.9372) * R;
  double noon = js + 0.0053 * sin(M) - 0.0069 * sin(2 * L);
  double sd = sin(L) * sin(23.4397 * R), cd = sqrt(1 - sd * sd);
  double c = (sin(-0.833 * R) - sin(lat * R) * sd) / (cos(lat * R) * cd);
  if (!(fabs(c) <= 1)) {
    strlcpy(r, "--:--", sizeof(r));
    strlcpy(s, "--:--", sizeof(s));
    return;
  }
  double w = acos(c) / (2 * PI);
  auto fmt = [](char* b, size_t bn, double d) {
    time_t v = (time_t)((10957.5 + d) * 86400.0 + 30);
    struct tm lt;
    localtime_r(&v, &lt);
    strftime(b, bn, "%H:%M", &lt);
  };
  fmt(r, sizeof(r), noon - w);
  fmt(s, sizeof(s), noon + w);
}

// One corner of the radar screen. Rows are stacked from the screen edge
// inwards, because the circle leaves the most room at the edge.
static void radarCorner(TFT_eSPI& g, uint8_t item, bool right, bool top) {
  const int X = right ? 238 : 2;
  const uint8_t datum = right ? TR_DATUM : TL_DATUM;
  int edge = top ? 2 : 240;
  auto row = [&](int h) {  // top of the next row
    int y = top ? edge : edge - h;
    edge = top ? edge + h : y;
    return y;
  };
  auto big = [&](const char* s) { text(g, s, X, row(16), C_GRIDTXT, 2, datum); };
  auto small = [&](const char* s) { text(g, s, X, row(9), C_GRIDTXT, 1, datum); };
  char b[24], s[16];

  switch (item) {
    case CI_CLOCK:
      clockStr(b, sizeof(b));
      if (top) big(b);
      big(dateStr());
      if (!top) big(b);
      break;

    case CI_WEATHER: {
      const Weather& w = gWeather;
      if (!w.ts || millis() - w.ts > WEATHER_MAX_AGE_MS) break;
      if ((gCfg.radarShow & RS_WX_WIND) && !isnan(w.windKt)) {
        if (w.windKt < 1) strlcpy(b, "Calm", sizeof(b));
        else {
          fmtSpd(s, sizeof(s), w.windKt, true);
          snprintf(b, sizeof(b), "%s%s%s", isnan(w.windDir) ? "" : compass8(w.windDir), isnan(w.windDir) ? "" : " ", s);
        }
        small(b);
      }
      int y = row(16);
      if (inStrip(y, y + 16)) {
        bool f = gCfg.tempUnit == 1;
        snprintf(b, sizeof(b), "%d", (int)lroundf(f ? w.tempC * 1.8f + 32 : w.tempC));
        int tw = g.textWidth(b, 2), x = right ? X - tw - 13 : X;
        text(g, b, x, y, C_GRIDTXT, 2);
        g.drawCircle(x + tw + 2, y + 4, 1, C_GRIDTXT);  // degree sign: the font has none
        text(g, f ? "F" : "C", x + tw + 5, y, C_GRIDTXT, 2);
      }
      weatherIcon(g, right ? X - 11 : X + 9, row(18) + 9, w.cond);
      break;
    }

    case CI_SUN: {
      const char *rise, *set;
      sunTimes(rise, set);
      const int x = right ? X - 44 : X;
      auto line = [&](const char* tm, bool up) {
        int y = row(16), ty = y + 7;
        int tip = up ? ty - 3 : ty + 3, base = up ? ty + 3 : ty - 3;
        if (inStrip(y, y + 16)) triStrip(g, x, base, x + 6, base, x + 3, tip, C_DIM);
        text(g, tm, x + 9, y, C_GRIDTXT, 2);
      };
      line(top ? rise : set, top);
      line(top ? set : rise, !top);
      // half a sun on the horizon, in the muted colour: it is always on screen
      int y = row(13) + 11, cx = right ? X - 9 : X + 9;
      if (inStrip(y - 10, y + 1)) {
        for (int d = -90; d <= 90; d += 45) {
          float sn = sinf(d * DEG2RAD), cs = cosf(d * DEG2RAD);
          g.drawLine(cx + lroundf(6 * sn), y - 1 - lroundf(6 * cs), cx + lroundf(8 * sn), y - 1 - lroundf(8 * cs), C_DIM);
        }
        for (int k = 0; k <= 4; k++) {
          int hw = lroundf(sqrtf(18 - k * k));
          g.drawFastHLine(cx - hw, y - 1 - k, 2 * hw + 1, C_DIM);
        }
        g.drawFastHLine(cx - 9, y, 19, C_DIM);
      }
      break;
    }

    case CI_CLOSEST:
      small("closest today");
      if (gDay.closest[0]) {
        textFit(g, gDay.closest, X, row(16), 56, C_GRIDTXT, 2, datum);
        fmtDist(b, sizeof(b), gDay.closestNm, true);
        small(b);
      } else big("--");
      break;

    case CI_SEEN:
      small("seen today");
      snprintf(b, sizeof(b), "%u", gDay.seen);
      big(b);
      break;

    case CI_ALT_KEY: {
      if (sTheme->mono) break;  // these themes don't colour by altitude
      const int W = 64, x = right ? X - W + 1 : X;
      int y = row(10);
      if (!top) y += 1;
      text(g, "0", x, y, C_GRIDTXT, 1);
      text(g, gCfg.altUnit == AU_M ? "12 km" : "40k ft", x + W, y, C_GRIDTXT, 1, TR_DATUM);
      y = row(8);
      if (inStrip(y, y + 6))
        for (int i = 0; i < W; i++) g.drawFastVLine(x + i, y, 6, hsv(25 + i * 275.0f / (W - 1), 1.0f, 1.0f));
      break;
    }

    case CI_LOC_NAME: textFit(g, gCfg.locName, X, row(9), 80, C_GRIDTXT, 1, datum); break;

    case CI_DATA_AGE:
      if (gFlights.updatedMs) snprintf(b, sizeof(b), "%lus", (unsigned long)((millis() - gFlights.updatedMs) / 1000));
      else strlcpy(b, "...", sizeof(b));
      small(b);
      break;
  }
}

static void radarCorners(TFT_eSPI& g) {
  const uint8_t* c = gCfg.corner;
  radarCorner(g, c[CORNER_TL], false, true);
  if (gFlights.lastOk) radarCorner(g, c[CORNER_TR], true, true);
  else text(g, "NO DATA", 238, 2, C_RED, 2, TR_DATUM);  // always shown: it's a fault
  radarCorner(g, c[CORNER_BL], false, false);
  radarCorner(g, c[CORNER_BR], true, false);
}

static void radarPanel(TFT_eSPI& g) {
  const int X = 240, W = 80;
  const uint16_t m = gCfg.radarShow;
  g.fillRect(X, 0, W, 240, C_PANEL);
  if (sTheme->flat) g.drawFastVLine(X, 0, 240, C_RING);
  button(g, X + 2, 3, 37, 28, "-", 4);
  button(g, X + 41, 3, 37, 28, "+", 4);
  char b[40], b2[24];
  if (inStrip(30, 52)) {
    float rng = rangePreset(gCfg.distUnit, gCfg.rangeIdx);
    snprintf(b, sizeof(b), "%g %s", rng, distUnitStr(gCfg.distUnit));
    text(g, b, X + W / 2, 34, C_TEXT, 2, TC_DATUM);
  }
  int y = 52;
  if (m & RS_COUNT) {
    snprintf(b, sizeof(b), "%u aircraft", gFlights.totalInRadius);
    text(g, b, X + W / 2, y, C_DIM, 1, TC_DATUM);
    y += 11;
  }
  g.drawFastHLine(X + 4, y, W - 8, sTheme->flat ? C_RING_DIM : C_BTN);
  y += 4;

  int idx = findHex(sSelHex);
  bool selected = idx >= 0;
  if (!selected && gFlights.count) idx = 0;
  // each row is only worked out in the strips it lands in
  auto row = [&](int h) { return inStrip(y - 2, y + h + 2); };
  if (idx >= 0) {
    const Aircraft& a = gFlights.ac[idx];
    const EnrichInfo* e = enrichFind(a.hex);
    text(g, selected ? "SELECTED" : "NEAREST", X + 4, y, C_ACC, 1);
    y += 10;
    if (row(16)) textFit(g, callsignOf(a), X + 4, y, W - 6, C_TEXT, 2);
    y += 17;
    if (m & RS_P_TYPE) {
      if (row(16)) textFit(g, icaoTypeOf(a, e), X + 4, y, W - 6, C_DIM, 2);
      y += 17;
    }
    if (m & RS_P_REG) {
      if (row(8)) textFit(g, regOf(a, e), X + 4, y, W - 6, C_DIM, 1);
      y += 10;
    }
    if (m & RS_P_AIRLINE) {
      if (row(8)) {
        const char* al = airlineOf(a, e);
        textFit(g, al ? al : "", X + 4, y, W - 6, C_DIM, 1);
      }
      y += 10;
    }
    y += 2;
    if (m & RS_P_ALT) {
      if (row(16)) {
        fmtAlt(b, sizeof(b), a, true);
        bool icon = gCfg.trendIcons && climbsOrSinks(a);
        textFit(g, b, X + 4, y, icon ? W - 20 : W - 6, altColor(a), 2);
        if (icon) trendIcon(g, X + W - 9, y + 7, a, altColor(a));
      }
      y += 17;
    }
    if (m & RS_P_SPEED) {
      if (row(16)) {
        fmtSpd(b, sizeof(b), a.gsKt, true);
        textFit(g, b, X + 4, y, W - 6, C_TEXT, 2);
      }
      y += 17;
    }
    if (m & RS_P_DIST) {
      if (row(16)) {
        fmtDist(b2, sizeof(b2), a.distNm, false);
        snprintf(b, sizeof(b), "%s %s", b2, compass8(a.bearing));
        textFit(g, b, X + 4, y, W - 6, C_TEXT, 2);
      }
      y += 17;
    }
    if ((m & RS_P_ROUTE) && e && e->hasRoute && row(16)) {
      snprintf(b, sizeof(b), "%s>%s", e->origIata[0] ? e->origIata : e->origIcao,
               e->destIata[0] ? e->destIata : e->destIcao);
      textFit(g, b, X + 4, y, W - 6, C_ACC, 2);
    }
  } else {
    text(g, "No aircraft", X + W / 2, 100, C_DIM, 1, TC_DATUM);
    text(g, "in range", X + W / 2, 112, C_DIM, 1, TC_DATUM);
  }
  // with an aircraft selected the button opens its Details page
  button(g, X + 2, 206, W - 4, 31, selected ? "DETAILS" : "VIEW >", 2);
}

static void renderRadar(TFT_eSPI& g) {
  g.fillRect(0, 0, 320, 240, C_BG);
  radarScope(g);
  radarAircraft(g);
  radarCorners(g);
  radarPanel(g);
}

static void tapRadar(int x, int y) {
  if (x >= 240) {
    if (y < 34) {
      int idx = gCfg.rangeIdx + (x < 280 ? 1 : -1);  // "-" zooms out, "+" zooms in
      if (idx >= 0 && idx < RANGE_COUNT && idx != gCfg.rangeIdx) {
        bool wider = idx > gCfg.rangeIdx;
        gCfg.rangeIdx = idx;
        settingsMarkDirty();
        if (wider) fetcherForceRefresh();
      }
    } else if (y >= 202) {
      if (findHex(sSelHex) >= 0) sDetail = true;
      else uiNextView();
    } else {
      sSelHex[0] = 0;
    }
    return;
  }
  // select the closest aircraft symbol to the tap
  const Settings& c = gCfg;
  float scale = RR / radarRangeNm(c);
  int best = -1, bestD = 18 * 18;
  for (int i = 0; i < gFlights.count; i++) {
    float e, n;
    offsetNm(c.lat, c.lon, gFlights.ac[i].lat, gFlights.ac[i].lon, e, n);
    int dx = RCX + (int)(e * scale) - x, dy = RCY - (int)(n * scale) - y;
    int d = dx * dx + dy * dy;
    if (d < bestD) { bestD = d; best = i; }
  }
  if (best >= 0) strlcpy(sSelHex, gFlights.ac[best].hex, sizeof(sSelHex));
  else sSelHex[0] = 0;
}

// =====================================================================
// OVERHEAD
// =====================================================================

static void drawArrow(TFT_eSPI& g, int cx, int cy, float deg, int len, uint16_t col) {
  float r = deg * DEG2RAD, s = sinf(r), c = cosf(r);
  int tx = cx + len * s, ty = cy - len * c;      // tip
  int bx = cx - len * s, by = cy + len * c;      // tail
  g.drawLine(bx, by, tx, ty, col);
  g.drawLine(bx + 1, by, tx + 1, ty, col);
  float hl = len * 0.6f;
  g.fillTriangle(tx, ty, tx - hl * sinf(r - 0.45f), ty + hl * cosf(r - 0.45f), tx - hl * sinf(r + 0.45f),
                 ty + hl * cosf(r + 0.45f), col);
}

// One data tile. With a heading (arrowDeg) it draws a direction arrow.
static void tile(TFT_eSPI& g, int x, int y, int w, int h, const char* label, const char* value, const char* sub,
                 uint16_t col, float arrowDeg = NAN) {
  if (sTheme->flat) g.drawRoundRect(x, y, w, h, 6, C_RING);
  else g.fillRoundRect(x, y, w, h, 6, C_PANEL);
  text(g, label, x + w / 2, y + 5, C_DIM, 1, TC_DATUM);
  if (!isnan(arrowDeg)) {
    drawArrow(g, x + w / 2, y + h / 2 - 2, arrowDeg, h / 5, C_ACC);
    text(g, value, x + w / 2, y + h - 17, C_TEXT, 2, TC_DATUM);
    return;
  }
  char b[16];
  strlcpy(b, value, sizeof(b));
  g.setTextFont(4);
  bool big = g.textWidth(b) <= w - 4;
  text(g, b, x + w / 2, y + h / 2, col, big ? 4 : 2, MC_DATUM);
  textFit(g, sub, x + w / 2, y + h - 12, w - 4, C_DIM, 1, TC_DATUM);
}

// Aircraft card used by Overhead (elements per settings) and Details (everything + extras).
static void drawCard(TFT_eSPI& g, const Aircraft& a, bool detail) {
  const uint16_t m = detail ? gCfg.dtShow : gCfg.ohShow;
  const EnrichInfo* e = enrichFind(a.hex);
  bool emerg = isEmergency(a);
  char b[64];

  ftext(g, callsignOf(a), 8, 30, emerg ? C_RED : C_TEXT, &FreeSansBold18pt7b);
  if (m & OS_REG_TYPE) {
    text(g, regOf(a, e), 312, 30, C_TEXT, 2, TR_DATUM);
    snprintf(b, sizeof(b), "%s%s%s", icaoTypeOf(a, e), a.squawk[0] ? "  sq " : "", a.squawk);
    text(g, b, 312, 48, emerg ? C_RED : C_DIM, 2, TR_DATUM);
  }
  int y = 66;
  if (m & OS_AIRLINE) {
    const char* al = airlineOf(a, e);
    g.setFreeFont(&FreeSans9pt7b);
    strlcpy(b, al ? al : "Unknown operator", sizeof(b));
    fitText(g, b, 300);
    ftext(g, b, 8, y, al ? C_ACC : C_DIM, &FreeSans9pt7b);
    y += 22;
  }
  if (m & OS_ROUTE) {
    if (e && e->hasRoute) {
      const char* o = e->origIata[0] ? e->origIata : e->origIcao;
      const char* d = e->destIata[0] ? e->destIata : e->destIcao;
      ftext(g, o, 8, y, C_TEXT, &FreeSansBold12pt7b);
      g.setFreeFont(&FreeSansBold12pt7b);
      int ax = 8 + max((int)g.textWidth(o), 52) + 10;
      g.fillRect(ax, y + 9, 26, 3, C_ACC);
      g.fillTriangle(ax + 26, y + 4, ax + 26, y + 16, ax + 34, y + 10, C_ACC);
      ftext(g, d, ax + 44, y, C_TEXT, &FreeSansBold12pt7b);
      textFit(g, e->origCity, 8, y + 24, ax - 12, C_DIM, 1);
      textFit(g, e->destCity, ax + 44, y + 24, 312 - ax - 44, C_DIM, 1);
      y += 36;
    } else {
      text(g, gCfg.onlineLookup ? (e ? "Route unknown" : "Looking up route...") : "Route lookup off", 8, y + 2,
           C_DIM, 2);
      y += 22;
    }
  }
  if (m & OS_MODEL) {
    typeNameOf(a, e, b, sizeof(b));
    g.setFreeFont(&FreeSans9pt7b);
    fitText(g, b, 304);
    ftext(g, b, 8, y, C_TEXT, &FreeSans9pt7b);
    y += 20;
  }

  int ty = 154, th = 82;
  if (detail) {
    // info lines, only on the Details page and only with something in them
    char l1[64] = "", l2[64] = "";
    auto add = [](char* l, size_t n, const char* part) {
      if (*l) strlcat(l, "   ", n);
      strlcat(l, part, n);
    };
    char p[48];
    if (m & DT_ICAO) { snprintf(p, sizeof(p), "ICAO %s", a.hex); add(l1, sizeof(l1), p); }
    if (m & DT_SQUAWK) { snprintf(p, sizeof(p), "Squawk %s", a.squawk[0] ? a.squawk : "-"); add(l1, sizeof(l1), p); }
    if (m & DT_CAT) { snprintf(p, sizeof(p), "Cat %s", a.category[0] ? a.category : "-"); add(l1, sizeof(l1), p); }
    if ((m & DT_OWNER) && e && e->owner[0]) { snprintf(p, sizeof(p), "Owner %s", e->owner); add(l2, sizeof(l2), p); }
    if ((m & DT_POS) && !sMask) { snprintf(p, sizeof(p), "%.4f, %.4f", a.lat, a.lon); add(l2, sizeof(l2), p); }
    int lines = (*l1 ? 1 : 0) + (*l2 ? 1 : 0);
    if (lines) {
      ty = 154 + 9 * lines;
      th = 82 - 9 * lines;
      int ly = ty - 12 * lines - 2;
      if (*l1) { textFit(g, l1, 8, ly, 304, C_DIM, 1); ly += 12; }
      if (*l2) textFit(g, l2, 8, ly, 304, C_DIM, 1);
    }
  }

  // tiles share the width between the enabled ones
  int k = __builtin_popcount(m & (OS_T_ALT | OS_T_SPEED | OS_T_HEADING | OS_T_DIST));
  if (!k) return;
  int w = (316 - 4 * (k - 1)) / k, x = 2;
  char v[16], s[24];
  if (m & OS_T_ALT) {
    fmtAlt(v, sizeof(v), a, false);
    if (a.hasVrate && abs(a.vrateFpm) > 100) {
      if (gCfg.altUnit == AU_M) snprintf(s, sizeof(s), "m %+.1f m/s", a.vrateFpm * 0.00508f);
      else snprintf(s, sizeof(s), "ft %+d fpm", a.vrateFpm);
    } else {
      strlcpy(s, a.onGround ? "" : altUnitStr(gCfg.altUnit), sizeof(s));
    }
    tile(g, x, ty, w, th, "ALTITUDE", v, s, altColor(a));
    trendIcon(g, x + w / 2, ty + (th * 3 / 2 - 6) / 2, a, altColor(a));  // midway between the number and the line below
    x += w + 4;
  }
  if (m & OS_T_SPEED) {
    fmtSpd(v, sizeof(v), a.gsKt, false);
    tile(g, x, ty, w, th, "SPEED", v, spdUnitStr(gCfg.spdUnit), C_TEXT);
    x += w + 4;
  }
  if (m & OS_T_HEADING) {
    if (isnan(a.track)) tile(g, x, ty, w, th, "HEADING", "---", "", C_TEXT);
    else {
      snprintf(v, sizeof(v), "%03d", ((int)lroundf(a.track)) % 360);
      tile(g, x, ty, w, th, "HEADING", v, "", C_TEXT, a.track);
    }
    x += w + 4;
  }
  if (m & OS_T_DIST) {
    fmtDist(v, sizeof(v), a.distNm, false);
    snprintf(s, sizeof(s), "%s %s", distUnitStr(gCfg.distUnit), compass8(a.bearing));
    tile(g, x, ty, w, th, "DISTANCE", v, s, C_TEXT);
  }
}

static void renderView(TFT_eSPI& g, uint8_t v);

static void renderOverhead(TFT_eSPI& g) {
  int list[OVER_MAX];
  int n = overheadList(list, OVER_MAX);
  if (!n && sAutoSwitched) {
    // the plane left since autoLogic() ran: draw the screen we are about to
    // go back to, so "Clear skies" doesn't flash up
    renderView(g, sPrevView);
    sLastFrame = 0;
    return;
  }
  char b[48], b2[32];
  g.fillRect(0, 0, 320, 240, C_BG);
  if (n) snprintf(b2, sizeof(b2), "%d/%d", (sOverIdx % n) + 1, n);
  header(g, "OVERHEAD", n > 1 ? b2 : nullptr, mainView() != VIEW_OVERHEAD);

  if (!n) {
    ftext(g, "Clear skies", 160, 62, C_TEXT, &FreeSansBold18pt7b, TC_DATUM);
    fmtDist(b2, sizeof(b2), overheadRadiusNm(gCfg), true);
    snprintf(b, sizeof(b), "Nothing within %s", b2);
    text(g, b, 160, 104, C_DIM, 2, TC_DATUM);
    for (int i = 0; i < gFlights.count && (gCfg.ohShow & OS_NEXT_CLOSEST); i++) {
      const Aircraft& a = gFlights.ac[i];
      if (a.onGround) continue;
      const EnrichInfo* e = enrichFind(a.hex);
      text(g, "NEXT CLOSEST", 160, 140, C_ACC, 1, TC_DATUM);
      fmtDist(b2, sizeof(b2), a.distNm, true);
      snprintf(b, sizeof(b), "%s  %s %s", callsignOf(a), b2, compass8(a.bearing));
      text(g, b, 160, 154, C_TEXT, 4, TC_DATUM);
      char tn[32];
      typeNameOf(a, e, tn, sizeof(tn));
      textFit(g, tn, 160, 184, 310, C_DIM, 2, TC_DATUM);
      // altitude, speed and heading; a value the feed doesn't have is left out
      char l[64] = "";
      auto add = [&](const char* part) {
        if (*l) strlcat(l, "  -  ", sizeof(l));
        strlcat(l, part, sizeof(l));
      };
      if (a.hasAlt) { fmtAlt(b2, sizeof(b2), a, true); add(b2); }
      if (!isnan(a.gsKt)) { fmtSpd(b2, sizeof(b2), a.gsKt, true); add(b2); }
      if (!isnan(a.track)) {
        snprintf(b2, sizeof(b2), "heading %03d %s", (int)lroundf(a.track) % 360, compass8(a.track));
        add(b2);
      }
      textFit(g, l, 160, 202, 310, C_DIM, 2, TC_DATUM);
      break;
    }
    if (!gFlights.lastOk) textFit(g, gFlights.status, 160, 222, 310, C_RED, 2, TC_DATUM);
    return;
  }
  drawCard(g, gFlights.ac[list[sOverIdx % n]], false);
}

static void renderDetail(TFT_eSPI& g) {
  g.fillRect(0, 0, 320, 240, C_BG);
  header(g, "DETAILS", nullptr, true, true);
  int i = findHex(sSelHex);
  if (i < 0) {
    ftext(g, "Out of range", 160, 80, C_TEXT, &FreeSansBold18pt7b, TC_DATUM);
    text(g, "The selected aircraft is no longer in the feed.", 160, 130, C_DIM, 2, TC_DATUM);
    if (gCfg.detailGoneSec && sGoneSince) {
      uint32_t gone = (millis() - sGoneSince) / 1000;
      char b[40];
      snprintf(b, sizeof(b), "Going back in %u s", (unsigned)(gone < gCfg.detailGoneSec ? gCfg.detailGoneSec - gone : 0));
      text(g, b, 160, 154, C_DIM, 2, TC_DATUM);
    }
    return;
  }
  drawCard(g, gFlights.ac[i], true);
}

static void tapOverhead(int x, int y) {
  if (y < 28) {
    if (x < BACK_W && mainView() != VIEW_OVERHEAD) uiResetView();  // back arrow
    else uiNextView();
    return;
  }
  sAutoSince = millis();  // someone is looking: restart a timed stay
  int list[OVER_MAX];
  int n = overheadList(list, OVER_MAX);
  if (n > 1) {
    sOverIdx = x < 160 ? (sOverIdx + n - 1) % n : (sOverIdx + 1) % n;
    strlcpy(sOverHex, gFlights.ac[list[sOverIdx]].hex, sizeof(sOverHex));
  }
}

// =====================================================================
// LIST
// =====================================================================

static void renderList(TFT_eSPI& g) {
  char b[24];
  g.fillRect(0, 0, 320, 240, C_BG);
  snprintf(b, sizeof(b), "%u", gFlights.totalInRadius);
  header(g, "NEAREST", b);
  text(g, "FLIGHT", 4, 28, C_DIM, 1);
  text(g, "TYPE", 82, 28, C_DIM, 1);
  snprintf(b, sizeof(b), "ALT %s", altUnitStr(gCfg.altUnit));
  text(g, b, 186, 28, C_DIM, 1, TR_DATUM);
  snprintf(b, sizeof(b), "SPD %s", spdUnitStr(gCfg.spdUnit));
  text(g, b, 238, 28, C_DIM, 1, TR_DATUM);
  snprintf(b, sizeof(b), "DIST %s", distUnitStr(gCfg.distUnit));
  text(g, b, 314, 28, C_DIM, 1, TR_DATUM);
  memset(sRowHex, 0, sizeof(sRowHex));
  int rows = min<int>(gFlights.count, 9);
  for (int r = 0; r < rows; r++) {
    const Aircraft& a = gFlights.ac[r];
    const EnrichInfo* e = enrichFind(a.hex);
    int y = 38 + r * 22;
    strlcpy(sRowHex[r], a.hex, sizeof(sRowHex[r]));
    if (!strcmp(a.hex, sSelHex)) {
      if (sTheme->flat) g.drawRect(0, y - 1, 320, 21, C_SEL);
      else g.fillRect(0, y - 1, 320, 21, C_ROWSEL);
    } else if ((r & 1) && !sTheme->flat) g.fillRect(0, y - 1, 320, 21, C_ROWALT);
    textFit(g, callsignOf(a), 4, y + 2, 76, isEmergency(a) ? C_RED : C_TEXT, 2);
    text(g, icaoTypeOf(a, e), 82, y + 2, C_DIM, 2);
    fmtAlt(b, sizeof(b), a, false);
    text(g, b, 186, y + 2, altColor(a), 2, TR_DATUM);
    if (a.hasVrate && abs(a.vrateFpm) > LEVEL_FPM) {
      int ax = 192, ay = y + 9;
      if (a.vrateFpm > 0) g.fillTriangle(ax, ay + 3, ax + 6, ay + 3, ax + 3, ay - 3, altColor(a));
      else g.fillTriangle(ax, ay - 3, ax + 6, ay - 3, ax + 3, ay + 3, altColor(a));
    }
    fmtSpd(b, sizeof(b), a.gsKt, false);
    text(g, b, 238, y + 2, C_TEXT, 2, TR_DATUM);
    fmtDist(b, sizeof(b), a.distNm, false);
    text(g, b, 286, y + 2, C_TEXT, 2, TR_DATUM);
    text(g, compass8(a.bearing), 292, y + 6, C_DIM, 1);
  }
  if (!rows) {
    text(g, gFlights.updatedMs ? "No aircraft in range" : "Waiting for data...", 160, 110, C_DIM, 2, TC_DATUM);
    if (!gFlights.lastOk) textFit(g, gFlights.status, 160, 134, 310, C_RED, 2, TC_DATUM);
  }
}

static void tapList(int x, int y) {
  if (y < 28) { uiNextView(); return; }
  int r = (y - 37) / 22;
  if (r < 0 || r > 8 || !sRowHex[r][0]) return;
  strlcpy(sSelHex, sRowHex[r], sizeof(sSelHex));
  sView = VIEW_RADAR;  // show it on the scope
  sAutoSwitched = false;
}

// =====================================================================
// INFO
// =====================================================================

static void infoLine(TFT_eSPI& g, int y, const char* label, const char* value, uint16_t col = C_TEXT) {
  text(g, label, 8, y, C_DIM, 2);
  textFit(g, value, 88, y, 226, col, 2);
}

static void renderInfo(TFT_eSPI& g) {
  char b[64], url[40];
  g.fillRect(0, 0, 320, 240, C_BG);
  header(g, "SETTINGS", nullptr);
  text(g, "Open on a phone or PC on this Wi-Fi:", 160, 30, C_DIM, 2, TC_DATUM);
  snprintf(url, sizeof(url), "http://%s", sMask ? "192.168.x.x" : sIp);
  ftext(g, url, 160, 50, C_ACC, &FreeSansBold12pt7b, TC_DATUM);
  snprintf(b, sizeof(b), "or http://%s.local", gCfg.hostname);
  text(g, b, 160, 80, C_TEXT, 2, TC_DATUM);
  g.drawFastHLine(8, 100, 304, sTheme->flat ? C_RING_DIM : C_PANEL);

  snprintf(b, sizeof(b), "%s (%d dBm)", sMask ? "your Wi-Fi" : WiFi.SSID().c_str(), WiFi.RSSI());
  infoLine(g, 104, "Wi-Fi", b);
  snprintf(b, sizeof(b), "%s - %s", providerName(gCfg.provider), gFlights.status);
  infoLine(g, 123, "Source", b, gFlights.lastOk ? C_TEXT : C_RED);
  if (gFlights.updatedMs)
    snprintf(b, sizeof(b), "%lu s ago (took %lu ms)", (unsigned long)((millis() - gFlights.updatedMs) / 1000),
             (unsigned long)gFlights.lastFetchMs);
  else strlcpy(b, "never", sizeof(b));
  infoLine(g, 142, "Updated", b);
  if (sMask) strlcpy(b, gCfg.locName, sizeof(b));
  else snprintf(b, sizeof(b), "%s  %.4f, %.4f", gCfg.locName, gCfg.lat, gCfg.lon);
  infoLine(g, 161, "Location", b);
  char clk[8];
  clockStr(clk, sizeof(clk));
  snprintf(b, sizeof(b), "%s  %s", clk, gCfg.tzName[0] ? gCfg.tzName : gCfg.tz);
  infoLine(g, 180, "Time", b);
  // read once per frame: a change between two strips would cut the text in half
  static uint32_t infoFrame = 0, up = 0, heap = 0;
  if (infoFrame != sFrameNo) {
    infoFrame = sFrameNo;
    up = millis() / 1000;
    heap = ESP.getFreeHeap();
  }
  snprintf(b, sizeof(b), "%luh %02lum   heap %u KB", (unsigned long)(up / 3600), (unsigned long)(up / 60 % 60),
           (unsigned)(heap / 1024));
  infoLine(g, 199, "Uptime", b);
  snprintf(b, sizeof(b), "%s %s", FW_NAME, FW_VERSION);
  infoLine(g, 218, "Firmware", b);
}

static void renderView(TFT_eSPI& g, uint8_t v) {
  switch (v) {
    case VIEW_RADAR: renderRadar(g); break;
    case VIEW_OVERHEAD: renderOverhead(g); break;
    case VIEW_LIST: renderList(g); break;
    default: renderInfo(g); break;
  }
}

// =====================================================================
// overlays / messages
// =====================================================================

static void renderOverlay(TFT_eSPI& g) {
  char url[40];
  g.fillRect(0, 0, 320, 240, C_BG);
  ftext(g, FW_NAME, 160, 24, C_ACC, &FreeSansBold18pt7b, TC_DATUM);
  text(g, "Connected! Settings page:", 160, 78, C_DIM, 2, TC_DATUM);
  snprintf(url, sizeof(url), "http://%s", sMask ? "192.168.x.x" : sIp);
  ftext(g, url, 160, 102, C_TEXT, &FreeSansBold12pt7b, TC_DATUM);
  snprintf(url, sizeof(url), "http://%s.local", gCfg.hostname);
  text(g, url, 160, 136, C_TEXT, 2, TC_DATUM);
  text(g, "Also shown on the radar panel and Info view.", 160, 176, C_DIM, 2, TC_DATUM);
  text(g, "Tap to continue", 160, 214, C_ACC, 2, TC_DATUM);
}

void uiMessage(const char* title, const char* l1, const char* l2, const char* l3, const char* l4) {
  frame([&](TFT_eSPI& g) {
  g.fillRect(0, 0, 320, 240, C_BG);
  ftext(g, title, 160, 20, C_ACC, &FreeSansBold18pt7b, TC_DATUM);
  const char* lines[] = {l1, l2, l3, l4};
  for (int i = 0; i < 4; i++)
    if (lines[i]) textFit(g, lines[i], 160, 80 + i * 30, 310, i == 1 ? C_TEXT : C_DIM, i == 1 ? 4 : 2, TC_DATUM);
  });
}

void uiWifiSetup(const char* apName) {
  frame([&](TFT_eSPI& g) {
  g.fillRect(0, 0, 320, 240, C_BG);
  ftext(g, "Wi-Fi setup", 160, 14, C_ACC, &FreeSansBold18pt7b, TC_DATUM);
  text(g, "1. On your phone, join the Wi-Fi network", 10, 62, C_TEXT, 2);
  ftext(g, apName, 160, 84, C_ACC, &FreeSansBold12pt7b, TC_DATUM);
  text(g, "2. A setup page opens (or browse to", 10, 120, C_TEXT, 2);
  ftext(g, "http://192.168.4.1", 160, 142, C_ACC, &FreeSansBold12pt7b, TC_DATUM);
  text(g, "3. Pick your network and enter the", 10, 178, C_TEXT, 2);
  text(g, "    password. SkyRadar restarts by itself.", 10, 196, C_TEXT, 2);
  });
}

// =====================================================================
// public API
// =====================================================================

static void setBacklight(uint8_t v) {
  if (v == sCurBrightness) return;
  sCurBrightness = v;
  ledcWrite(7, v);
}

static bool nightNow() { return nowInHours(gCfg.nightFrom, gCfg.nightTo); }

static uint8_t targetBrightness() {
  if (gCfg.nightDim && nightNow()) return gCfg.nightBrightness;
  return gCfg.brightness;
}

static uint8_t targetTheme() { return (gCfg.nightTheme && nightNow()) ? THEME_NIGHT : gCfg.theme; }

#ifdef ILI9341_2_DRIVER
// Many boards sold as ILI9341 have an ST7789. It understands the ILI9341
// drawing commands, but reads that chip's voltage and gamma settings as something
// else: faded colours, and a picture that needs inverting (ADR-0014).
static bool isSt7789() {
  SPIClass& spi = tft.getSPIinstance();
  uint32_t v = 0;
  spi.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
  digitalWrite(TFT_CS, LOW);
  digitalWrite(TFT_DC, LOW);
  spi.transfer(0x04);  // read display ID
  digitalWrite(TFT_DC, HIGH);
  for (int i = 0; i < 4; i++) v = v << 8 | spi.transfer(0);
  digitalWrite(TFT_CS, HIGH);
  spi.endTransaction();
  for (int shift = 0; shift < 3; shift++) {  // the reply starts a bit or two late
    uint16_t id = (v << shift) >> 8;
    if (id == 0x81B3 || id == 0x8552) return true;
  }
  return false;
}

// Reset the chip to its own voltages and gamma, then make it act like an
// ILI9341 for direction and colour order, which TFT_eSPI goes on to set.
static void setupSt7789() {
  tft.writecommand(0x01);  // software reset
  delay(150);
  tft.writecommand(0x11);  // wake up
  delay(120);
  tft.writecommand(0x3A);  // 16-bit pixels
  tft.writedata(0x55);
  tft.writecommand(0xC0);  // LCMCTRL: no built-in mirroring, colour swap or inversion
  tft.writedata(0x00);
  tft.writecommand(0x29);  // display on
}

const char* uiPanel() { return sSt7789 ? "ST7789" : "ILI9341"; }
#else
const char* uiPanel() { return "ST7789"; }
#endif

void uiBegin() {
  tft.init();
#ifdef ILI9341_2_DRIVER
  for (int i = 0; i < 3 && !sSt7789; i++) sSt7789 = isSt7789();
  if (sSt7789) setupSt7789();
#endif
  tft.setRotation(1);
  tft.fillScreen(TFT_BLACK);
  ledcSetup(7, 5000, 8);
  ledcAttachPin(PIN_BACKLIGHT, 7);
  // Allocate the frame buffer before Wi-Fi/TLS fragment the heap.
  spr.setColorDepth(16);
  sSprOk = spr.createSprite(320, STRIP_H) != nullptr;
  if (sSprOk) {
    spr2.setColorDepth(16);
    sDma = spr2.createSprite(320, STRIP_H) != nullptr && tft.initDMA();
    tft.setSwapBytes(false);
    if (!sDma) Serial.println("[ui] DMA unavailable, drawing in single-buffer mode");
  }
  if (!sSprOk) Serial.println("[ui] sprite allocation failed, drawing direct");
  uiApplyDisplay();
}

void uiApplyDisplay() {
  applyTheme(targetTheme());
  sLastFrame = 0;
  tft.setRotation(gCfg.flip ? 3 : 1);
  tft.invertDisplay(gCfg.invert);
  sCurBrightness = 0;
  setBacklight(targetBrightness());
}

void uiShowAddress(uint32_t ms) {
  strlcpy(sIp, WiFi.localIP().toString().c_str(), sizeof(sIp));
  sOverlayUntil = millis() + ms;
}

static void setView(uint8_t v) {
  sDetail = false;
  sView = v;
  sOverIdx = 0;
  sOverHex[0] = 0;
  sLastCycleMs = millis();
}

void uiResetView() {
  setView(mainView());
  sAutoSwitched = false;
}

uint32_t uiFrameUs() { return sFrameUs; }
uint32_t uiPushUs() { return sPushUs; }

uint8_t uiCurrentView() { return sDetail ? VIEW_COUNT : sView; }

void uiNextView() {
  if (sDetail) {  // leaving Details returns to the radar
    sDetail = false;
    return;
  }
  for (int i = 1; i <= VIEW_COUNT; i++) {
    uint8_t v = (sView + i) % VIEW_COUNT;
    if (gCfg.viewMask & (1 << v)) {
      setView(v);
      break;
    }
  }
  sAutoSwitched = false;
}

void uiTap(int x, int y) {
  sLastTouchMs = millis();
  if (sOverlayUntil) {
    sOverlayUntil = 0;
    return;
  }
  lockData();
  if (sDetail) sDetail = false;  // any tap on Details goes back to the radar
  else switch (sView) {
    case VIEW_RADAR: tapRadar(x, y); break;
    case VIEW_OVERHEAD: tapOverhead(x, y); break;
    case VIEW_LIST: tapList(x, y); break;
    default: if (y < 28) uiNextView(); break;
  }
  unlockData();
  sLastFrame = 0;  // redraw now
}

static void setLed(bool r, bool g, bool b) {
  digitalWrite(PIN_LED_R, r ? LOW : HIGH);
  digitalWrite(PIN_LED_G, g ? LOW : HIGH);
  digitalWrite(PIN_LED_B, b ? LOW : HIGH);
}

// Called with lockData() held.
static void autoLogic() {
  uint32_t now = millis();
  int list[OVER_MAX];
  int n = overheadList(list, OVER_MAX);

  // nearest plane that wasn't overhead before, -1 = none
  int arrival = -1;
  for (int i = 0; i < n && arrival < 0; i++) {
    bool known = false;
    for (int j = 0; j < OVER_MAX; j++)
      if (!strcmp(sPrevOverHex[j], gFlights.ac[list[i]].hex)) known = true;
    if (!known) arrival = i;
  }

  // Jump to the Overhead view when a plane arrives. A timed stay can end with
  // planes still overhead, so there every new arrival counts (and restarts the
  // stay); otherwise only the first plane into an empty zone does.
  const uint32_t holdMs = gCfg.overheadHoldSec * 1000UL;
  if (gCfg.autoOverhead && (gCfg.viewMask & (1 << VIEW_OVERHEAD)) &&
      (holdMs ? arrival >= 0 : n > 0 && sPrevOverheadCount == 0)) {
    if (!sAutoSwitched && sView != VIEW_OVERHEAD && !sDetail && now - sLastTouchMs > 10000) {
      sPrevView = sView;
      setView(VIEW_OVERHEAD);
      sAutoSwitched = true;
    }
    if (sAutoSwitched) {
      sAutoSince = now;
      if (arrival >= 0) strlcpy(sOverHex, gFlights.ac[list[arrival]].hex, sizeof(sOverHex));
    }
  }
  // ...and go back at once when the last plane has left, or when the time is up
  if (sAutoSwitched && (!n || (holdMs && now - sAutoSince >= holdMs))) {
    setView(sPrevView);
    sAutoSwitched = false;
  }
  sPrevOverheadCount = n;

  // the list is sorted by distance, so follow the chosen aircraft as it moves in it
  if (sOverHex[0]) {
    int at = -1;
    for (int i = 0; i < n; i++)
      if (!strcmp(gFlights.ac[list[i]].hex, sOverHex)) at = i;
    if (at < 0) sOverHex[0] = 0;
    sOverIdx = at < 0 ? 0 : at;
  }

  // Details for an aircraft that has left the feed: back to the start-up view after a while
  if (!sDetail || findHex(sSelHex) >= 0) sGoneSince = 0;
  else if (!sGoneSince) sGoneSince = now | 1;
  else if (gCfg.detailGoneSec && (int32_t)(now - sGoneSince) >= (int32_t)(gCfg.detailGoneSec * 1000UL)) {
    sSelHex[0] = 0;
    sGoneSince = 0;
    uiResetView();
  }

  // chime when a plane we haven't seen overhead yet enters the zone
  if (arrival >= 0 && gFlights.updatedMs) soundChime();
  memset(sPrevOverHex, 0, sizeof(sPrevOverHex));
  for (int i = 0; i < n; i++) strlcpy(sPrevOverHex[i], gFlights.ac[list[i]].hex, sizeof(sPrevOverHex[i]));

  // auto-cycle views when idle
  if (gCfg.cycleSec && !sAutoSwitched && !sDetail && now - sLastTouchMs > 30000 && now - sLastCycleMs > gCfg.cycleSec * 1000UL) {
    uiNextView();
  }

  // RGB LED: red blink = emergency squawk in range, green blink = something overhead
  bool emerg = false;
  for (int i = 0; i < gFlights.count; i++)
    if (isEmergency(gFlights.ac[i])) { emerg = true; break; }
  bool blink = (now / 500) & 1;
  if (!gCfg.ledAlert) setLed(false, false, false);
  else if (emerg) setLed(blink, false, false);
  else if (n > 0) setLed(false, blink, false);
  else setLed(false, false, false);

  // what the UI wants route/model details for
  if (gCfg.onlineLookup) {
    EnrichReq w[ENRICH_WANT];
    uint8_t k = 0;
    auto add = [&](int idx) {
      if (idx < 0 || k >= ENRICH_WANT) return;
      const Aircraft& a = gFlights.ac[idx];
      for (uint8_t j = 0; j < k; j++)
        if (!strcmp(w[j].hex, a.hex)) return;
      strlcpy(w[k].hex, a.hex, sizeof(w[k].hex));
      strlcpy(w[k].callsign, a.flight, sizeof(w[k].callsign));
      k++;
    };
    if (sView == VIEW_OVERHEAD && n) add(list[sOverIdx % n]);
    add(findHex(sSelHex));
    for (int i = 0; i < n; i++) add(list[i]);
    if (gFlights.count) add(0);
    enrichSetWants(w, k);
  }
}

static void drawScreen(TFT_eSPI& g) {
  lockData();  // held per strip so the fetch task is never blocked for long
  if (sOverlayUntil) renderOverlay(g);
  else if (sDetail) renderDetail(g);
  else renderView(g, sView);
  unlockData();
}

// Runs in the main loop (web server), so never at the same time as uiLoop().
bool uiScreenshot(void (*out)(const uint8_t* data, size_t len)) {
  if (!sSprOk) return false;
  sMask = true;
  sFrameNo++;
  for (int y = 0; y < 240; y += STRIP_H) {
    sStripY0 = y;
    sStripY1 = y + STRIP_H;
    spr.setViewport(0, -y, 320, 240, true);
    drawScreen(spr);
    spr.resetViewport();
    uint16_t* p = (uint16_t*)spr.getPointer();
    for (int i = 0; i < 320 * STRIP_H; i++) p[i] = __builtin_bswap16(p[i]);  // the panel wants big-endian
    out((const uint8_t*)p, 320 * STRIP_H * 2);
  }
  sStripY0 = 0;
  sStripY1 = 240;
  sMask = false;
  return true;
}

void uiLoop() {
  static uint32_t lastSec = 0;
  uint32_t now = millis();
  if (now - lastSec > 1000) {
    lastSec = now;
    strlcpy(sIp, WiFi.isConnected() ? WiFi.localIP().toString().c_str() : "no Wi-Fi", sizeof(sIp));
    setBacklight(targetBrightness());
    applyTheme(targetTheme());
  }
  if (sOverlayUntil && (int32_t)(now - sOverlayUntil) > 0) sOverlayUntil = 0;

  bool fast = sView == VIEW_RADAR && !sDetail && gCfg.sweep && sSprOk && !sOverlayUntil;
  uint32_t period = fast ? 20 : (sSprOk ? 250 : 1000);
  if (sLastFrame && now - sLastFrame < period) return;
  sLastFrame = now;

  lockData();
  autoLogic();
  unlockData();
  frame(drawScreen);
}

bool uiCalibrate(void (*idle)()) {
  const int tx[2] = {20, 300}, ty[2] = {20, 220};
  int rx[2], ry[2];
  for (int i = 0; i < 2; i++) {
    frame([&](TFT_eSPI& g) {
    g.fillRect(0, 0, 320, 240, C_BG);
    g.drawFastHLine(tx[i] - 12, ty[i], 25, C_ACC);
    g.drawFastVLine(tx[i], ty[i] - 12, 25, C_ACC);
    g.drawCircle(tx[i], ty[i], 6, C_ACC);
    text(g, "Touch calibration", 160, 80, C_TEXT, 4, TC_DATUM);
    char b[48];
    snprintf(b, sizeof(b), "Press and hold the cross (%d/2)", i + 1);
    text(g, b, 160, 120, C_DIM, 2, TC_DATUM);
    text(g, "Use a stylus or fingernail for accuracy", 160, 140, C_DIM, 2, TC_DATUM);
    });

    int a, c;
    uint32_t t0 = millis();
    while (touchRaw(a, c) && millis() - t0 < 5000) { idle(); delay(10); }  // wait for release
    long sx = 0, sy = 0;
    int n = 0;
    t0 = millis();
    while (millis() - t0 < 30000 && n < 16) {
      if (touchRaw(a, c)) {
        sx += a; sy += c; n++;
        delay(15);
      } else {
        n = 0; sx = sy = 0;
        idle();
        delay(10);
      }
    }
    if (n < 16) {
      uiMessage("Calibration", "Timed out - nothing changed.");
      delay(1500);
      return false;
    }
    rx[i] = sx / n;
    ry[i] = sy / n;
    uiMessage("Calibration", i == 0 ? "Got it - release" : "Done - release");
    t0 = millis();
    while (touchRaw(a, c) && millis() - t0 < 5000) { idle(); delay(10); }
    delay(300);
  }
  // targets in un-flipped screen coordinates
  float ux[2], uy[2];
  for (int i = 0; i < 2; i++) {
    ux[i] = gCfg.flip ? 319 - tx[i] : tx[i];
    uy[i] = gCfg.flip ? 239 - ty[i] : ty[i];
  }
  float kx = (rx[1] - rx[0]) / (ux[1] - ux[0]);
  float ky = (ry[1] - ry[0]) / (uy[1] - uy[0]);
  if (fabsf(kx) < 2 || fabsf(ky) < 2) {
    uiMessage("Calibration", "Readings looked wrong.", "Nothing changed - try again.");
    delay(2000);
    return false;
  }
  lockData();
  gCfg.calX0 = lroundf(rx[0] - ux[0] * kx);
  gCfg.calX1 = lroundf(gCfg.calX0 + 320 * kx);
  gCfg.calY0 = lroundf(ry[0] - uy[0] * ky);
  gCfg.calY1 = lroundf(gCfg.calY0 + 240 * ky);
  unlockData();
  settingsSave();
  uiMessage("Calibration", "Saved.");
  delay(1000);
  sLastFrame = 0;
  return true;
}
