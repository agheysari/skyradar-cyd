# Architecture Decision Records

Decisions use the [MADR](https://adr.github.io/madr/) template, version 4, with the same conventions as the owner's other projects.

* **Filename:** `NNNN-kebab-case-title.md`, numbered in sequence. A number is never reused.
* **Status:** `proposed` → `accepted` → `deprecated` or `superseded by ADR-NNNN`, or `rejected`.
* **Superseding:** add a new record and set the old one's status. Accepted records are not rewritten.
* **Confirmation:** every record says how the decision is checked.

Records 0001–0009 were written on 2026-12-20. They record decisions made while the project was built (2026-12-18 to 12-20), each one confirmed on the device.

## Index

| ADR | Title | Status |
|---|---|---|
| [0001](0001-platformio-arduino-and-pinned-libraries.md) | PlatformIO, the Arduino framework and pinned libraries | accepted |
| [0002](0002-the-settings-page-is-one-html-file-in-the-firmware.md) | The settings page is one HTML file embedded in the firmware | accepted |
| [0003](0003-free-ads-b-feeds-with-adsbdb-lookups.md) | Free ADS-B feeds, with adsbdb lookups and an offline fallback | accepted |
| [0004](0004-settings-are-one-json-blob-and-secrets-are-write-only.md) | Settings are one JSON blob in NVS, and secrets are write-only | accepted |
| [0005](0005-16-bit-strips-with-dma-double-buffering.md) | 16-bit strips with DMA double buffering and per-strip culling | accepted |
| [0006](0006-themes-are-24-bit-palettes-with-mono-and-flat-flags.md) | Themes are 24-bit palettes with mono and flat flags | accepted |
| [0007](0007-the-sweep-turns-once-per-refresh-and-fetches-at-north.md) | The sweep turns once per refresh, and refreshes start at north | accepted |
| [0008](0008-the-browser-writes-the-posix-time-zone-rule.md) | The browser writes the POSIX time-zone rule | accepted |
| [0009](0009-screen-elements-are-bit-flags-migrated-by-a-version-key.md) | Screen elements are bit flags, migrated by a version key | accepted |
| [0010](0010-automatic-screens-go-back-by-themselves.md) | Screens opened by the device go back by themselves | accepted |
| [0011](0011-new-firmware-runs-on-trial.md) | New firmware runs on trial and goes back if it fails | accepted |
| [0012](0012-weather-from-open-meteo-or-metar.md) | Weather comes from Open-Meteo or the nearest airport's METAR | accepted |
| [0013](0013-each-radar-corner-shows-a-chosen-item.md) | Each radar corner shows a chosen item | accepted |
| [0014](0014-detect-the-display-chip.md) | Detect the display chip and set up the ST7789 properly | accepted |
| [0015](0015-colour-sliders-are-centred-on-a-standard.md) | Colour sliders are centred on a standard for each display chip | accepted |
