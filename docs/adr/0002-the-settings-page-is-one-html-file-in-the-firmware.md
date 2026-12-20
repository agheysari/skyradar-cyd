---
status: accepted
date: 2026-12-18
decision-makers: [project owner]
---

# The settings page is one HTML file embedded in the firmware

## Context and Problem Statement

Everything is configured from a phone or PC on the LAN: location, data source, views, what is on screen, themes, the chime and the system. The page must work with no internet access beyond the device, and must not need a separate upload step.

## Considered Options

1. One self-contained `web/index.html` (inline CSS and JS), converted to a C header at build time and served from flash.
2. Files in a LittleFS partition, uploaded separately.
3. A page hosted on the internet that talks to the device.

## Decision Outcome

Chosen option: **1**.

* `tools/embed_html.py` runs before each build and writes `src/web_page.h`, which is generated and not committed.
* The page talks to a small JSON API: `/api/config`, `/api/status`, `/api/aircraft`, `/api/action` and `/update` for OTA.
* The firmware and page always match, because they ship in one image.
* The place search and map preview use OpenStreetMap from the browser. The page works without them.

### Consequences

* Good: one image to flash or upload over OTA; the page can't drift from the firmware.
* Bad: the page counts against the app slot, so it has to stay small (no frameworks).

### Confirmation

After a flash, the page served by the device contains the newest controls, and `gather()` returns every field that `/api/config` accepts.
