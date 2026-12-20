---
status: accepted
date: 2026-12-18
decision-makers: [project owner]
---

# PlatformIO, the Arduino framework and pinned libraries

## Context and Problem Statement

The firmware runs on the ESP32-2432S028R. It has an ILI9341 panel on HSPI (an ST7789 on the 2-USB variant), XPT2046 touch on a second SPI bus, an RGB LED, a DAC speaker output and a CH340 USB-serial chip. It must build the same way on any machine, from the command line, so that it can be built and flashed by script.

## Decision Drivers

* A build that can be repeated, with the same library versions.
* Pin setup kept in the project, not in a library's `User_Setup.h`.
* Wi-Fi provisioning, JSON and OTA without writing them from scratch.

## Considered Options

1. PlatformIO with the Arduino framework, and libraries pinned in `platformio.ini`.
2. Arduino IDE with libraries installed by hand.
3. ESP-IDF with LVGL.

## Decision Outcome

Chosen option: **1**.

* `espressif32@6.9.0`, `TFT_eSPI@2.5.43`, ArduinoJson 7, WiFiManager 2, and XPT2046_Touchscreen from Git.
* All TFT_eSPI settings are build flags (`USER_SETUP_LOADED`). Two environments: `cyd` (ILI9341_2_DRIVER) and `cyd2usb` (ST7789).
* `min_spiffs.csv` partitions give two 1.9 MB app slots, so OTA updates fit.

### Consequences

* Good: one command builds and flashes; the pin setup is in version control.
* Bad: XPT2046_Touchscreen is pulled from a Git branch, not a pinned release.
* Neutral: Windows needs a short `PLATFORMIO_WORKSPACE_DIR` when the project path is long or has spaces.

### Confirmation

`python -m platformio run -e cyd` builds from a clean checkout, and the firmware fits its app slot.
