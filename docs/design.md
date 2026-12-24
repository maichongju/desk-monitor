# Design

What the dashboard does, where its data comes from and what is planned. How it looks and behaves on the screen is in [v2-guide.md](v2-guide.md), and how the software is built is in [architecture.md](architecture.md). The pages, settings and data layers are built in the simulator; parts marked "not built" are plans.

## 1. What it is

A standalone touch dashboard that sits next to the owner's PC. It shows a clock, weather, a stock watchlist, the planes near home, a 3D printer and PC hardware stats on swipeable pages. It keeps working without the PC; only the PC stats need the PC.

Owner-only for now: one user, one device, near the PC. Setup can be simple. The web page has no login in v1 and edits only the stock watchlist; the PC agent gets wider access by pairing with a code shown on the device.

## 2. Principles

1. Modular: a widget shows named data and does not know where it comes from.
2. Always usable: no PC, no Wi-Fi or no SD card must never leave a blank screen. Show the state instead.
3. Honest data: a missing value shows `--` (never 0), old data is dimmed and marked stale, and offline is stated.
4. Readable at desk distance: big numbers, few words, no dense controls.
5. One source of truth for settings, kept on the device. Touch, web page and PC agent are three ways to edit it.

The panel is 6.2 inch diagonal at 1280x452, about 219 pixels per inch, so it is physically about 14.9 cm wide. A PC monitor is about 100 pixels per inch, so a picture viewed at 100 percent on a PC looks roughly twice as big as the device will. Text sizes and the 20 px floor are in [v2-guide.md](v2-guide.md), section 4.

### Two tiers: built-in and SD card

The device ships as a minimal built-in version that is complete on its own, and an optional extended version that lives on the SD card.

| | Built-in (flash) | Extended (SD card, optional) |
| --- | --- | --- |
| Purpose | Everything needed to run all pages and boot with no SD card | Extra content that makes the device richer, never required |
| Fonts | The nine text styles of [v2-guide.md](v2-guide.md), section 4, Latin only | Extra sizes, other languages (for example Chinese), other families |
| Weather pictures | Drawn by code, large moving and small still | Image glyph styles, alternative packs |
| Icons | UI icons at 24, 36 and 72 px | Extra or replacement icon sets |
| Themes and backgrounds | One default theme and one dark theme, drawn by code | More themes, custom backgrounds and images |
| Layouts and blocks | One fixed layout for every page | Extra block types (for example moon phase, humidity), shared layouts |
| Code | All of it | None. Code is never loaded from the SD card |

Rules:
- The built-in tier must be fully usable alone. A missing, unreadable or corrupt SD card falls back to built-in content and never leaves a blank screen.
- Each extended item is declared by a small manifest file. Anything not in a valid manifest is ignored, and every extended item names its built-in fallback.
- The flash budget is for the built-in tier only: fonts about 430 KB and icons about 230 KB (the `.bin` files in `ui/assets/`). The SD tier has no flash cost.

The structure of the extended tier is in the next section.

### SD card packs (extended tier)

Status: not built. Agreed in discussion, except the items under "Still open" below.

**Two kinds of folder.** Fonts are the only content several packs may share, so they live once in a shared `fonts/` folder at the root and are never copied into packs. Everything else (glyph styles, icons, themes, layouts, backgrounds, blocks) is inside the pack that owns it. A pack is one folder, installed, switched and removed as a unit, and may hold several kinds of item, but only its own assets. A pack that wants a font refers to it by font id.

```
/dashboard/                 root folder on the card (FAT32)
  fonts/                    shared, one folder per font
    <font-id>/              lowercase a-z 0-9 _ - only, max 32 characters
      font.json             name, version, format, min_firmware, files (size, crc32), fallback
      *.bin                 LVGL bitmap font files (one per size and weight)
  packs/
    <pack-id>/              same naming rules
      manifest.json         required, max 8 KB
      glyphs/               LVGL image .bin files (weather glyph styles, animation parts)
      icons/                LVGL image .bin or icon font .bin
      themes/               theme .json (colours, sizes), no code
      layouts/              layout .json (block lists and positions)
      backgrounds/          LVGL image .bin
  wifi.json                 first-time Wi-Fi setup (section 7), not part of a pack
```

**Manifest** (all paths are relative to the pack folder; `font.json` has the same header fields and a `files` list):

```json
{
  "format": 1,
  "min_firmware": "0.3.0",
  "id": "sunset",
  "name": "Sunset theme and glyph style B",
  "version": "1.2.0",
  "needs": ["font:noto-sc"],
  "items": [
    { "type": "glyphs", "slot": "weather", "style": "b", "file": "glyphs/b.bin", "size": 1310000, "crc32": "11c7aa05", "fallback": "builtin:glyphs-a" },
    { "type": "theme", "slot": "theme", "file": "themes/sunset.json", "size": 2100, "crc32": "5be0d412", "fallback": "builtin:theme-default" }
  ]
}
```

- `type` is one of `glyphs`, `icons`, `theme`, `layout`, `background`, `block`. Anything else is ignored. Fonts are not a pack item type.
- `needs` lists other items by id (for example `font:noto-sc`) that the pack uses instead of carrying a copy. If a needed item is not installed or fails validation, the pack is greyed with the reason "needs noto-sc" and the built-in content stays.
- `slot` says which built-in item this replaces or adds to; `fallback` names the built-in item used when the asset cannot be read.
- `format` is an integer, raised only for a breaking change. The firmware supports one or two formats; an unknown format is skipped with a reason. `min_firmware` is a plain version; a too-old firmware skips the pack. The pack's own `version` is only shown to the user.

**Validation (at boot and when a card is inserted): reject the whole pack.** The manifest must parse, `format` and `min_firmware` must be accepted, and every listed file must exist with the stated size and CRC. If anything fails the pack is skipped and the built-in content stays active. The reason (unsupported format, firmware too old, file missing, file corrupt, too large, needs another item, slot already taken) is shown on a Settings Assets screen (not drawn yet) in plain words.

**Runtime failure: degrade per asset, never blank.** Validation is all-or-nothing, but once a pack is active every asset reference goes through a lookup that always has an answer:
- Font cannot be read: the built-in font (compiled into the firmware) for that slot is used. Characters it does not have show as a dash.
- Image or glyph cannot be read: the built-in glyph for that item, or if there is none, a small flat "broken image" placeholder. The widget keeps its size, so the layout does not jump.
- Theme or layout cannot be read: the built-in theme or layout.
- Card missing at boot, unreadable, or removed while running: all of the above at once, so the screen is the built-in screen. Settings names the cause; reinserting the card (or a reboot) retries.

**Loading and memory.** RAM size is not confirmed (32 MB PSRAM assumed), so memory is a budget rather than "load everything once":
- Fonts (and themes, layouts, manifests) of the active pack are read into PSRAM at boot or when the card is inserted. They are small, and the text path then never touches the card.
- Images are loaded on demand when a page is shown and kept in a size-limited cache (starting value 8 MB, to be tuned on the device). Evicted images are re-read from the card; a failed read uses the placeholder above.
- Animated glyphs load only the frames of the glyph currently on screen.
- Images are pre-converted LVGL binary files, drawn without decoding. Fonts are LVGL bitmap font binaries. PNG, JPEG, TTF and SVG are not read on the device; a PC-side converter makes the files.
- Fonts that need to be bigger than the RAM budget allows are an argument for dropping that pack, not for streaming glyphs from the card per character.

**Limits (starting values, to be checked on the real device).** Manifest 8 KB. File 8 MB. Pack 24 MB total on the card and at most 64 files. What the active selection keeps in RAM at once (fonts, themes, layouts, manifests) is capped separately at 8 MB; images use the 8 MB cache above. One pack per slot (font, glyph style, theme, layout). Names use lowercase a-z 0-9 `_ - .` only, no `..`, no leading `/`, nothing outside its own pack or font folder; the firmware resolves every path against the pack folder and rejects the rest.

**Security.** Packs are data only: JSON and binary assets. No scripts, no native code, no plugin loading, and a manifest cannot name a URL or run anything. Themes and layouts are parsed with strict schemas and size limits; unknown keys are ignored.

**Install.** For v1 the device only reads the card. You copy the pack folder onto the card with a PC and insert it; the pack is loaded automatically at the next boot or when the card is inserted, with nothing to choose on the device. Pushing packs from the web page or PC agent (the device writing to the card, with temp-file then rename and a size cap) is a later feature and is not needed for v1.

**Automatic loading, conflicts and removing.** There is no pack picker on the device. Every valid pack on the card is loaded automatically, and each item replaces the built-in item for its slot. If two valid packs claim the same slot, the one whose id comes first alphabetically wins and the other is skipped ("slot already taken" on the Assets screen). To go back to the built-in content, remove the pack (delete its folder on the PC) or take the card out; nothing else is needed, and nothing is stored on the device about which pack was used. Later the web page or PC agent can install and remove packs.

**Ids and updates.** The folder name is the id and must match the id in the manifest. Copying a newer version over the old folder replaces it. If two folders claim the same id, the higher `version` wins and the other is shown greyed as a duplicate.

Still open:
- Whether a pack's theme replaces the built-in default theme or is offered as an extra choice next to default and dark. For now it replaces the default and dark stays built-in.
- Converter: the developer prepares the files and packs. The user only copies finished pack folders onto the card and never converts anything. The converter is a developer tool (PC side, never on the device) and its form is left to implementation.
- Real PSRAM and flash sizes, to be confirmed from the first boot log. What the board's own materials say, so far:
  - Flash: the vendor firmware is built for 16 MB, with a 6 MB app partition (it embeds the Wi-Fi chip's firmware) and an about 8 MB FAT data partition. A 4 MB chip could not hold that image, so 16 MB is very likely. The schematic's "32M" is probably 32 Mbit for another chip, not this one.
  - PSRAM: the module name points to 32 MB. The vendor config does not set a size and detects it at boot.
  - The vendor firmware runs its code from PSRAM and uses PSRAM for the display buffers, so not all 32 MB is free. A rough guess is 12 to 20 MB free for the dashboard: two or three full-screen buffers are about 3.5 to 5 MB at RGB888, the app image is up to about 6 MB, and Wi-Fi and LVGL take the rest. The 8 MB + 8 MB budgets above fit in that guess but leave little spare, so they stay starting values.
  - The SD card shares one controller with the Wi-Fi chip, so card reads and Wi-Fi traffic wait for each other. This is another reason to cache what is on screen and not stream from the card.

## 3. Modules

A module is a data provider plus one or more widgets.

| Module | Data names | Provider | Runs on | Refresh |
| --- | --- | --- | --- | --- |
| Clock and date | `time.now` | Network time (SNTP), local timezone setting | Device | 1 s display, sync at boot and daily |
| Weather | `weather.now`, `weather.forecast` | Open-Meteo (no API key, personal use) | Device | 15-30 min, cached |
| Stocks | `stocks.<symbol>` | Yahoo chart endpoint (see Stock providers) | Device, or PC agent pushes | 1 min while market open, slower when closed, cached |
| Flights | `flights` (the aircraft around home) | adsb.fi point query for positions (no key; at most one request a second, a visible credit; adsb.lol, used before, allows 500 requests a day only), adsbdb.com for each plane's route, airline and type (no key; the route is a guess from the callsign) | Device | positions every 8 s; one lookup per new plane and detail, kept in a 64-plane cache |
| System monitor | `sys.cpu`, `sys.gpu`, `sys.ram`, `sys.net` | PC agent | PC | 1 s |
| 3D printer | `printer` | Bambu Cloud (see [printer-design.md](printer-design.md)) | Device | pushed |
| Device status | `device.*` | Firmware | Device | on change |

Adding a module means new firmware (widget code and provider) plus registering it. Layout and which widgets are shown are settings and need no reflash. Code is never loaded from the SD card.

### Stock providers

The stocks module is split so the page never depends on one data source. The source is Yahoo's chart endpoint, behind one provider interface, so another source could be added without touching the page.

```
stocks page (UI)
      |  sees only normalized data and capability flags
stocks_core        watchlist, cache, scheduler, rate budget
      |  calls a provider through one interface
provider_yahoo
```

**Normalized data.** Core and UI never see a provider's raw reply. They see:
- Quote: price, previous close, change, percent change, day high and low, 52-week high and low, name, volume.
- Session: pre, regular, after or closed, and the time of the last price.
- Series: (time, price) points for the day, used for the trend line.
- Returns: 5 day, 3 month and year to date.

**Capabilities are defined in code.** Each provider declares what it can and cannot do, and the rest of the firmware reads that declaration instead of guessing. For example, Yahoo declares `EXTENDED_HOURS` for US stocks but not for Toronto listings, so the firmware knows there is no pre-market or after-hours price for a Toronto stock and never asks for one.

| Capability | Meaning |
| --- | --- |
| `QUOTE` | Price, change, day range, 52-week range, name |
| `EXTENDED_HOURS` | A price during pre-market (about 4:00 to 9:30 ET) and after-hours (about 16:00 to 20:00 ET) |
| `OVERNIGHT` | A price during the overnight session (about 20:00 to 4:00 ET), which is traded on alternative venues such as Blue Ocean and is a separate data feed |
| `INTRADAY_SERIES` | Price points for today, for the trend line |
| `RETURNS` | 5 day, 3 month and year to date returns |
| `SEARCH` | Symbol search, used by the web page and PC agent when adding a symbol |
| `MARKET_STATUS` | Open, closed, holiday reported by the source |

Capabilities are declared per market, not just per provider. Yahoo's `EXTENDED_HOURS` and `OVERNIGHT` apply to US stocks only; its Toronto listings have regular-session prices only, so the same provider can answer "yes" for one symbol and "no" for another. The session table in "Chart axis from provider sessions" is where this is stated.

Besides capabilities, each provider declares its limits and requirements: whether it needs an API key and where to get one, which markets it covers, its calls-per-minute budget, whether data is delayed, and a one-line caveat. These are constants in the provider's code.

| | Yahoo chart endpoint |
| --- | --- |
| Status | Unofficial, can change or block without notice, terms are grey |
| Key | None; needs a `User-Agent` header (without one it answers 429). The program's own name is accepted (checked 2026-12-23), so no browser name is sent |
| Markets | US, and TSX (`.TO`) also answers |
| `QUOTE` | Yes |
| `EXTENDED_HOURS` | US only: yes, 4:00 to 20:00 ET. Toronto: no |
| `OVERNIGHT` | Yes, price only (measured during the Blue Ocean session): the chart reply's `meta.fulldayPrice` was 207.63 and Yahoo's NVDA page showed "Overnight 207.63, +2.99 (+1.46%)" at the same moment, against a regular close of 204.64. The 5-minute series itself stops at 20:00, and Yahoo notes its own chart does not follow the overnight price. So the big price and percent can be live overnight, but the overnight line has to come from samples the device takes itself. Not yet verified: that `fulldayPrice` is also the live price during pre-market and after hours, and Yahoo's behaviour on Friday and Saturday nights |
| `INTRADAY_SERIES` | Yes, about 13 KB for a 5 minute day |
| `RETURNS` | Yes, computed from a 1 year daily call (about 28 KB), once a day |
| `SEARCH` | Yes |
| `MARKET_STATUS` | No field; derived from the session windows and the time of the last price |
| Rate budget | Not published; keep to a few calls per ticker per few minutes |

**How the UI uses this.** The page asks core for a field and core answers with a value or "not available from this build". Nothing in the UI mentions a provider by name except the web page and About.
- No `INTRADAY_SERIES`: the trend line is built from the device's own samples since the market opened (empty after a restart, then fills in).
- No `EXTENDED_HOURS`: pre-market and after-hours show as closed, with the last regular close.
- No `OVERNIGHT`: the overnight state is not shown; the stock shows the closed state with the last close. With `OVERNIGHT` but no overnight series, the line for those hours is drawn from the device's own samples.
- The currency code in the detail view comes from the quote reply (`currency`), with the `.TO` suffix as fallback.
- No `RETURNS`: the returns column is hidden.
- The 52-week range and day range are hidden if the source did not return them.
- The web page and PC agent show the provider's requirements and limits, such as "US and Toronto stocks only". When a symbol is added, the web page checks it against the provider and says so if it is not covered.
- About lists the credits and terms notes of the providers in the build.

**Failure.** If the provider fails or is rate limited, the page keeps the last good data and shows it stale, never a blank screen.

**The price on screen.**
- The live price comes first, always, whichever session it is: regular, pre-market, after hours or overnight. When the market is closed it is the last regular close. The change is measured against the reference close: yesterday's close in regular hours, pre-market and when closed, and today's close after hours and overnight.
- Where the numbers come from (checked on Yahoo's chart endpoint): the official close is `regularMarketPrice`, and the previous close is `previousClose`. The live extended price is the last point of the 5 minute series that falls inside the `post` or `pre` trading period, and its change is computed on the device against the close. For AAPL on Friday that was a close of 344.63 and a last after-hours price of 345.10, which is +0.47 (+0.14%). Yesterday's change comes from the daily closes of the 1 year call. Yahoo's simple quote endpoint has `preMarketPrice` and `postMarketPrice` fields but is blocked (401), so we derive them from the series.
- Time zone gotcha: use the `gmtoffset` inside each trading period, not the one at the top of Yahoo's `meta`. The top one is the current offset, so on the Sunday daylight saving ended it was an hour off for Friday's data.

**Number rules**, so nothing moves or overflows: prices show two decimals below 1000, one decimal from 1000 to 9999, none from 10000 (so a price never exceeds six characters, e.g. 712450 for BRK.A); percents show two decimals below 100, one from 100 to 999, none from 1000; return values show one decimal, none from 1000.

**Other exchanges.** The symbol suffix (`.TO`) marks a Toronto listing. Yahoo gives each listing its own symbol (`RY` on the NYSE, `RY.TO` in Toronto), so the stored full symbol identifies the listing. Prices are in the stock's own currency with no conversion; the code (USD or CAD) comes from the quote reply's currency field, with the suffix as fallback. The provider declares its markets, and search offers only symbols it covers. Toronto has no extended-hours prices in this app: Yahoo's metadata lists 8:00 to 9:30 and 16:00 to 17:00 windows for `RY.TO`, but its 5-minute series for the day and the last five days has only regular-session points (78 or 79 per day), so a Toronto stock shows only Open or Closed.

### Chart axis from provider sessions

Each provider declares, per market, a table of sessions. For every session it states the hours, whether it can give a **price**, and whether it can give a **series** (points to draw). The firmware builds the chart from this table, with no special cases for a market or a provider.

| Provider and market | Pre-market | Regular | After hours | Overnight |
| --- | --- | --- | --- | --- |
| Yahoo, US | price and series (4:00 to 9:30) | price and series (9:30 to 16:00) | price and series (16:00 to 20:00) | price only (about 20:00 to 4:00), not on the trend |
| Yahoo, Toronto | none | price and series (9:30 to 16:00) | none | none |

Rules:

- **Which sessions the trend draws is the provider's choice:** the session times (pre-market, regular, after hours, overnight) are the market's own and the same for every provider. Each provider then lists, per market, the sessions it draws on the trend (`yahoo_trend_sessions()`): Yahoo US draws pre-market, regular and after hours (4:00 to 20:00); Yahoo Toronto draws regular only. Overnight is not on the trend because Yahoo gives only a price for it, but the stock still shows its live overnight price and percent as the big number. If a source with overnight history turns up, adding the session to that provider's list extends the axis to 0:00 to 24:00 with no other change. There is no Settings entry and no device sampling for the overnight line.
- **Axis:** the day window spans the day rows that have a price and are switched on. Turning pre-market and after-hours off in Settings removes those sessions from the table before the axis is worked out, so the chart shrinks by itself.
- **Line source:** a session with a series is drawn from the provider's points. A session with only a price is drawn from samples the device takes (about one a minute while it is on, so it has gaps when the device was off). A session with neither is not on the chart.
- **Axis labels** come from the same table, so they follow it.
- **Future change:** a longer trading day (for example Nasdaq's planned near 24-hour plan) means a change to the table and nothing else.

**How the US sessions work (all times Eastern, which is also Toronto time).**
- Pre-market about 4:00 to 9:30, regular 9:30 to 16:00 (Mon to Fri), after hours about 16:00 to 20:00. Some brokers open pre-market later (7:00 is common), so the available hours depend on the broker, not only the market.
- Overnight is roughly 20:00 to 4:00 on Sunday to Thursday evenings. It is run by brokers through alternative venues (Blue Ocean ATS is the main one, also Bruce Markets and Moon ATS), not by NYSE or Nasdaq. Its price data is a separate feed that free quote APIs may not carry.
- This is changing. Nasdaq has filed for near 24-hour weekday trading with a target of Sunday 6 December 2026, if the SEC approves and the consolidated data feed is ready. NYSE has initial SEC approval for a 22-hour weekday schedule. Sources disagree on exact start times (20:00 or 21:00 for overnight), and the status of the SEC approval was not confirmed.
- So session windows must not be hard-coded in the UI. They are a small table in the firmware (start and end per session and weekday) that can be updated by firmware, and where the provider reports its own trading periods (Yahoo's chart does) those win. If the exchanges move to around 22 to 23 hours a day, the "closed" band on the axis shrinks and the page needs no redesign.
- Extended-hours prices are thinner, so they move more; the grey tag is there so nobody reads them as a regular-session price.

**Rate budget.** Yahoo publishes none, so requests run one at a time: one request per run, a day call on each refresh and a year call daily for returns. On a failure or HTTP 429 the provider backs off (30 s up to 15 min) and the page shows its stale state. A failure that may be about one symbol (server error, timeout, unusable reply) also makes that symbol wait a minute, so it cannot keep the others from being fetched.

**Where it runs.** On the device, so the page works with the PC off. If the real device turns out to be blocked by Yahoo, the PC agent can fetch and push (see open questions).

**Still to check.**
- Does Yahoo answer the ESP32's TLS connection? Only the real device can tell.

## 4. Pages and their data

The pages, their layouts and their states are in [v2-guide.md](v2-guide.md), sections 2 and 7. This section has what the guide does not say about the data.

### Weather

Open-Meteo fields used: current `temperature_2m`, `apparent_temperature`, `weather_code`, `is_day`, wind speed and direction; hourly `temperature_2m`, `weather_code`, `is_day`, `precipitation_probability`, `uv_index`; daily `weather_code`, high and low, `sunrise`, `sunset`; and `us_aqi` from `air-quality-api.open-meteo.com`. Everything else Open-Meteo offers (pressure, dew point, visibility, cloud layers, gusts, soil, radiation) is deliberately not shown.

**Air quality** is the US AQI (0 to 500). The data is modelled (CAMS, about 11 km grid, hourly), not a street sensor. It is fetched in the same job right after the forecast; if that request fails the forecast is still published, and the last reading is kept for up to 3 hours for the same place, then shows a dash. The page colours it green up to 50, amber up to 100 and coral from 101; the UV index is green up to 5, amber at 6 and 7 and coral from 8.

Open-Meteo free tier: 600 calls per minute, 10,000 per day; non-commercial, no uptime guarantee; data is CC BY 4.0, so Settings has an About line crediting Open-Meteo. Refreshing every 15-30 minutes uses roughly 50-100 calls a day.

Open-Meteo reports a WMO weather code plus an is-day flag. The firmware maps them to 11 kinds of weather:

| Weather | WMO codes |
| --- | --- |
| Clear day | 0, 1 (day) |
| Clear night | 0, 1 (night) |
| Partly cloudy day | 2 (day) |
| Partly cloudy night | 2 (night) |
| Overcast | 3 |
| Fog | 45, 48 |
| Drizzle | 51, 53, 55 |
| Rain, showers | 61, 63, 65, 80, 81, 82 |
| Thunderstorm | 95, 96, 99 |
| Snow | 71, 73, 75, 77, 85, 86 |
| Sleet, freezing rain | 56, 57, 66, 67 |

An unknown code shows no picture (a dash), never a wrong one.

### Flights

Aircraft around home (the weather place), airborne only. The radius is a step of 25, 50 or 100 nm, which reads 50, 100 or 200 km in metric units (the feed is asked for 27, 54 or 108 nm then). A plane squawking 7500, 7600 or 7700 is an emergency. Data sources and refresh are in the Modules table. Not checked on the real board yet: TLS to both hosts, and the 128 KB reply buffer against real memory.

## 5. States

Every block has its live, loading, old, offline and missing-value look: [v2-guide.md](v2-guide.md), section 7. A missing value is `--`, never 0.

## 6. Settings and who can change them

| Setting | Touch | Web page (no login) | PC agent (paired) |
| --- | --- | --- | --- |
| Wi-Fi network and password | on-screen keyboard | no | no (secrets are never reachable) |
| Brightness, sleep timer | yes | no | yes |
| Page order, hidden pages, what Home shows | yes | no | yes |
| Units (temperature, wind) | yes | no | yes |
| Location, time format (Auto or Manual) | yes | no | yes |
| Stock symbols | yes, on the Stocks page | yes (the only setting) | yes |

The PC agent can change every setting except secrets once paired (see "Connections"). The web page is deliberately limited to the watchlist because typing tickers on the touch keyboard is slow; the other settings are quick on the screen.

The Settings screen is described in [v2-guide.md](v2-guide.md), section 7. The rules behind some of its rows:

- **Wi-Fi.** One network and its password are saved (plain text, NVS), and a saved network is restored at start. A password has 8 to 63 characters.
- **Location, Auto (default).** As long as the device is online it finds its own place from the network address (ipwho.is: HTTPS, no key; it asks once a day and again on every Wi-Fi join, and reports a place only when it changed; the name is the city, else the region, else the country), with no PC or typing. So moving the monitor fixes itself. An IP lookup can be wrong (VPN, ISP address), and the fix is switching to Manual.
- **Location, Manual.** A live search with Open-Meteo's geocoding (no city list on the device) that asks for English names (`language=en`), because the fonts are Latin only; accents are folded to plain letters. The chosen place is saved as text plus coordinates, so it survives a restart and an offline start keeps it.
- **Time.** The clock takes the time from the network or is set by hand. A manual clock is not corrected, so it drifts. On the board a time set by hand survives a restart (the chip's clock keeps running) but not a power cut: there is no battery. Until the time is set, or comes from the network together with the place's time zone, the clock reads `--:--`. The network's time is asked for at start and daily.
- **Timezone.** It follows the location: the Open-Meteo reply names the IANA zone (`timezone=auto`), which is saved and turned into a daylight-saving rule with a table built from the tz database (`tools/gen_tz_table.py`), so the clock changes on the right day even when offline; there is no daylight-saving switch. A time set by hand is local time as it reads on the wall and is left as it is. Picking a zone by hand is not built. The clock must use the offset in effect on the date shown (the same gotcha as Yahoo's trading periods).
- **Units.** Auto is meant to follow the country of the location (Canada: °C, km/h; US: °F, mph). This is not built: Auto is metric today. Choosing by hand overrides Auto for that row only. When the choice changes, cached numbers are converted at once and the next fetch replaces them.
- **Sleep, turning off at night and the bedside clock.** "Off" is a black screen with the backlight off; nothing is drawn meanwhile, data keeps arriving, and the picture is brought up to date before the light returns. A touch that wakes the screen does nothing else.
  - **Sleep when not touched:** off after that long without a touch; a touch brings the same page back. Settings and edit screens sleep too and are there unchanged.
  - **Turn off every night:** off during those hours, also across midnight (the same time twice means never). A touch wakes it, and after one minute without a touch it goes off again. It comes on by itself at the end of the hours only if these hours turned it off.
  - **Screen off** (menu): only a touch brings it back.
  - **Bedside** (menu): the bedside clock at once, at any hour, also with the automatic one off or the time unknown. Only a touch ends it; neither the sleep time nor the end of the bedside hours does. The night hours still turn the screen off over it, and when that night ends the screen does what it would otherwise do. A Focus timer that is up is seen after the touch, as with Screen off.
  - **Bedside clock:** during its hours the clock stays on and the sleep time does not count; the night hours win where they overlap. A screen that had fallen asleep shows the clock when its hours begin. Over Settings or an edit screen the clock does not come, so the sleep time counts there.
  - A Focus timer that runs, is paused or is up, and a screen with a code and a countdown (pairing, printer setup), keep the screen on, also at night. A running print does not. When one of these ends, the sleep time starts anew, as it does when the screen comes on by itself or the bedside hours end.
  - While the time is not known, only the sleep time counts.
  - The rules are one function, `core/screen_power.c`, with a table of cases in `core/tests/test_screen_power.c`.
- **Focus timer.** The length is the setting `focus.mins` (5 to 120 minutes, default 25). A running timer is not stored, so a restart leaves it ready. No sound; a break length and a count of finished sessions were not wanted or not decided.
- **SD card assets (not built).** Meant as a status view of what is on the card, not a picker, with a Reload button.
- **About** gives only the credits that are required. No project licence, QR code or software licence list on the device; those live in the repository. Open: the vendor board support has no licence file, which must be settled before the repository is published.

There are no API keys (Open-Meteo and Yahoo need none). Small values are stored in NVS. Secrets (Wi-Fi password, printer token, pairing token) stay on the device and are never written into this repo.

## 7. Connections

- Device joins the existing Wi-Fi as a client. No hotspot.
- Web page served by the device over plain HTTP at a friendly name (for example `dashboard.local`), with no login in v1; it edits only the stock watchlist.
- PC agent talks to the device over Wi-Fi (WebSocket) and later also USB. One message format over both. Unpaired it sends telemetry only; pairing with a 6-digit code shown on the device gives it a token and access to every setting except secrets.
- First-time Wi-Fi setup: on-screen keyboard, or the PC agent over USB, or a `wifi.json` on the SD card.

## 8. Later

Calendar and reminders, media control, Windows volume, OTA updates, custom widget slots, more themes.

### Later: pages built from catalog widgets

Not built. The firmware has a fixed catalog of widget types and data providers (clock, weather blocks, system gauges, ticker, and so on). A layout file on the SD card could later define extra pages made only of catalog widgets, for example a second weather page with just the hours, placed on the same grid rules as the built-in pages.

Limits that stay in force:
- A pack can rearrange and restyle widgets that already exist. It cannot add a widget type, a data source (a new API or PC stat) or any behaviour; those need a firmware update. Code is never loaded from the SD card, and a manifest cannot name a URL.
- Scripting (an embedded interpreter so packs can carry logic) was considered and is not planned: it reopens the security question and fights the flat, predictable UI.
- The built-in firmware always has its built-in pages, so removing a pack or the card never leaves the device without pages.

Flash will fill over time as widgets are added, because code has no SD-card overflow the way fonts and images do. Two things to settle once the real flash size is known from the first boot log: OTA updates need two app slots, which makes each slot smaller than the whole app area, and the vendor's 8 MB assets partition can be dropped from our own partition table to make room.

## 9. Open questions

1. Weather: Open-Meteo is the source (no key); keep the weather module provider-agnostic so another source (for example Taiwan CWA) can be added later.
2. Stocks are fetched by the device. The PC agent fetching and pushing is the fallback only if Yahoo turns out to block the device.
3. PC agent form: tray icon only, or a window with settings?
