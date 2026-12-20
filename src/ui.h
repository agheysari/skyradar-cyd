// Screen rendering and touch handling for the 320x240 CYD display.
#pragma once
#include <Arduino.h>

void uiBegin();                    // display, backlight, frame buffer
void uiApplyDisplay();             // rotation / invert / brightness from settings
void uiMessage(const char* title, const char* l1 = nullptr, const char* l2 = nullptr,
               const char* l3 = nullptr, const char* l4 = nullptr);
void uiWifiSetup(const char* apName);
void uiShowAddress(uint32_t ms);   // start-up overlay with the settings URL
void uiResetView();                // jump to the configured start view
void uiLoop();                     // auto view logic, LED, rendering
void uiTap(int x, int y);
void uiNextView();
bool uiCalibrate(void (*idle)());  // interactive touch calibration
uint8_t uiCurrentView();
uint32_t uiFrameUs();  // last frame render time
uint32_t uiPushUs();   // of which SPI push
