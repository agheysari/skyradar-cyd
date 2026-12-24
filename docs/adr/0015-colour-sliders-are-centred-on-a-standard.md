---
status: accepted
date: 2026-12-23
decision-makers: [project owner]
---

# Colour sliders are centred on a standard for each display chip

## Context and Problem Statement

With the ST7789 set up properly (ADR-0014), the owner's panel still looked a little pale and bluish. A correction of the finished pixels fixed that. How colours look also depends on the person, the viewing angle and the panel, so everyone needs to be able to adjust them, in both directions. The `colorBoost` setting from ADR-0014 started at 0 and only went up.

## Considered Options

1. Two sliders from 0 to 100, where 50 is a standard that suits the display chip.
2. Two sliders that start at 0 (no correction) and only go up.

## Decision Outcome

Chosen option: **1**. It replaces `colorBoost`.

* `colorStrength` goes from paler to richer, and `warmth` from cooler to warmer. Both default to 50.
* On an ST7789 that the firmware detected, 50 is a mild correction: a strength of 25 and a warmth of 20 inside `frame()`. Twice that was tried first and went a bit too far. On other boards 50 leaves the pixels alone. The stored numbers don't depend on the chip.
* The correction runs on each strip just before it is sent, so it covers every theme and leaves `/api/screen` unchanged. Results are kept in a 2 KB table, because a screen has few different colours.

### Consequences

* Good: a new ST7789 board looks right without changing anything.
* Bad: the standard was judged by eye on one panel. Others may differ.
* Bad: the correction adds a little time to each frame on ST7789 boards.
