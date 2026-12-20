---
status: accepted
date: 2026-12-18
decision-makers: [project owner]
---

# Free ADS-B feeds, with adsbdb lookups and an offline fallback

## Context and Problem Statement

The radar needs aircraft positions around a point, refreshed every few seconds, from a free API. The Overhead and Details screens also need the airline, route and aircraft model, which most position feeds lack.

## Decision Drivers

* Free, with no key needed for the default.
* Type and registration in the feed where possible.
* Little memory: the ESP32 can't hold a large JSON document.

## Considered Options

1. adsb.lol as the default; adsb.fi, OpenSky and a custom readsb/tar1090 URL as choices.
2. OpenSky only.
3. A paid API (FlightAware, FR24).

## Decision Outcome

Chosen option: **1**.

* Responses are parsed as a stream with an ArduinoJson filter, in a background FreeRTOS task (`fetcher.cpp`).
* OpenSky uses its OAuth2 client-credentials flow when a client ID and secret are set, and anonymous access otherwise.
* Routes, airline names and models come from adsbdb.com, only for the selected, overhead and nearest flights, and are cached.
* `lookup.cpp` holds an offline table of common airlines and types, used when lookups fail or are turned off.

### Consequences

* Good: works out of the box with no account; a home receiver can be used instead.
* Bad: routes come from schedules and can be wrong; the page says so.

### Confirmation

`/api/status` shows the feed OK with a recent data age, and the Overhead card shows the route and model for a flight with adsbdb data.
