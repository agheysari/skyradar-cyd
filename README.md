# SkyRadar: a live flight radar for the Cheap Yellow Display

**See the planes around you, live, on a small touch screen.** SkyRadar turns the ESP32-2432S028R ("Cheap Yellow Display", 2.8" 320×240) into a desk flight radar. It gets its data from free ADS-B feeds over Wi-Fi, so you need no antenna, account or API key.

<p align="center">
  <img src="docs/images/radar.png" width="48%" alt="Radar screen with eleven aircraft, a sweep, and a side panel showing the selected flight">
  <img src="docs/images/overhead.png" width="48%" alt="Overhead screen for a Cathay Pacific flight from Hong Kong to Dallas-Fort Worth">
</p>

- **Live radar** with a sweep, trails, heading lines and arrows coloured by altitude.
- **What's that plane?** When one flies over, the screen switches to its airline, route, model, altitude and speed.
- **Your choice in each corner:** clock, weather, sunrise and sunset, the closest plane today and more.
- **18 colour themes**, night dimming, and an optional chime and LED for flyovers.
- **Everything is set from a web page** on your phone or PC.
- **Updates over Wi-Fi.** If a new version doesn't work, the old one comes back by itself.

The pictures here were taken from a real device set to Dallas-Fort Worth airport.

**Contents:** [Screens](#screens) · [Themes](#themes) · [What you need](#what-you-need) · [Install](#install) · [Settings page](#settings-page) · [Data sources](#data-sources-all-free) · [Updating](#updating) · [Troubleshooting](#troubleshooting) · [For developers](#project-layout)

## Screens

To change screen, tap the header (or **VIEW** on the radar), or press the board's **BOOT** button. The dots at the top right show which screen you are on.

### Radar

<img src="docs/images/radar.png" width="420" align="right" alt="Radar screen">

Aircraft are arrows pointing the way they fly. The colour shows the altitude: orange is low, then yellow, green and blue, up to magenta above 40,000 ft. Each has its callsign, altitude in hundreds of feet, a trail, and a line showing where it will be in one minute.

The side panel shows the nearest flight, or the one you tap. A triangle means it is climbing or descending. **−** and **+** change the range (2–150 nm, 5–250 km or 2–150 mi). With a flight selected, the button opens its **DETAILS**.

Each corner can show the clock and date, weather, sunrise and sunset, the closest plane today, the number of planes seen today, an altitude colour key, the location name, the data age, or nothing.

<br clear="right">

### Overhead

<img src="docs/images/overhead.png" width="420" align="right" alt="Overhead screen">

A full-screen card for whatever is above you right now. If there are several, tap left or right to step through them. The back arrow returns to the start-up view.

SkyRadar can switch here by itself when a plane arrives, and back when it has gone or after a set time. If you open this screen while nothing is overhead, it says "Clear skies" and shows the next closest aircraft.

The icon under the altitude shows a climb, a descent, or a dash for level flight.

<br clear="right">

### Details

<img src="docs/images/details.png" width="420" align="right" alt="Details screen">

The same card for any aircraft you pick on the radar, with extra information: ICAO address, squawk, category, owner and position. Tap anywhere to go back. If the flight leaves the feed, the screen counts down and returns to the start-up view.

<br clear="right">

### Nearest

<img src="docs/images/nearest.png" width="420" align="right" alt="Nearest screen, a table of nine aircraft">

The nine nearest aircraft with type, altitude, speed, distance and direction. Tap a row to find that aircraft on the radar.

<br clear="right">

### Info

<img src="docs/images/info.png" width="420" align="right" alt="Info screen with the settings address">

The address of the settings page, plus the Wi-Fi signal, data feed, time, uptime and firmware version. The address is also shown for 15 seconds at start-up.

<br clear="right">

**Lights and sound:** the RGB LED blinks green while something is overhead and red for emergency squawks (7500, 7600, 7700). Emergency aircraft also get a red box on the radar. An optional chime plays when a new plane comes overhead, except during quiet hours.

## Themes

| Neon | Aurora |
|:---:|:---:|
| <img src="docs/images/theme-neon.png" width="400" alt="Neon theme"> | <img src="docs/images/theme-aurora.png" width="400" alt="Aurora theme"> |
| **Synthwave** | **Military green** |
| <img src="docs/images/theme-synthwave.png" width="400" alt="Synthwave theme"> | <img src="docs/images/theme-green.png" width="400" alt="Military green theme"> |

The other pictures use Graphite. There are also Spectrum, Ember, Sunset, Ocean, Amber, Arctic blue, Midnight, Teal, Crimson, Sand, High contrast, Vintage CRT and Night red. Military green, Vintage CRT and Night red use a single colour, so they don't colour aircraft by altitude.

## What you need

- An **ESP32-2432S028R** board. These come with one of two display chips. SkyRadar was built and tested on a board with the **ST7789**. It also supports the **ILI9341**, but that hasn't been tried on a real board yet.
- A USB **data** cable, for the first install only.
- 2.4 GHz Wi-Fi. The board does not support 5 GHz.
- Optional: a small 8 Ω speaker (about 1 W) for the chime. It plugs into the 2-pin **SPEAK** connector.

## Install

1. Install [Git](https://git-scm.com/downloads), which the build uses to fetch a library, and [PlatformIO](https://platformio.org/): the VS Code extension, or `pip install platformio`.
2. Download this project (**Code → Download ZIP** at the top of the page, or `git clone`), connect the board over USB, and run this in the project folder:

   ```
   pio run -e cyd -t upload
   ```

   The firmware finds out which display chip you have.

3. The screen shows a Wi-Fi network called `SkyRadar-XXXX`. Join it on your phone and choose your home Wi-Fi in the page that opens.
4. The device restarts and shows the address of its settings page. Open it and set your **location**. Until you do, it shows London Heathrow.

If something doesn't work, see [Troubleshooting](#troubleshooting).

## Settings page

Open `http://skyradar.local`, or the address on the Info screen, from any phone or PC on the same Wi-Fi. Changes take effect as soon as you save; only a new hostname needs a restart.

<p align="center"><img src="docs/images/settings.png" width="800" alt="Settings page: location with a map, data source and views"></p>

<img src="docs/images/settings-phone.png" width="260" align="right" alt="Settings page on a phone, with the radar corners open">

- **Location:** search for a place or enter coordinates, and choose the name shown on screen.
- **Data source:** provider, API key if yours needs one, refresh interval, and route lookups.
- **Views:** which screens to use, the start-up screen, radar range, overhead radius and ceiling, automatic switching to Overhead and how long to stay, how long Details stays once its flight has gone, and automatic cycling.
- **Filters and units:** altitude limits, hide aircraft on the ground; nm/km/mi, ft/m, kt/km/h/mph.
- **On screen:** switch almost every item on the radar, Overhead and Details on or off. Set the sweep speed, and choose the four radar corners, the weather source and °C or °F.
- **Display:** theme, brightness, colour strength, warmth, night dimming, rotate 180°, invert colours, LED, touch calibration.
- **Flyby chime:** volume, quiet hours and a test button.
- **System:** time zone, hostname, page password, firmware update, restart, Wi-Fi reset and reset to defaults.
- **Aircraft now:** a live table of the aircraft nearby.

<br clear="right">

<p align="center"><img src="docs/images/settings-screen.png" width="800" alt="Settings page: units, radar corners, weather and colour themes"></p>

**Good to know**
- **"Today" counts** start again at midnight and after a restart. They cover aircraft within the radar range, or the overhead radius if that is larger. The number seen can be about 1% low on a busy day.
- **Password:** the page has no password until you set one, so anyone on your Wi-Fi can change settings and upload firmware. The user name is `admin`. The page uses plain HTTP, so use it only on a network you trust and don't open it to the internet.
- **API keys and secrets** are never shown again once saved. The device doesn't check the security certificates of the servers it contacts, so use a key made just for it, not one you rely on elsewhere.
- **Your location** is sent to the flight data provider with each request, and to the weather service (rounded to about 1 km) if weather is on. The map and place search on the settings page use OpenStreetMap. To share a less exact spot, enter coordinates a little way off.
- **Time zone:** your browser works out the clock-change rule and the device stores it. If your region changes its rules, choose the zone again in an up-to-date browser and save.

## Data sources (all free)

| Provider | Key needed | Notes |
|---|---|---|
| **adsb.lol** (default) | no | Community feed. Includes type and registration. |
| **adsb.fi** | no | Similar to adsb.lol, adds type descriptions. |
| **OpenSky Network** | optional | Anonymous: one update every ~4 min. A free account (OAuth2 client ID and secret) allows one every 25 s. Has no aircraft type, so the type is looked up online. |
| **Custom** | optional | Your own receiver (readsb / tar1090 / dump1090 `aircraft.json`) or any readsb-compatible API. The URL template accepts `{lat}` `{lon}` `{radius}` `{radius_km}` `{key}`. An API key can also be sent as an HTTP header. |

**Weather** comes from [Open-Meteo](https://open-meteo.com/) (default, a forecast model for your exact spot) or from the nearest airport's latest report (METAR, via aviationweather.gov). Both are free without a key; Open-Meteo's free service is for non-commercial use. It is updated every 15 minutes.

Routes, airline names and aircraft models come from **adsbdb.com** (free, no key). They are looked up only for the selected, overhead and nearest flights, and are cached. An offline table of common airlines and types is used as a fallback. Routes come from schedules and can occasionally be wrong.

## Updating

Build the new version with `pio run -e cyd`, then upload `.pio/build/cyd/firmware.bin` under **System** on the settings page. No USB cable is needed.

New firmware runs on trial for about a minute. It is kept once the screen, Wi-Fi and settings page have all worked for 30 seconds. If it crashes, restarts, or isn't working within 5 minutes, the previous version starts again and the settings page says so.

Keep the device powered during that minute, because a power cut also counts as a failed start. The trial applies to Wi-Fi updates sent from version 1.2.0 or later, not to installing over USB.

## Troubleshooting

| Problem | What to do |
|---|---|
| `pio` isn't recognised | Use `python -m platformio run -e cyd -t upload`. |
| No COM port on Windows | Install the **CH340 driver** (Windows Update → Optional updates, or CH341SER from wch-ic.com). Also check that the cable carries data. |
| "Filename too long" while building on Windows | Use a short build folder: `set PLATFORMIO_WORKSPACE_DIR=C:\pio-skyradar`, or move the project closer to the drive root. |
| Colours look like a photo negative | Switch **Invert colours** on or off on the settings page. |
| Colours look a little pale | Raise **Colour strength** under Display → Screen & LED. 50 is the standard for your screen type. |
| Colours look bluish or yellowish | Raise or lower **Warmth** in the same place. |
| Colours look very faded, or red and blue are swapped | Open `/api/status` on the device. If `panel` says `ILI9341`, your display chip may not have been recognised: install with `-e cyd2usb` instead. |
| Taps land in the wrong place | Press **Calibrate touch on device** on the settings page and touch the two crosshairs. |
| The picture is upside down in its case | Switch on **Rotate screen 180°**. |
| `skyradar.local` doesn't open | Use the address on the Info screen. Some phones and networks don't support `.local` names. |
| A route looks wrong | Routes come from schedules, not from the aircraft, so some are out of date. |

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

JSON API: `GET /api/config`, `POST /api/config`, `GET /api/status`, `GET /api/aircraft`, `GET /api/screen` (a picture of the display), `POST /api/action?do=reboot|wifireset|calibrate|nextview|tap|refresh|testsound|factory`, `POST /update`.

## Contact

- Project: [github.com/agheysari/skyradar-cyd](https://github.com/agheysari/skyradar-cyd)
- Problems and ideas: [open an issue](https://github.com/agheysari/skyradar-cyd/issues)

## Licence

MIT, see [LICENSE](LICENSE). Flight data comes from the providers above, under their own terms. SkyRadar is a hobby project: positions can be late, wrong or missing, so don't use it for navigation or safety.
