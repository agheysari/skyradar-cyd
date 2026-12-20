// XPT2046 resistive touch on the CYD's second SPI bus.
#pragma once
#include <Arduino.h>

void touchBegin();
bool touchRaw(int& rx, int& ry);          // raw ADC values, false if not pressed
bool touchRead(int& x, int& y);           // screen coordinates (320x240), false if not pressed
