# SkyRadar for the Cheap Yellow Display

A live flight radar for the **ESP32-2432S028R** ("Cheap Yellow Display", 2.8" 320×240 touch screen). It uses free ADS-B APIs to show the aircraft around you. Everything is configured from a web page that any phone or PC on your network can open.

## Screens

Each screen is laid out for the 320×240 panel in landscape. To change screen, tap the header (or the **VIEW** button on Radar), or press the board's **BOOT** button. The dots at the right of the header show which screen you are on.

| Screen | What's on it |
|---|---|
| **Radar** | A 240×240 scope with range rings, a north marker and an animated sweep. Aircraft are drawn as arrows coloured by altitude (orange is low, magenta is above 40,000 ft). Each has a callsign tag, altitude in hundreds of ft with a climb/descent arrow, a position trail and a 1-minute heading line. The 80 px side panel has **−/+** range buttons (2–150 nm / 5–250 km / 2–150 mi), the selected or nearest flight (callsign, type, registration, airline, altitude with a climb/descent icon, speed, distance, route), and a VIEW button. Each corner shows something you choose: clock and date, weather, sunrise and sunset, the closest plane today, planes seen today, an altitude colour key, the location name or the data age. Tap an aircraft to select it: the button becomes **DETAILS**. |
| **Overhead** | A full-screen card for whatever is overhead right now: large callsign, airline, route (e.g. **LHR → KRK** with city names), aircraft model, registration, ICAO type and squawk. Below are tiles for altitude (plus vertical rate and a climb/descend/level icon), speed, heading (with an arrow) and distance/direction. Tap left or right to step through several aircraft, or the back arrow to return to the start-up view. With nothing overhead it shows "Clear skies" and the next closest aircraft, with its model, altitude, speed and heading. |
| **Details** | Opened from the radar with an aircraft selected. The Overhead card for that aircraft, plus an info line with ICAO hex, squawk, category, owner and position. Each part can be switched off under On screen → Details page. Tap anywhere to go back to the radar. If the aircraft leaves the feed, the screen counts down and returns to the start-up view. |
| **Nearest** | A table of the 9 nearest aircraft: flight, type, altitude (colour-coded, with a climb/descent marker), speed, distance and direction. Tap a row to show that aircraft on the radar. |
| **Info** | The settings URL in large text, `http://skyradar.local`, Wi-Fi network and signal, feed status, location, local time and time zone, uptime and firmware version. |

On start-up, a screen shows the settings address for 15 s. After that it is always on the Info screen.

**Extras:**
- The device switches to Overhead automatically when a plane arrives. It switches back when the plane has gone, or after a set time. "Clear skies" is only shown if you (or auto-cycle) opened Overhead.
- **Climb/descent icons:** an up or down triangle next to the altitude. Level flight (up to 300 ft/min either way) shows a flat bar on Overhead and Details, and no icon on the radar. One switch under On screen hides them all.
- It plays a **flyby chime** when a new plane comes overhead.
- **RGB LED:** blinks green while something is overhead and red for emergency squawks (7500/7600/7700). Emergency aircraft are also boxed in red on the radar.
- **Night dimming** and **quiet hours**, so the screen and chime don't disturb you at night.

## Data sources (all free)

| Provider | Key needed | Notes |
|---|---|---|
| **adsb.lol** (default) | no | Community feed. Includes type and registration. |
| **adsb.fi** | no | Similar to adsb.lol, adds type descriptions. |
| **OpenSky Network** | optional | Anonymous: one update every ~4 min. A free account (OAuth2 client ID and secret) allows one every 25 s. Has no aircraft type, so the type is looked up online. |
| **Custom** | optional | Your own receiver (readsb / tar1090 / dump1090 `aircraft.json`) or any readsb-compatible API. The URL template accepts `{lat}` `{lon}` `{radius}` `{radius_km}` `{key}`. An API key can also be sent as an HTTP header. |

**Weather** comes from [Open-Meteo](https://open-meteo.com/) (default, a forecast model for your exact spot) or from the nearest airport's latest report (METAR, via aviationweather.gov). Both are free without a key; Open-Meteo's free service is for non-commercial use. It is updated every 15 minutes.

Routes, airline names and aircraft models come from **adsbdb.com** (free, no key). They are looked up only for the selected, overhead and nearest flights, and are cached. An offline table of common airlines and types is used as a fallback. Routes come from schedules and can occasionally be wrong.

## Settings page

Open `http://<device-ip>` or `http://skyradar.local`. You can set:

- **Location:** place search (OpenStreetMap), latitude/longitude, a map preview, and the name shown on screen.
- **Data source:** provider, API key or header, OpenSky credentials, refresh interval, online lookups.
- **Views:** which screens are in the cycle, start-up screen, radar range, overhead radius and ceiling, auto-switch to Overhead and how long to stay there (until the plane leaves, or a number of seconds), how long to stay on Details once its flight is gone, auto-cycle timer.
- **Filters:** minimum and maximum altitude, hide aircraft on the ground.
- **Sweep speed:** one turn per data refresh (default), or a set number of seconds per turn. While the sweep is on screen, each refresh is requested as the beam passes north.
- **On screen:** switch each element of the Radar and Overhead screens on or off: sweep, labels, trails, vectors, ring distances, compass letters, and each side-panel field; on Overhead the airline, route, model, registration line, each tile (the rest share the width) and "next closest". One switch covers the climb/descend/cruise icons on all screens with them.
- **Radar corners** (under On screen): what each of the four corners shows, or nothing. The "today" items count from midnight or the last restart, for aircraft within the radar range (or the overhead radius if that is larger). Planes seen is approximate (about 1% low on a busy day).
- **Radar weather** (under On screen): wind line, source (Open-Meteo or nearest airport), °C or °F.
- **Units:** nm/km/mi, ft/m, kt/km/h/mph.
- **Display** (in collapsible groups): colour theme picked from preview cards (multi-colour on black: Spectrum, Neon, Ember; multi-colour on tinted backgrounds: Aurora, Sunset, Ocean, Synthwave; classic: Amber, Arctic blue, Midnight, Graphite, Teal, Crimson, Sand, High contrast; single colour: Military green, Vintage CRT, Night red), brightness, night hours with dimming and an optional switch to Night red, rotate 180°, invert colours, LED alerts, touch calibration.
- **Flyby chime:** on/off, volume, quiet hours, test button.
- **System:** reset to defaults (keeps Wi-Fi, touch calibration and Invert colours), time zone (any IANA zone, e.g. America/Denver, auto-detect, or a custom POSIX rule), hostname, optional page password (user `admin`), reboot, Wi-Fi reset, firmware upload (OTA).
- A live table of nearby aircraft.

Settings are saved to flash and take effect immediately. A hostname change needs a reboot.

The device stores a POSIX time-zone rule worked out by your browser from its own time-zone database. When a region changes its clock rules, open the page in an up-to-date browser, choose the zone again and save.

## Build & flash

1. Install [PlatformIO](https://platformio.org/) (the VS Code extension, or `pip install platformio`).
2. Connect the CYD over USB and run:

   ```
   pio run -e cyd -t upload
   ```

   If `pio` isn't recognised (installed with pip but not on PATH), use `python -m platformio run -e cyd -t upload` instead. On Windows the board needs the **CH340 driver** (Windows Update → Optional updates, or CH341SER from wch-ic.com) before it gets a COM port.

   For the newer **2-USB (micro-USB + USB-C)** boards, use `-e cyd2usb`. If the colours look wrong, toggle **Invert colours** on the settings page.

3. On first boot, the screen shows a Wi-Fi network called `SkyRadar-XXXX`. Join it on your phone and pick your home Wi-Fi in the page that opens. The device restarts and shows the settings address.
4. Open the address and set your **location** first. The default location is London Heathrow.

> **Windows note:** if the library download fails with "filename too long", the project folder path is too long. Set a short build folder first, e.g. `set PLATFORMIO_WORKSPACE_DIR=C:\pio-skyradar`, or move the project closer to the drive root.

Later updates can be uploaded from the settings page using `.pio/build/cyd/firmware.bin`, so you don't need a USB cable again.

**If an update goes wrong,** the device goes back to the version it had. New firmware runs on trial for about a minute: it is kept once the screen, Wi-Fi and settings page have all worked for 30 seconds. If it crashes or restarts before that, or isn't working within 5 minutes, the previous version starts again and the settings page says so. Keep the device powered during that minute, as cutting the power also counts as a failed start. This protects updates sent from version 1.2.0 or later, over Wi-Fi. It does not apply to flashing over USB.

## Hardware notes

- **Touch:** if taps land in the wrong place, press *Calibrate touch on device* on the settings page and touch the two crosshairs.
- **Speaker:** the chime needs a small 8 Ω speaker (~1 W) plugged into the 2-pin **SPEAK** connector. The board has an amplifier, but no speaker comes with it.
- **Enclosure:** the USB port can be on either side. Use *Rotate screen 180°* to match.

## Project layout

```
platformio.ini        board config, TFT_eSPI pin setup, two board variants
src/main.cpp          boot sequence, Wi-Fi setup portal, input, main loop
src/fetcher.cpp       background task: provider APIs (streamed JSON), adsbdb lookups
src/ui.cpp            all screens, touch handling, auto view logic, LED
src/web.cpp           settings web server + JSON API + OTA update
src/settings.cpp      settings struct, JSON <-> NVS storage
src/rollback.cpp      trial period for new firmware, return to the old version
src/sound.cpp         DAC-synthesised chime on GPIO26
src/lookup.cpp        offline airline / aircraft type tables
web/index.html        settings page (embedded into the firmware at build time)
tools/embed_html.py   generates src/web_page.h from web/index.html
```

JSON API: `GET /api/config`, `POST /api/config`, `GET /api/status`, `GET /api/aircraft`, `POST /api/action?do=reboot|wifireset|calibrate|nextview|refresh|testsound|factory`, `POST /update`.

## Licence

MIT, see [LICENSE](LICENSE). Flight data comes from the providers above, under their own terms.
