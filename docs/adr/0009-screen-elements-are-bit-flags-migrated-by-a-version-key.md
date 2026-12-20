---
status: accepted
date: 2026-12-19
decision-makers: [project owner]
---

# Screen elements are bit flags, migrated by a version key

## Context and Problem Statement

The owner asked to switch each element of the Radar, Overhead and Details screens on or off. The list grows often: type and registration were split into two rows, and the Details info line got its own switches.

## Considered Options

1. One integer per screen (`radarShow`, `ohShow`, `dtShow`), with one fixed bit per element. A version key (`rsVer`) marks when a bit's meaning changed.
2. One boolean setting per element.

## Decision Outcome

Chosen option: **1**.

* Bit numbers never change. A new element takes the next free bit and is added to the `*_ALL` default.
* When one bit splits into two, the version key goes up, and `settingsLoad` sets the new bit for settings saved before it. For example, before `rsVer` 2, `RS_P_TYPE` covered type and registration, so `RS_P_REG` is set to match it.
* The page shows one checkbox per bit, in collapsible groups.

### Consequences

* Good: one setting per screen; old settings keep their meaning.
* Bad: a page loaded before a firmware update doesn't know new bits, and saving from it clears them. Reload the page after an update.

### Confirmation

Settings saved by older firmware load with every element they showed still showing.
