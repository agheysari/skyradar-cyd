---
status: accepted
date: 2026-12-19
decision-makers: [project owner]
---

# 16-bit strips with DMA double buffering and per-strip culling

## Context and Problem Statement

A full 320×240 16-bit frame buffer needs 150 KB, which the ESP32 can't spare next to Wi-Fi and TLS. Drawing straight to the panel flickers. The first version drew 8-bit sprites, but the themes needed smooth 16-bit gradients. The first 16-bit version took 50–60 ms a frame: pushing a frame alone took about 33 ms at the 40 MHz SPI clock, and the sweep looked jerky.

## Decision Drivers

* No flicker, and a smooth sweep (about 30 fps on Radar).
* 16-bit colour for the theme gradients.
* Free heap above about 100 KB for networking.

## Considered Options

1. Two 320×30 16-bit sprites (19 KB each). Draw one strip while DMA sends the other. Skip any drawing outside the current strip.
2. One strip sprite, pushed without DMA.
3. Go back to 8-bit sprites.
4. Redraw only the parts that change.

## Decision Outcome

Chosen option: **1**.

* `frame()` calls the screen's draw function once per strip, with a viewport offset. `pushImageDMA` sends a strip while the next one is drawn.
* `inStrip`, `row`, `ring`, `triStrip` and the text helpers return early for rows outside the strip. Aircraft positions are worked out once per frame.
* If DMA or the second sprite can't be allocated, it falls back to one sprite and `pushSprite`.
* `/api/status` reports `frameMs` and `pushMs`.

Option 4 was tried for the scope and removed: it saved little and made the code harder to follow.

### Consequences

* Good: about 35 ms a Radar frame (about 28 fps), with no flicker.
* Bad: every drawing call has to respect the strip bounds, or it costs time in all 8 strips.

### Confirmation

`frameMs` on Radar stays below about 40 ms after any drawing change.
