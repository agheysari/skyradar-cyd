---
status: accepted
date: 2026-12-18
decision-makers: [project owner]
---

# Settings are one JSON blob in NVS, and secrets are write-only

## Context and Problem Statement

There are many settings, and more are added often. They must survive reboots and firmware updates, and old saved settings must still load after new ones are added. The API key, OpenSky secret and page password must not be readable from the page.

## Considered Options

1. One JSON string in NVS (`Preferences`, namespace `skyradar`, key `cfg`), using the same JSON as the web API.
2. One NVS key per setting.
3. A binary struct in NVS.

## Decision Outcome

Chosen option: **1**.

* `settingsDefaults` sets every field first, so a missing key keeps its default. Every number read is range-checked.
* Saves are delayed 5 s after the last change, to limit flash wear.
* `GET /api/config` never returns secrets, only `apiKeySet`-style flags. In a POST, an empty secret keeps the stored value, and `<key>Clear: true` erases it. Secrets are read back only from storage.
* The optional page password uses HTTP basic auth (user `admin`).
* The factory reset keeps Wi-Fi, touch calibration and Invert colours, because without them the device may be unreachable or unusable.

### Consequences

* Good: new settings need no migration code, only a default.
* Bad: the whole blob is rewritten on each save.

### Confirmation

A setting added in a new firmware shows its default after an OTA update, and `GET /api/config` contains no secret values.
