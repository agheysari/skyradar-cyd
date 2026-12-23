---
status: accepted
date: 2026-12-23
decision-makers: [project owner]
---

# Weather comes from Open-Meteo or the nearest airport's METAR

## Context and Problem Statement

The owner asked for the weather at the configured location in a corner of the radar, with a choice of source and a way to hide it. ADR-0003 asks for free feeds that need no key.

## Considered Options

1. Open-Meteo: a forecast model for any point on earth.
2. METAR reports from aviationweather.gov: measured, but only at airports.
3. MET Norway: free, but every client must identify itself with contact details.
4. OpenWeatherMap: needs a key.

## Decision Outcome

Chosen option: **1 as the default and 2 as the alternative**.

* Weather is fetched by the existing fetch task, between flight updates, so there is never a second TLS connection (heap, ADR-0005). It is refreshed every 15 minutes, 2 minutes after a failure, and at once when the location or source changes.
* For METAR, the nearest station within 1 degree is used, or within 3 degrees if there is none.
* Both sources are reduced to seven conditions, one symbol each. Day or night is worked out on the device from the clock and location.
* Coordinates are sent with two decimals (about 1 km).
* Weather older than 2 hours is not shown.
* It is fetched only while a radar corner is set to show it (ADR-0013). `RS_WX_WIND` in `radarShow` is the wind line.

### Consequences

* Good: no key and no extra task.
* Bad: Open-Meteo's free service is for non-commercial use and asks for credit, which the settings page and README give.

### Confirmation

`weather` in `/api/status` shows the condition, temperature, wind, source and age. Changing the source or location replaces it within seconds.
