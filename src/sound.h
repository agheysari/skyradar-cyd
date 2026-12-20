// Flyby chime on the CYD's speaker connector (GPIO26 -> on-board amplifier).
#pragma once
#include <Arduino.h>

void soundBegin();
// Play the chime without blocking. honourQuiet=false ignores quiet hours (test button).
void soundChime(bool honourQuiet = true);
