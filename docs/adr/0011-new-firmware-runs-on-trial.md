---
status: accepted
date: 2026-12-23
decision-makers: [project owner]
---

# New firmware runs on trial and goes back if it fails

## Context and Problem Statement

Updates are uploaded over Wi-Fi into the spare firmware slot. By default, Arduino accepts a new version before `setup()` runs, so a version that crashes at start-up restarts for ever and needs a USB cable. Once the project is public, other people will hit any bad release.

## Considered Options

1. The bootloader's own rollback, with the firmware deciding when to accept itself.
2. Count failed starts in NVS and switch slots from the firmware.

## Decision Outcome

Chosen option: **1**. It needs no working code in the new version.

* `verifyRollbackLater()` returns true, so a new version stays "pending". Any restart while it is pending makes the bootloader start the previous version.
* A background task (`rollback.cpp`) accepts the version once, for 30 s without a break, frames are being drawn, Wi-Fi is connected and the settings page answers a request from the device itself. The page counts because without it no further update could be sent. The flight feed doesn't count: a provider being down is not a firmware fault.
* If that hasn't happened within 5 minutes, the task restarts the device, which goes back. The limit is longer than the Wi-Fi retries and setup portal together.
* While on trial, uploads are refused, because they would overwrite the version to go back to.
* A reboot or Wi-Fi reset from the settings page accepts the version first, since the owner asked for that restart.
* `/api/status` has `update`: `ok`, `checking` or `failed`. The page shows a line for the last two.

### Consequences

* Good: a bad update repairs itself.
* Bad: cutting the power during the first minute also goes back to the old version. The update then has to be sent again.
* Bad: settings are not rolled back. Older firmware ignores keys it doesn't know, so a setting must not change meaning without a version key (ADR-0009).
* Only updates over Wi-Fi are covered. A version flashed over USB starts as accepted.

### Confirmation

Build with `PLATFORMIO_BUILD_FLAGS=-DTEST_BAD_UPDATE=1` (crashes at start-up, 3 times at most) or `"-DTEST_BAD_UPDATE=2 -DTRIAL_LIMIT_MS=40000UL"` (never healthy), and upload it. The device must come back on the previous version with `update` set to `failed`. A normal build must go from `checking` to `ok`.
