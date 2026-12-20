---
status: accepted
date: 2026-12-19
decision-makers: [project owner]
---

# The browser writes the POSIX time-zone rule

## Context and Problem Statement

The ESP32 keeps time with a POSIX TZ string (for example `MST7MDT,M3.2.0,M11.1.0`). It has no IANA time-zone database. The owner asked for any zone, and for rule changes to be handled.

## Considered Options

1. The page lists all IANA zones. The browser works out the POSIX rule from its own `Intl` data, and the device stores both the name and the rule.
2. A fixed table of POSIX strings in the firmware.
3. Look up the rule from an online service on the device.

## Decision Outcome

Chosen option: **1**.

* `posixTz()` in index.html samples the zone's offsets over the coming year to find the standard and daylight offsets and their switch dates.
* There is also an auto-detect option and a Custom POSIX field.
* The Info screen shows the zone name and local time.

### Consequences

* Good: any zone works, and a rule change only needs an up-to-date browser and a save.
* Bad: the device doesn't learn about rule changes on its own; the README tells the user to choose the zone again.

### Confirmation

With a zone chosen in an up-to-date browser, the device's clock matches the PC's.
