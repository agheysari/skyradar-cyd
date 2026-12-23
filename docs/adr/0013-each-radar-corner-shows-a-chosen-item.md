---
status: accepted
date: 2026-12-23
decision-makers: [project owner]
---

# Each radar corner shows a chosen item

## Context and Problem Statement

The radar circle leaves four free corners. Clock, data age, location name and weather each had a fixed corner and a switch. The owner wants to choose what each corner shows, including new items such as sunrise and sunset.

## Considered Options

1. One setting per corner, holding the item it shows.
2. Keep one switch per item, with fixed places.

## Decision Outcome

Chosen option: **1**.

* `cornerTL`, `cornerTR`, `cornerBL` and `cornerBR` hold a `CornerItem` number. The numbers are stored, so new items go at the end. `CORNERS` in `index.html` has the same order.
* `radarCorner()` draws any item in any corner. Rows are stacked from the screen edge inwards, because the circle leaves the most room at the edge: about 90 px for the first small row, 44 px for the second large one.
* `rsVer` 4 sets the corners from the old switches in `radarShow`. Those bits are no longer used and keep their numbers (ADR-0009).
* "NO DATA" replaces the top right item while the feed is failing.
* Sunrise and sunset are worked out on the device.
* "Today" counts are kept in RAM only, to spare the flash, so a restart clears them. Planes seen uses 4 KB of hashed bits instead of a list of addresses.

### Consequences

* Good: a new item needs one enum value, one `case` and one line on the page.
* Bad: planes seen is about 1% low at 700 aircraft a day.
* Bad: settings that showed both the weather and the location name keep only the weather.

### Confirmation

Sunrise and sunset match published times to within 1 minute for London, New York, Sydney and Tokyo, and show "--:--" for Tromsø in December. `/api/status` has `seenToday`, `closestToday` and `closestNm`.
