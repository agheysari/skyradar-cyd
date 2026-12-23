# SkyRadar CYD

A flight radar for the ESP32-2432S028R ("Cheap Yellow Display"). README.md describes the screens, settings and data sources. Decisions are in [docs/adr](docs/adr/README.md): read the index before you change rendering, settings storage, themes, the fetch timing or time zones.

## Build and flash

Use the `flash-cyd` skill (`.claude/skills/flash-cyd`). In short:

```
python -m platformio run -e cyd -t upload --upload-port COM4
```

- `pio` is not on PATH here; use `python -m platformio`.
- The project path has a space and is long. Set `PLATFORMIO_WORKSPACE_DIR` to a short folder with no spaces (any folder outside the project works).
- Without a USB connection, build and then upload over Wi-Fi: `curl -H "Expect:" -F "firmware=@<workspace>/build/cyd/firmware.bin" http://skyradar.local/update`. Fetching pauses during an upload: HTTPS requests at the same time crash the board (firmware 1.0.0 has this fault).
- After a Wi-Fi upload the new version is on trial for about a minute (ADR-0011): `update` in `/api/status` goes from `checking` to `ok`. Until then it refuses uploads, and a power cut or crash brings back the old version. `failed` means the last update went back.
- The board is on COM4 (CH340). The owner's board has an ST7789, which the `cyd` build detects (ADR-0014). `-e cyd2usb` is a fallback.
- A pre-build script regenerates `src/web_page.h` from `web/index.html`. Never edit `web_page.h`; it is not committed.

## The device

- The owner's CYD answers at `http://skyradar.local` or its IP address on the LAN (shown on the Info screen).
- `GET /api/status` reports `frameMs` and `pushMs`. Check them after any change to drawing. Radar frames are about 35–40 ms.
- `GET /api/screen` is a BMP of what the display shows, with the Wi-Fi name, IP address and coordinates hidden. `POST /api/action?do=tap&x=&y=` taps the screen. Use both to check drawing. README pictures are in `docs/images`: take them at a public location, never the owner's.
- `GET/POST /api/config` reads and changes settings. Restore any setting you change for a test.
- Never call `/api/action?do=factory` or `do=wifireset` on the owner's device without asking: they wipe settings.

## Conventions

- **The page and firmware go together.** A new setting needs: a field in `Settings` (settings.h), a default, JSON read and write with range checks (settings.cpp), a control in `web/index.html` (`gather()` and `fill()`), and a README line.
- **Bit flags never move.** `radarShow`, `ohShow` and `dtShow` bits keep their numbers. When an existing bit's meaning splits, bump the version key and migrate in `settingsLoad` (ADR-0009).
- **Themes are mirrored.** `THEMES` in ui.cpp and `THEMES` in index.html must stay in the same order with the same colours. Group cards with `THEME_GROUPS`.
- **Drawing goes through the strip helpers** (`text`, `ftext`, `button`, `ring`, `triStrip`, `inStrip`, `row`). Anything drawn outside them must skip rows outside the current strip, or the frame rate drops (ADR-0005).
- **Secrets are write-only.** `GET /api/config` returns only `apiKeySet`, `osClientSecretSet` and similar. An empty value in a POST keeps the stored secret.
- **Check the page in a browser before flashing.** Serve `web/index.html` from a small mock of `/api/config` and `/api/status`, and check it at desktop and 375 px widths.
- **Describe a design before building it.** The owner asked for this. For a new screen or a visible change, say how it will look first. Then build it without waiting, unless they ask you to wait.
- Plain wording in the README and on the settings page.
