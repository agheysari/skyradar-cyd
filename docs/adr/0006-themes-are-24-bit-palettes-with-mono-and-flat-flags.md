---
status: accepted
date: 2026-12-19
decision-makers: [project owner]
---

# Themes are 24-bit palettes with mono and flat flags

## Context and Problem Statement

The owner asked for colour themes. They should look like real radar displays: military green, the original night red, and a Matrix-style high-contrast green CRT. There should also be classic and multi-colour themes, on black and on tinted backgrounds. The settings page has to preview them without a device.

## Considered Options

1. A `Theme` table of 0xRRGGBB colours per role, converted to RGB565 when applied, with two flags: `mono` and `flat`.
2. RGB565 constants per theme.
3. One accent colour per theme, with the rest computed from it.

## Decision Outcome

Chosen option: **1**.

* Roles: scope, bg, ring, ringDim, gridTxt, panel, btn, head, text, dim, acc, sel, rowSel, rowAlt and glow.
* `mono`: aircraft are drawn in the text colour instead of by altitude.
* `flat`: outlines replace filled header, panel, buttons, tiles and list rows (used by Vintage CRT).
* The sweep fades quadratically from bg to scope, tinted toward glow.
* Night red (index 4) can replace the chosen theme during night hours.
* The page's `THEMES` array mirrors ui.cpp in the same order, and draws each preview card from the same colours. Indexes never change, because they are saved in settings. New themes are added at the end and placed in a group by `THEME_GROUPS`.

### Consequences

* Good: a new theme is one table row and one page entry; the preview matches the device.
* Bad: the two tables must be kept in step by hand.

### Confirmation

Saving each theme index through `/api/config` changes the device, and each page card matches the screen.
