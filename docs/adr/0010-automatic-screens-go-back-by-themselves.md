---
status: accepted
date: 2026-12-23
decision-makers: [project owner]
---

# Screens opened by the device go back by themselves

## Context and Problem Statement

When a plane came overhead, the device switched to Overhead. After the plane left it waited 8 s before switching back, and showed "Clear skies" meanwhile. The owner wants "Clear skies" only when Overhead is the chosen screen, a choice of how long the automatic switch lasts, and a way back from Details when its flight has left.

## Considered Options

1. Go back as soon as the overhead list is empty, with an optional time limit (`overheadHoldSec`).
2. Keep the 8 s wait, but hold the last aircraft's card on screen.

## Decision Outcome

Chosen option: **1**.

* `sAutoSwitched` marks an Overhead screen opened by an arrival. It goes back to the previous screen as soon as no plane is overhead. If the plane leaves between the check and the drawing, `renderOverhead` draws the previous screen, so "Clear skies" never flashes up.
* `overheadHoldSec` is 0 for "until the plane leaves" (the default), or a number of seconds. A timed stay can end with the plane still overhead, so in this mode each newly arrived aircraft triggers the switch, not only the first into an empty zone. A tap restarts the time.
* The card follows the aircraft that arrived, or the one tapped to, by its ICAO address. The list is sorted by distance, so a position in it is not a fixed aircraft.
* `detailGoneSec` (default 10, 0 = stay) returns from Details to the start-up view once its aircraft has been out of the feed that long.

### Consequences

* Good: no empty screen that nobody asked for.
* Bad: an aircraft that drops out of the feed for one refresh, or skims the edge of the radius, makes the screen go back and switch again. The 8 s wait used to hide that.

### Confirmation

With `overheadHoldSec` 0 and then a few seconds, `view` in `/api/status` goes from Overhead back to the previous screen when the last plane leaves or the time is up.
