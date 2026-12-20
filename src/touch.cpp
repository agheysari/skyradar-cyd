#include "touch.h"
#include "settings.h"
#include <SPI.h>
#include <XPT2046_Touchscreen.h>

// CYD touch controller pins (separate VSPI bus from the display)
#define XPT_IRQ  36
#define XPT_MOSI 32
#define XPT_MISO 39
#define XPT_CLK  25
#define XPT_CS   33

static SPIClass sTouchSpi(VSPI);
static XPT2046_Touchscreen sTs(XPT_CS, XPT_IRQ);

void touchBegin() {
  sTouchSpi.begin(XPT_CLK, XPT_MISO, XPT_MOSI, XPT_CS);
  sTs.begin(sTouchSpi);
  sTs.setRotation(1);  // landscape; a flipped screen is handled in touchRead()
}

bool touchRaw(int& rx, int& ry) {
  if (!sTs.touched()) return false;
  TS_Point p = sTs.getPoint();
  if (p.z < 300) return false;
  rx = p.x;
  ry = p.y;
  return true;
}

bool touchRead(int& x, int& y) {
  int rx, ry;
  if (!touchRaw(rx, ry)) return false;
  const Settings& c = gCfg;
  if (c.calX1 == c.calX0 || c.calY1 == c.calY0) return false;
  x = (int)((long)(rx - c.calX0) * 320 / (c.calX1 - c.calX0));
  y = (int)((long)(ry - c.calY0) * 240 / (c.calY1 - c.calY0));
  x = constrain(x, 0, 319);
  y = constrain(y, 0, 239);
  if (c.flip) {
    x = 319 - x;
    y = 239 - y;
  }
  return true;
}
