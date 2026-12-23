---
status: accepted
date: 2026-12-23
decision-makers: [project owner]
---

# Detect the display chip and set up the ST7789 properly

## Context and Problem Statement

ESP32-2432S028R boards are sold with an ILI9341 or an ST7789 display chip, and the two look alike. The `cyd` build sent ILI9341 settings to every board. An ST7789 still shows a picture, but it takes the voltage and gamma settings for something else. On the owner's board the colours were faded, light green looked purplish, and Invert colours had to be on.

## Considered Options

1. Detect the chip at start-up, and set up the ST7789 from its own defaults.
2. Tell people to use the `cyd2usb` build.
3. Adjust the gamma by eye.

## Decision Outcome

Chosen option: **1**. People can't easily tell which chip they have, and one build then fits both.

* `uiBegin()` reads the display ID (command 0x04) after `tft.init()`. `81B3` and `8552` mean ST7789. Any other answer leaves the ILI9341 set-up as it was.
* For an ST7789 it resets the chip, which brings back the chip's own voltages and gamma. It then sets LCMCTRL (0xC0) to 0, so that the ILI9341 commands TFT_eSPI sends for direction and colour order work as they are.
* `panel` in `/api/status` names the chip.
* `colorBoost` (0 to 100, off by default) makes up for panels that are still pale. It is worked out on the finished pixels just before they are sent, so it covers every theme and leaves `/api/screen` unchanged.
* `cyd2usb` stays as a fallback for boards that aren't recognised. It now uses BGR colour order.

### Consequences

* Good: Invert colours is no longer needed on these boards.
* Bad: a board that had Invert colours on because of this shows a negative picture after updating, until it is switched off.
* Bad: start-up takes about 0.3 s longer on an ST7789.

### Confirmation

On the owner's board, the ID reads `81B3` and `panel` says `ST7789`. The board does not answer the ILI9341's indexed register reads. How it looks can only be judged on the screen itself.
