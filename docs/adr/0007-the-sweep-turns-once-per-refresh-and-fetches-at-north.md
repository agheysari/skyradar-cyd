---
status: accepted
date: 2026-12-19
decision-makers: [project owner]
---

# The sweep turns once per refresh, and refreshes start at north

## Context and Problem Statement

The sweep turned at a fixed speed, unrelated to when the data changed. The owner asked for one turn per refresh, or a set speed, and for each refresh to happen as the beam passes north, like a real radar's update.

## Considered Options

1. The turn period is the refresh interval (or a set number of seconds). The fetch task starts a refresh at the next north pass once one is due.
2. Move the beam to north when new data arrives.
3. Keep the two independent.

## Decision Outcome

Chosen option: **1**.

* `sweepSec` 0 means one turn per effective refresh interval; 1–600 is a fixed period.
* The beam angle is worked out once per frame. When it passes north, the UI calls `fetcherSweepNorth()`. Every frame calls `fetcherSweepAlive()`.
* While the sweep has been seen in the last 2 s, the fetcher waits for north once a refresh is due (700 ms early is allowed). If north doesn't come within one more interval, it fetches anyway.
* With the sweep off screen, refreshes run on the plain timer.
* The refresh is requested at north. The data arrives a moment later, depending on the network.

### Consequences

* Good: the screen updates in step with the beam.
* Bad: with a fixed sweep slower than the refresh interval, refreshes slow to one per turn.

### Confirmation

With refresh 5 s and the sweep matched, `/api/status` shows one fetch about every 5 s.
