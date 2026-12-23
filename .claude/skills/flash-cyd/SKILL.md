---
name: flash-cyd
description: Build the SkyRadar firmware, flash it to the Cheap Yellow Display over USB, and check it on the device (status, frame time, settings). Use after any change to src/ or web/index.html, or when asked to build, flash, upload or test on the CYD.
---

# Build, flash and check SkyRadar

Read `CLAUDE.md` first.

## 1. Check the settings page (if web/index.html changed)

- Serve `web/index.html` with a small mock server that answers `GET /api/config` (a full config JSON), `GET /api/status` and `GET /api/aircraft`.
- Open it in the built-in browser. Check for console errors, that `gather()` returns the new fields, and the layout at 375 px wide.
- Stop the mock server afterwards (only the process you started).

## 2. Build and flash

```
PLATFORMIO_WORKSPACE_DIR="<short folder without spaces>" python -m platformio run -e cyd -t upload --upload-port COM4
```

- Run it in the background: a full build takes a few minutes.
- Success shows `Hash of data verified` and `[SUCCESS]`.
- If COM4 is missing and the device answers at `http://skyradar.local`, upload over Wi-Fi instead (see `CLAUDE.md`). `{"ok":true}` means it was accepted; `fw` in `/api/status` must then show the new version.
- If COM4 is missing and there is no Wi-Fi either, the cable may be power-only or the CH340 driver is missing. Ask the owner; don't guess another port.
- A build-only check: drop `-t upload --upload-port COM4`.

## 3. Check on the device

Wait about 15 s for it to reboot and join Wi-Fi, then:

```
curl -s http://skyradar.local/api/status
curl -s http://skyradar.local/api/config
```

Use the IP address if `.local` does not resolve.

- `status` should be OK, with `frameMs` about 35–40 on Radar and free heap above about 100 KB.
- Any new setting should be in `/api/config` with its default value.
- Check that the page served by the device has the new controls: `curl -s http://<ip>/ | grep -c '<something new>'`.
- If you POST a test change to `/api/config`, restore the owner's value afterwards.
- Never call `do=factory` or `do=wifireset` without asking.

## 4. Report

- Say what was flashed and what you checked.
- Say what you could not check, such as how something looks on the screen. The owner checks the display.
