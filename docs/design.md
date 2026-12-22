# Design (draft 1)

**Version 2:** the look, pages, fonts and Home and Settings choices below describe version 1. For version 2 follow [v2-guide.md](v2-guide.md).

Status: draft for review. The pages, settings and data layers are built in the simulator; nothing is verified on the real board yet.

## 1. What it is

A standalone touch dashboard that sits next to the owner's PC. It shows a clock, weather, a stock watchlist and PC hardware stats on swipeable pages. It keeps working without the PC (clock, weather, stocks); only the PC stats need the PC.

Owner-only for now: one user, one device, near the PC. Setup can be simple. The web page has no login in v1 and edits only the stock watchlist; the PC agent gets wider access by pairing with a code shown on the device.

## 2. Principles

1. Modular: a widget shows named data and does not know where it comes from.
2. Always usable: no PC, no Wi-Fi or no SD card must never leave a blank screen. Show the state instead.
3. Honest data: a missing value shows `--` (never 0), old data is dimmed and marked stale, and offline is stated.
4. Readable at desk distance: big numbers, few words, no dense controls.
5. One source of truth for settings, kept on the device. Touch, web page and PC agent are three ways to edit it.

### Legibility on the real panel

The panel is 6.2 inch diagonal at 1280x452, about 219 pixels per inch, so it is physically about 14.9 cm wide. A PC monitor is about 100 pixels per inch, so a mockup viewed at 100 percent on a PC looks roughly twice as big as the device will. The mockups have a "Real size" switch that shows each screen at its true physical width (assuming the browser is at 100 percent zoom).

Minimum text sizes (rule of thumb for roughly 60 cm viewing distance, to be checked on the real panel):

| Role | Minimum | Examples |
| --- | --- | --- |
| Display numbers | 112 px and up | clock, hero temperature, gauge numbers (digits only) |
| Medium values | 30 px | hourly temperatures, ticker prices |
| Text and values | 24 px | condition word, feels-like, city, day names, daily temperatures |
| Small text and labels | 20 px | times, percent, extras, sun times (the floor) |

Prefer an icon to a word wherever the icon is clear (high and low as arrows, rain chance as a drop, wind as the wind icon, sunrise and sunset as icons). Keep a word only where no icon is unambiguous, such as "UV". Feels-like is a thermometer icon with the value. Nothing below 20 px. If something does not fit at these sizes, show less of it rather than shrinking it. Every page follows this.


### Font budget

Fonts are bitmap files, one per size and weight, so each extra size or weight costs flash. Working assumptions, not yet confirmed from a boot log: 16 MB flash (the schematic note "32M" is ambiguous and could mean 4 MB), 32 MB PSRAM. The panel runs in RGB888, so one full frame buffer is about 1.7 MB.

**Constraint (flash):** built-in text fonts use only the sizes and weights in the table below; a new size or weight needs a deliberate decision and an updated table.

**Type scale in use** (code names are in `ui/theme.h`, the sizes come from `tools/gen_assets.py`, which writes the files). One typeface, Archivo, seven files in all, about 296 KB of `.bin`. 20 px (about 2.3 mm tall on the panel) is the floor.

| Code name | Size and weight | Characters | File size | Uses in `ui/*.c` | Used for |
| --- | --- | --- | --- | --- | --- |
| `FONT_CLOCK` | 206 px light | digits, minus, colon | 88.6 KB | 4 | Home clock |
| `FONT_CLOCK3` | 176 px light | digits, minus, colon | 64.3 KB | 1 | Home clock with Columns = 3 |
| `FONT_HERO` | 112 px light | digits, minus, dot, colon, A to Z, degree sign | 104.3 KB | 11 | hero numbers, System gauge numbers, Flights callsign, the Home slot's percent and Focus timer |
| `FONT_DRUM` | 56 px light | digits | 6.3 KB | 3 | selected row of a time picker drum |
| `FONT_VALUE` and `FONT_DATE` | 30 px regular (one file, `font_regular_30`) | all ASCII and degree sign | 15.0 KB | 15 and 10 | medium values (prices, percentages, hourly temperatures, callsigns), Home date line, AM or PM, empty-state titles |
| `FONT_TEXT` | 24 px regular | all ASCII and degree sign | 10.0 KB | 113 | body text, keyboard keys |
| `FONT_LABEL` | 20 px regular | all ASCII and degree sign | 7.0 KB | 94 | labels, the "?123" key |

Rules that go with the table:

- Seven distinct sizes: 206, 176, 112, 56, 30, 24 and 20 px. 176 is the Columns = 3 clock only. The steps are wide on purpose, so no two sizes look like a mistake. Do not add a size between 24 and 56.
- 24 and 20 px are about 85 percent of all text uses. If 20 px proves too small on the real panel, raise only the labels that matter to 24 px, not the whole scale.
- `FONT_VALUE` and `FONT_DATE` are the same font, because two weights at one size are hard to tell apart on a small panel. Both names stay so a page says what the text is for. A light 30 px would be a new font and a budget decision here first.
- The simulator's side panel uses LVGL's Montserrat 14, 20 and 24 px, and the web page uses `system-ui`. Neither is part of the device UI.

Icon sizes follow the same discipline: UI icons are drawn from icon fonts at 20 px and 24 px only. Anything beyond this (extra languages, extra sizes) is SD-card content with a built-in fallback. A full Chinese set is not small (about 3000 glyphs at 24 px, roughly 0.8 to 1 MB or more per size and weight, an estimate), so it would live on the SD card and is out of scope for v1.

The built-in fonts come to about 231 KB in flash; the 206 px clock (89 KB) and the 112 px hero (104 KB) are most of it. Images and glyph animations are counted separately and are the larger cost. The on-screen keyboards use 24 px keys and 20 px for "?123". Every page follows this scale.

### Two tiers: built-in and SD card

The device ships as a minimal built-in version that is complete on its own, and an optional extended version that lives on the SD card.

| | Built-in (flash) | Extended (SD card, optional) |
| --- | --- | --- |
| Purpose | Everything needed to run all four pages and boot with no SD card | Extra content that makes the device richer, never required |
| Fonts | The sizes above, Latin only | Extra sizes, other languages (for example Chinese), other families |
| Weather glyphs | The 11 glyphs in style A, large animated and small static | Other glyph styles, alternative packs |
| Icons | UI icon fonts at 20 px and 24 px | Extra or replacement icon sets |
| Themes and backgrounds | One default theme and one dark theme, drawn by code | More themes, custom backgrounds and images |
| Layouts and blocks | Default layout for every page, weather block set (hours, days, extras, sun times, moon times) | Extra block types (for example moon phase, humidity), shared layouts |
| Code | All of it | None. Code is never loaded from the SD card |

Rules:
- The built-in tier must be fully usable alone. A missing, unreadable or corrupt SD card falls back to built-in content and never leaves a blank screen.
- Each extended item is declared by a small manifest file. Anything not in a valid manifest is ignored, and every extended item names its built-in fallback.
- The saved weather layout is a short list of blocks and positions (a few hundred bytes). It is kept in the device's small settings storage so it works without an SD card; the SD card only adds extra or shared layouts.
- The flash budget is for the built-in tier only: fonts about 231 KB, weather glyph images roughly 1 to 1.5 MB, UI icons about 20 KB (all estimates). The SD tier has no flash cost.

The structure of the extended tier is in the next section.

### SD card packs (extended tier)

Status: agreed in discussion, except the items under "Still open" below.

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

**Validation (at boot and when a card is inserted): reject the whole pack.** The manifest must parse, `format` and `min_firmware` must be accepted, and every listed file must exist with the stated size and CRC. If anything fails the pack is skipped and the built-in content stays active. The reason (unsupported format, firmware too old, file missing, file corrupt, too large, needs another item, slot already taken) is shown on the Settings Assets screen in plain words.

**Runtime failure: degrade per asset, never blank.** Validation is all-or-nothing, but once a pack is active every asset reference goes through a lookup that always has an answer:
- Font cannot be read: the built-in font (compiled into the firmware) for that slot is used. Characters it does not have show as a dash.
- Image or glyph cannot be read: the built-in glyph for that item, or if there is none, a small flat "broken image" placeholder. The widget keeps its size, so the layout does not jump.
- Theme or layout cannot be read: the built-in theme or layout.
- Card missing at boot, unreadable, or removed while running: all of the above at once, so the screen is the built-in screen. The gear in the top bar gets a small coral dot, and Settings names the cause; reinserting the card (or a reboot) retries.

**Loading and memory.** RAM size is not confirmed (32 MB PSRAM assumed), so memory is a budget rather than "load everything once":
- Fonts (and themes, layouts, manifests) of the active pack are read into PSRAM at boot or when the card is inserted. They are small, and the text path then never touches the card.
- Images are loaded on demand when a page is shown and kept in a size-limited cache (starting value 8 MB, to be tuned on the device). Evicted images are re-read from the card; a failed read uses the placeholder above.
- Animated glyphs load only the frames of the glyph currently on screen.
- Images are pre-converted LVGL binary files, drawn without decoding. Fonts are LVGL bitmap font binaries. PNG, JPEG, TTF and SVG are not read on the device; a PC-side converter makes the files. The one exception is the Flights radar map, whose OpenStreetMap tiles arrive as PNG and are read once on the device by our own small reader (`core/flights/png_tile.c`, tested), which needs only a zlib inflate from the platform: zlib in the simulator, and on the board the ESP32-P4 ROM's `tinfl_decompress` (`esp_rom/include/miniz.h`; the ROM of the chip revision v3.x this board has lists it, to be confirmed on the board). LVGL's own PNG decoder is not used: in the simulator it gave wrong pixels for OpenStreetMap's palette tiles.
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
  - The vendor flash data partition (about 8 MB, FAT) could hold the built-in glyph images instead of the app image. This is an implementation choice and does not change the SD design.

## 3. Modules

A module is a data provider plus one or more widgets.

| Module | Data names | Provider | Runs on | Refresh |
| --- | --- | --- | --- | --- |
| Clock and date | `time.now` | Network time (SNTP), local timezone setting | Device | 1 s display, sync at boot and daily |
| Weather | `weather.now`, `weather.forecast` | Open-Meteo (no API key, personal use) | Device | 15-30 min, cached |
| Stocks | `stocks.<symbol>` | Yahoo chart endpoint (see Stock providers) | Device, or PC agent pushes | 1 min while market open, slower when closed, cached |
| Flights | `flights` (the aircraft around home) | adsb.lol point query for positions (no key), adsbdb.com for each plane's route, airline and type (no key; the route is a guess from the callsign); OpenStreetMap tiles for the radar map (no key) | Device | positions every 8 s; one lookup per new plane and detail, kept in a 64-plane cache; the map once, then weekly |
| System monitor | `sys.cpu`, `sys.gpu`, `sys.ram`, `sys.net` | PC agent | PC | 1 s |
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
| Key | None; needs a browser-style `User-Agent` header (without one it answers 429) |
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

**Sessions on the Stocks page.** Five market states, mocked in the stocks mockup (E1 to E5). The detail view shows the state as a plain word in the dim grey text colour at its top right, on the same line as the symbol: "Open", "Pre-market", "After hours", "Overnight" or "Closed". It has no dot and no colour, so green, red and amber keep a single meaning each (up, down, stale) and the state does not rely on colour. There is no footer on the Stocks page, and the status bar carries no market state (it holds only the clock and the usual icons).
- The live price comes first, always. The list rows and the big number in the detail view are the live price and the live percent change, whichever session it is: regular, pre-market, after hours or overnight. The session is named by the word at the top right of the detail view and, in the detail view, by grey text under the change ("pre-market", "after hours", "overnight", "closed"). The list rows carry no session tag. When the market is closed the live price is the last regular close.
  - Outside regular hours, a smaller line under the big number gives the official regular close: its price and percent change, with a grey "close" label ("prev close" in pre-market, using yesterday's close and yesterday's percent). The live change is measured against that close, which is also the dashed line on the trend. No second line during regular hours or when closed.
  - Where the numbers come from (checked on Yahoo's chart endpoint): the official close is `regularMarketPrice`, and the previous close is `previousClose`. The live extended price is the last point of the 5 minute series that falls inside the `post` or `pre` trading period, and its change is computed on the device against the close. For AAPL on Friday that was a close of 344.63 and a last after-hours price of 345.10, which is +0.47 (+0.14%). Yesterday's change comes from the daily closes of the 1 year call. Yahoo's simple quote endpoint has `preMarketPrice` and `postMarketPrice` fields but is blocked (401), so we derive them from the series.
  - Time zone gotcha: use the `gmtoffset` inside each trading period, not the one at the top of Yahoo's `meta`. The top one is the current offset, so on the Sunday daylight saving ended it was an hour off for Friday's data.
- Fixed positions in the detail view. Nothing moves between states or between stocks: the big price has a fixed-width slot (352 px at 112 px type, six characters), the currency code, percent, money change and grey session line sit at a fixed spot to its right with the session line always reserved, and the reference close block is fixed at the right edge. A price never needs more than six characters because of the number rules below (two decimals under 1000, one from 1000 to 9999, none from 10000).
- Other exchanges: Toronto stocks may be listed. The symbol suffix (`.TO`) is the only indicator in the list and the detail view; there is no extra exchange or currency label on the display. Yahoo gives each listing its own symbol (`RY` on the NYSE, `RY.TO` in Toronto), so the stored full symbol identifies the listing. Prices are in the stock's own currency with no conversion. The big price in the detail view carries a dim 20 px currency code (USD or CAD) at its top right, the same place the unit sits on the Weather hero; the list shows no currency. The code comes from the quote reply's currency field, with the `.TO` suffix as fallback (CAD, otherwise USD). The provider declares its markets, and search offers only symbols it covers. The symbol column in the list is 132 px so symbols such as SHOP.TO fit. Toronto has no extended-hours prices in this app: Yahoo's metadata lists 8:00 to 9:30 and 16:00 to 17:00 windows for `RY.TO`, but its 5-minute series for the day and the last five days has only regular-session points (78 or 79 per day), so extended hours is a US-only capability. A Toronto stock therefore shows only Open or Closed, the live price is the regular-session price, and outside 9:30 to 16:00 it shows the last close. Mocked in the stocks mockup (H1): the axis keeps the full day with only the regular session drawn, labelled 9:30 and 16:00. Big-number examples B1 to B3 cover a six-digit price, a four-digit price and a percent above 100.
- Editing the watchlist (mocked in the stocks mockup G1 to G4): no permanent button, because the page is full. The last list row is "Add stock" and disappears at the limit of 8. A long press on a row enters edit mode: each row shows move up, move down and remove (46 px targets), and the detail side becomes a panel with the count, a hint, Add stock and Done. Add stock opens a full-screen page like the Wi-Fi password page: empty search field and twelve popular tickers (already-added ones dimmed with a check); typing shows up to four provider-search matches in one row above the keyboard, and tapping one adds it. Without search, an exact ticker is checked with one quote call. The keyboard and field use the Wi-Fi page's key sizes (24 px keys, 20 px for "?123").
- Detail layout (in all five states of the stocks mockup): the detail view runs top to bottom: symbol, name and state word; big live price with percent, money change and the reference close at the right; full-width day trend; one bottom row with the Day and 52 week sliders sharing the remaining width and the 5D, 3M and YTD returns as a stacked list (label left, arrow and value right) at the right. List rows show the live price, the percent and the money change under it. Open, previous close and volume are not shown; there is no second "More" page; it could be added if market cap or P/E are wanted and a source provides them. List column is 460 px (wide enough for long numbers). Number rules, so nothing moves or overflows: prices show two decimals below 1000, one decimal from 1000 to 9999, none from 10000 (so the big price never exceeds six characters, e.g. 712450 for BRK.A; the big-price slot is 352 px); percents show two decimals below 100, one from 100 to 999, none from 1000; return values show one decimal, none from 1000. The returns arrows take the value's green or red. Type scale (same roles as the Weather page): 112 px big price; 30 px list prices and reference close; 24 px symbol, percent, slider values, returns values, clock; 20 px labels (company name, state word, session word, reference-close label, and in the list the money change; in the detail view the money change and the reference-close percent are 24 px values, axis times, Day, 52 wk, 5D, 3M, YTD).
- Reference close. The block at the right edge of the detail view is the close the change is measured from: "prev close" with yesterday's percent in regular hours, pre-market and when closed, and "close" with today's percent after hours and overnight.
- The trend axis is worked out from the provider's session table (next section): it spans the sessions that have a price and are switched on, so Toronto shows 9:30 to 16:00, a US stock on Yahoo shows 4:00 to 20:00, and 0:00 to 24:00 appears when overnight is on. Darker bands and ticks (9:30, 16:00, and 4:00 and 20:00 when present) come from the same table. A label is left out when it would sit too close to its neighbour.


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
- **Shading and ticks:** both come from the same table, so they follow it.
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

## 4. Pages (swipe left/right; 1280x452)

| Page | Contents |
| --- | --- |
| Home | **Replaced by version 2: see [v2-guide.md](v2-guide.md), section 7. What follows is version 1, and its files are gone.** Mock: the home mockup. Left: large clock (206 px, digits-only font), date, a PC line (CPU %, GPU temperature, network down/up) and the top 3 stocks (symbol, price, percent). Right: weather column with city, temperature, glyph, condition word, high/low and the next five hours. Relevant-only extras (no empty slot when absent): feels-like (thermometer and value) beside the temperature when it differs by 3° or more, one wind chip in the condition line at 25 km/h or more, and rain chance (drop and percent) under each hour at 20% or more. The background tint follows the weather: clear, cloudy, rain, snow, storm, night (six tints in the home mockup; only the tint changes, no extra elements). Stocks and hours end on the same bottom edge. No divider lines; groups are separated by spacing and shared edges. The PC line is shown only while the PC is linked; when it is not, it is dropped with no "offline" text and the stocks keep their place (the missing PC line already shows the state). Home has two column counts (Settings, Columns): 2 is the layout described here, and 3 is described at the end of this row. With 2 there are two layouts, Detail (everything above) and Simple (the former night layout: dimmed clock and date, glyph and temperature, the low and the next sun event, sunset by day and sunrise after dark; no PC line, stocks, hours or extras), both in the home mockup. How the user switches layout is not decided. The look is automatic and the same for both layouts: after dark (sunset to sunrise, from the weather data) the tint goes to a night version and text and glyphs dim by about 20%. A separate bedside screen (top bar hidden, warm dim amber clock and date only, no weather; any touch returns to the normal page) is set in Settings (Off, Auto with from and to times, Now) with Turn off screen as its own row; not yet mocked. A 12-hour clock version of both layouts is mocked (no leading zero, small AM or PM beside the big clock and in the top bar, hours as "3 PM", sun times with AM or PM); 12 or 24 hour is one Settings choice for every page. Settings has a Home category (first in the list; mocked in the settings mockup): Columns (a 2 or 3 chip; 2 is the Home above, 3 is the Home with a third column), Layout (Detail or Simple; applies only to 2 columns, greyed while 3 is chosen, and its choice is kept), Weather background (on follows the weather; off is one day and one night background), and Auto bedside screen (on or off) with Hours (a from and a to time, greyed while Auto is off, shown in the chosen 12 or 24 hour format). The time picker itself is not mocked. Display has Auto turn off (on or off, with its own from and to hours, mocked as 00:00 to 06:00): the screen is off between those times every day; it is separate from Sleep after (idle timer). How it combines with the bedside screen is not decided. No ambient-light sensor in v1 **Columns 3** (Columns = 3; mock: the home-three mockup; built in `ui/home_page.c` and `core/focus.c`, with `core/home.c` choosing what the slot shows): time, weather and a swipeable slot, on one grid with no dividers or boxes. Column 1 is the clock (176 px instead of 206, so it fits 440 px; it is its own font file, `font_light_176`) and the date. Column 2 is the weather as in Detail (city, temperature, glyph, condition, high and low, next five hours), without the feels-like, wind and air-quality extras, which do not fit 340 px. Column 3 is a slot that holds Print and Focus; swipe sideways inside it to switch (a swipe that starts in the slot belongs to the slot, anywhere else it changes the page), with two small dots at the top right showing which is open. Print is in the slot only while a print is preparing, running, paused or just finished and the printer link is fresh (otherwise, and for a failed print, it is dropped with no "offline" text). It shows the file name, a big percent (dimmed while paused), time left (or "Done" with a check when finished), layer count and nozzle and bed temperatures; a value the printer did not send is left out. Focus is always in the slot: a big timer, dimmed unless it is running. A tap on the timer starts, pauses and resumes it. Ready shows "Tap to start" under the timer and a quick-set row at the bottom, `15 25 45 60 min`, where a tap sets the length (the chosen one is bright; the length is the setting `focus.mins`, 5 to 120 minutes, default 25). Paused shows "Tap to resume" and no quick-set row; running shows only the timer. When the countdown reaches zero the timer goes back to ready at the chosen length, with no sound. The running state is not stored (a restart leaves it ready) and keeps counting while another page or the 2-column Home is showing. With one item the dots are hidden and a swipe does nothing. The slot shows by itself: a print shown and no Focus session under way (running or paused) shows Print; a Focus session under way shows Focus, with one line at the bottom for the print's percent and time left if a print is shown too; otherwise Focus ready to start. A swipe overrides this until a print is shown or dropped, or a Focus session starts or ends. The only new motion is the short slide on a swipe. Stocks and the PC line are not on this layout. Not decided for Focus: a break length, a sound or other sign when the timer ends, and a count of finished sessions (the mockup first showed "Session 2 of 4" and "3 done today" and the owner dropped both). This replaces the earlier decision of no Home card for the printer (see `printer-design.md`). |
| System | One page with two views, Columns (Gauges) and Trends, switched in edit mode by a View row at the top left (Settings gets the same choice later) (the system mockup). Columns has one look: CPU, GPU and memory each a ring or a number, the fourth column Disks (every drive with used %, bar and capacity) or Network (three versions: numbers only, two-line trend, download trend with upload and ping as numbers; default is the download trend), and a VRAM bar under the GPU; Trends has CPU and GPU trend blocks fixed on the left and two right slots that take the other Gauges blocks (memory, Disks, Network; not CPU or GPU). Looks have fixed slots; the only customising is what a slot shows (long press, tap a slot, pick from a list). VRAM is part of the GPU (shown beside its name), CPU power beside the CPU name. Disk space is one entry per drive; there is no disk-activity (read and write speed) entry. Values are optional and dropped when unreadable. Text 112/30/24/20. |
| Stocks | Watchlist of up to 8 tickers (US and Toronto) (the list scrolls past six rows) on the left (each row: symbol, live price, live percent); the selected one on the right: market state word top right, big live price with percent and money change, the reference close at the right edge, the day trend, and the day range line. Layout: see "Detail layout" above (the stocks mockup) |
| Weather | Current conditions plus next hours/days |
| Flights | Aircraft within 50 nm of home (the flights mockup). Left: a radar (north up, a map of the land under it, two rings at the full and the half radius, each a thin white line over a dark one and labelled 25 and 50 up and to the right, a home ring with a dot, each plane a small airliner icon turned to its heading, a dot when it sent none). A plane squawking 7500, 7600 or 7700 shows that code in red beside the airline name (in the list row and on the card) and its icon is red on the radar. Right: the planes by distance (callsign, route and airline, altitude, speed and distance; six rows, the rest by scrolling), or after a tap on a row or on the radar the selected plane's card (airline, type and registration, big callsign, route with city names, altitude with climb rate, speed, heading, distance and bearing) with a back arrow before the airline. A card stays open until the back arrow is pressed, with no timer; if the plane leaves range it stays, dimmed, with an amber note. The top bar chip says "N in range", amber "Updated N min ago" when stale. A radar tap picks the nearest plane within 30 px. Airborne planes only. Data sources and refresh are in the Modules table; the area is around the weather place. Not checked on the real board yet: TLS to both hosts, and the 128 KB reply buffer against real memory. Settings has a Flights category (after Stocks) with two limited rows: Units (`fl.units`: Aviation, ft, kt and nm, or Metric, m, km/h and km with climb rate in m/s) and Radius (`fl.radius`, a step of 25, 50 or 100 nm, which reads 50, 100 or 200 km in Metric; the feed is asked for 27, 54 or 108 nm then). The default is Aviation and 50 nm; changing the radius asks for the positions again at once, and the radar's inner ring label follows it. The map is one 380 x 380 RGB565 picture (289 KB) made on the device from the nine OpenStreetMap tiles around the home point (`core/flights/flights_map.c`): fetched one at a time with a short pause, an honest User-Agent and no Referer, only while the Flights page is on screen, stitched, cut to the radar's scale (zoom 8 for 50 nm), darkened to 42 percent and kept (a file in the simulator, flash on the board); it is made again for a new place or radius, or when it is a week old (the tile policy's floor for a cache that cannot read cache headers). Without a picture, or while another is being made, the radar is rings on the page's dark. The page draws the "(c) OpenStreetMap" credit (the fonts have no copyright sign) inside the circle with the map. A new tile source only needs a new `fmap_tile_url`. Text 112 light (callsign), 30, 24 and 20 regular; the 112 light font carries capital letters for it |
| Settings | Opened by the gear in the top bar. Brightness, sleep, Wi-Fi, page order, device info (address, SD, versions) |

A slim top bar (40 px) is on every page; the page layouts are designed below it. Left: page dots. Centre: the current time (24 px, in the chosen 12 or 24 hour format). Nothing on the right: brightness and the gear (Settings) are in a pull-down shade (the shade mockup). Swipe down from the top bar to open it; it holds a brightness slider and a round gear button, and the gear keeps the small coral dot when Wi-Fi or the SD card has a problem. The time is always shown, including on Home next to the large clock, so no page needs its own time. There are no Wi-Fi, PC link or SD icons, because they were not useful. An unlinked PC is shown by the PC line being absent, not by a dot. The shade is 196 px tall; the screen follows the slider live. Icon tap areas are at least 48 px square, larger than the 24 px glyphs. Inside Settings the bar shows a back arrow and the screen title on the left, the time in the middle, and nothing on the right (the shade is still available). Pages do not show their own "updated at" clock; a data age appears only when data is stale. Mockup: the home mockup, Top bar section.

### Weather data shown

Open-Meteo fields used. Everything else it offers (pressure, dew point, visibility, cloud layers, gusts, soil, radiation) is deliberately not shown.

| Where | Shown | Open-Meteo fields |
| --- | --- | --- |
| Home | Temperature, glyph and condition word, high and low | `temperature_2m`, `weather_code`, `is_day`, `temperature_2m_max`, `temperature_2m_min` |
| Weather page, always | Hero (fixed): temperature, feels-like, glyph with the condition word. Default blocks: today's high and low, one sun block (sunrise and sunset by day, only the next sunrise after dark). Right side: next 6 hours, next 4 days with a high/low range bar | `apparent_temperature`, `temperature_2m_max` and `_min`, `sunrise`, `sunset`, hourly `temperature_2m` and `weather_code`, daily `weather_code` and min/max |
| Weather page, optional blocks | Rain chance, wind, UV, air quality | `precipitation_probability`, `wind_speed_10m` and `wind_direction_10m`, `uv_index`; air quality is a second request to `air-quality-api.open-meteo.com` for `us_aqi` |

No relevance thresholds: rain chance, wind and UV are always shown, because hiding them left the page looking empty. A missing value shows a dash. UV is coloured green (0 to 5), amber (6 to 7), coral (8 and up).

**Air quality:** the US AQI (0 to 500), shown as an air icon and the number, always visible by default in row 3. Coloured green (0 to 50), amber (51 to 100), coral (101 and up). The data is modelled (CAMS, about 11 km grid, hourly), not a street sensor. It is fetched in the same job right after the forecast; if that request fails the forecast is still published, and the last reading is kept for up to 3 hours for the same place, then shows a dash.

Weather page states (mocked in the weather mockup, Weather section): loading shows placeholder shapes and no numbers; stale dims the content, stops the glyph animation, shows the age beside the city (amber clock icon and minutes) and puts a small coral dot on the gear in the pull-down shade, with no extra text line (Settings names the reason). Weather, stocks and flights light the dot only while their fetch jobs run, from 15 s after they are resumed: data that ages because its job is paused for the page on screen is not a fault; offline with nothing cached shows dashes, the reason and the retry time; one missing value becomes a dash and its range bar disappears while the rest stays live. A missing temperature shows a dash for the big number and for feels-like, and the glyph and condition word stay if they are known.

Units: Celsius or Fahrenheit (and km/h or mph for wind) are one setting that applies to every number. The layout does not change with the unit. **Number size:** the hero number is always 112 px, so there is no size switching. Measured widths with the unit and feels-like: 14 needs 195 px, -27 needs 228 px, 104 (Fahrenheit) needs 253 px, against 257 px free beside the glyph. A number of four characters (such as -104) is not expected and is not designed for.

Long city names stay on one line and are cut with an ellipsis (LVGL label long mode "dot"); they never scroll, because constant motion is distracting on a desk display. When the stale age is shown it keeps its place and the name gives way. The full name is shown in Settings and on the web page.

### Weather page layout

Mocked in the weather mockup: sections Hero, Layout grid, Layout grid blocks and Layout edit.

**Fixed top zone** (cannot be changed): the city row, then the hero. The big temperature is on the left (112 px); at its top right sit the unit and the feels-like (thermometer icon and value, no words). The glyph with the condition word under it is on the right. The condition word is 24 px and is cut with an ellipsis past 152 px, so every condition label must be 151 px or less at 24 px ("Thunderstorm" is 151, "Partly cloudy" 137); "Freezing drizzle" (167) would be cut, so freezing codes map to the label "Sleet". The right side of the page (6 hours, 4 days) is also fixed.

**Editable zone** (lower left, 409 x 174 px at full resolution, about 180 x 76 px on the real panel): a grid of 4 columns x 3 rows, cells 102 x 58 px. Every block is 1 row high and a fixed number of cells wide, chosen so its worst case fits at the real text sizes (block text 20 px):

| Block | Width | Worst case measured |
| --- | --- | --- |
| High and low | 2 cells | 157 px (two-digit negatives, with icons) |
| Sun times (sunrise, sunset) | 2 cells | 185 px |
| Moon times (moonrise, moonset) | 2 cells | about 185 px |
| Rain chance | 1 cell | 83 px (100%) |
| UV | 1 cell | 84 px (UV 11) |
| Wind | 2 cells | 165 px (120 km/h NNW) |
| Air quality | 1 cell | about 75 px (icon and 3 digits) |

Block text is 20 px with 20 px icons, and extras use a 4 px gap, so rain and UV fit one cell. Default arrangement: row 1 high and low then sun times; row 2 the extras (rain, UV, wind, in that order); row 3 air quality, the rest free. A null value shows a dash.

**Editing on the device** is a slot picker, with no resizing and no dragging. A long press on the editable zone enters edit mode (no icon on the main page; the top bar gear stays for Settings). The top zone dims and a Done button appears. Tapping a slot turns the right side into a picker that shows every block as a live preview with its name and its width as a row of four small cells. A block that does not fit the free space at that slot is greyed out and cannot be chosen; "Empty" clears the slot. If the picker gets more blocks than fit, it scrolls vertically with a swipe and a thin indicator on the right edge.

**Full editor** (drag, resize, preview with a mouse) belongs on the PC web page and is not part of the device work yet. The layout is stored as a short list of blocks with their cell position, and falls back to the default arrangement if the stored one is invalid.

Moon times (moonrise and moonset, from Open-Meteo daily data) are an optional block that is off in the default layout; `moonrise` or `moonset` can be null on some days, which shows a dash. Moon phase is not in v1.

Open-Meteo free tier: 600 calls per minute, 10,000 per day; non-commercial, no uptime guarantee; data is CC BY 4.0, so Settings needs an About line crediting Open-Meteo. Refreshing every 15-30 minutes uses roughly 50-100 calls a day.

### Weather glyphs

Open-Meteo reports a WMO weather code plus an is-day flag. The firmware maps them to 11 glyphs. Only the large glyph on a page animates; hourly and daily glyphs are static. Animations use a few moving parts (rotate, move, fade), not frames. Clouds never move; only the sun, stars, fog lines, drops, flakes and lightning do.

| Glyph | WMO codes | Animation |
| --- | --- | --- |
| Clear day | 0, 1 (day) | slow ray rotation, core breathes |
| Clear night | 0, 1 (night) | stars twinkle |
| Partly cloudy day | 2 (day) | sun rays turn, core breathes (cloud still) |
| Partly cloudy night | 2 (night) | star twinkle (cloud still) |
| Overcast | 3 | none, static |
| Fog | 45, 48 | fog lines drift |
| Drizzle | 51, 53, 55 | small drops fall |
| Rain, showers | 61, 63, 65, 80, 81, 82 | drops fall |
| Thunderstorm | 95, 96, 99 | lightning flashes |
| Snow | 71, 73, 75, 77, 85, 86 | flakes fall |
| Sleet, freezing rain | 56, 57, 66, 67 | mixed drops and flakes |

Glyph style: layered flat (two overlapping soft two-tone clouds, no outlines, no shadows). Glyphs are pre-rendered images with the moving parts as separate small images. UI icons (top bar, labels) are a single-colour icon font tinted per state. Mockup: the weather mockup. Small glyphs in the hourly and daily rows are static; only the large glyph on a page animates.

An unknown code shows no glyph (a dash), never a wrong one.

## 5. States every widget must handle

| State | Look |
| --- | --- |
| Live | Normal colours |
| Loading (first fetch) | Placeholder bars, no numbers |
| Stale | Dimmed, with "updated N min ago" |
| Offline / no source | Greyed, with a short reason (no Wi-Fi, PC not connected, API error) |
| Sensor unavailable | `--` for that value only |

## 6. Settings and who can change them

| Setting | Touch | Web page (no login) | PC agent (paired) |
| --- | --- | --- | --- |
| Wi-Fi network and password | on-screen keyboard | no | no (secrets are never reachable) |
| Brightness, sleep timer | yes | no | yes |
| Page order, shown widgets | yes | no | yes |
| Weather layout (blocks in the editable zone) | slot picker | no | full editor (later) |
| Units (temperature, wind) | yes | no | yes |
| Location, timezone, time format (Auto or Manual) | yes | no | yes |
| Stock symbols | yes, on the Stocks page | yes (the only setting) | yes |

The PC agent can change every setting except secrets once paired (see "Connections"). The web page is deliberately limited to the watchlist because typing tickers on the touch keyboard is slow; the other settings are quick on the screen.

### What goes into the Settings screen

Opened by the gear icon in the status bar. Mocked in the settings mockup (Wi-Fi, Display, Time & place, Units, Home, Stocks, Assets and About; Pages reuses the same row styles and is not drawn). Layout: a category list on the left (24 px icon and label, 62 px rows, 6 of 9 visible, scrolls with a swipe and a thin indicator) and the controls for the selected category on the right (64 px rows, 24 px labels, 20 px values, switches for two to four choices, a slider for brightness). Rows are at least 62 px tall (about 7 mm on the real panel) so a finger can hit them. In Settings the status bar shows a back arrow and the title. It holds, in this order:

1. **Wi-Fi:** pick from a scan list, not typed. Top right has Scan. If connected, the top row shows the current network (name, band, signal bars, IP address) with Disconnect and Forget (Forget in coral). Below, "Nearby" lists networks strongest first, each with band (2.4 or 5 GHz), a lock if secured, and signal bars; names are cut with an ellipsis. The last row, "Join other", is for hidden networks. Tapping a secured network opens a full-screen keyboard (password field with lock icon and show/hide eye, join key as a check at the bottom right, 62 px keys, top bar shows back arrow and network name); an open network joins at once. While connecting the keyboard fades; a failure keeps the typed text and shows the reason under the field in coral (wrong password, network not found, no address from the router). Mocked in the settings mockup (seven Wi-Fi screens in the Settings section).
   **Differences from the mock:** the network name sits on the line under the password field instead of in the top bar (the shell owns the bar); a password under 8 characters is refused on the spot ("A password has 8 to 63 characters."); the check key on the name field of "Join other" moves to the password, and an empty password there means an open network; a saved network rejoins on one tap without the keyboard; a join that was refused shows a coral line above Nearby. One network and its password are saved (plain text, NVS), and a saved network is restored at start. The page scans each time the category opens.
2. **Display:** brightness, sleep timer.
3. **Time & place (the settings mockup):** everything about where the device is and what its clock shows lives in this one category: Location and Timezone (two independent switches, each Auto or Manual) plus Time format (Auto, 24 h or 12 h, Auto following the country, bedside hours follow it). Location and Timezone are separate because the weather place and the clock zone can differ (weather for a hometown, local clock).
   - **Location, Auto (default):** as long as the device is online it finds its own place from the network address (ipwho.is: HTTPS, no key; it asks once a day and again on every Wi-Fi join, and reports a place only when it changed; the name is the city, else the region, else the country), with no PC or typing. It looks again whenever Wi-Fi joins a different network, so moving the monitor fixes itself. A grey line shows what it found ("Toronto, Canada. Found from the network address."). An IP lookup can be wrong (VPN, ISP address), and the fix is switching to Manual.
   - **Location, Manual:** a City row opens a search on the on-screen keyboard. Up to three matches show as chips with region and country, from Open-Meteo's geocoding search, which returns name, coordinates and timezone together. The search is live (no city list on the device), runs when the user taps the check key, and asks for English names (`language=en`) because the fonts are Latin only. The chosen place, like the one Auto finds, is saved as text plus coordinates so it survives a restart and an offline start keeps it. Switching to Manual keeps the last found place until another is picked. Manual shows a City row (name, chevron) that opens `ui/city_screen.c`: back arrow and field on top, up to three chips (name, then region and country; the first outlined), and a full-width keyboard of 62 px keys with shift, backspace, ?123 and a cyan check key that searches. A capital starts the text and each word. While the search runs the keyboard fades and ignores touches (the search runs in the background, so the screen keeps drawing); no match, no connection and a bad reply each show one line in place of the chips and keep the typed text. Tapping a chip saves the place, sets Location to Manual and returns to the page. Accents in names are folded to plain letters because the fonts are ASCII only. The top bar still shows Settings with its back arrow (leaves Settings); the screen has its own small back arrow beside the field.
   - **Timezone, Follow location (default):** uses the timezone Open-Meteo returns for the location (`timezone=auto`). **Manual:** a short list of common zones with today's offset, plus "More zones" for a search. The device stores the IANA name and its daylight-saving rule, so the clock changes on the right day even when offline. Daylight saving rules come with the zone, so there is no rule to set. There is no daylight-saving switch: the clock changes by itself on the right day, whether the time came from the network or was set by hand, and the grey line under Timezone shows the next change ("changes to UTC−4 on Mar 14"). A manually entered time is local time as it reads on the wall (daylight saving included); the device converts it with the zone's rules and keeps UTC internally. Someone who wants a clock that never changes picks a zone that has no daylight saving. The clock must use the offset in effect on the date shown (the same gotcha as Yahoo's trading periods).
   - **Clock, Network (default) or Manual:** Network takes the time from the internet (SNTP) at start and daily. Manual shows a Set time row that opens a screen with up and down buttons for year, month, day, hour and minute. A manual clock is not corrected, so it drifts, and it is lost at power-off unless a validated backup RTC exists (not yet confirmed for this board). With no network, no stored time and no RTC the clock shows "time not synced" until the time is set by hand or the device goes online. The panel has more rows than fit, so it scrolls with a swipe and a thin indicator.
   - **Offline or lookup failed:** the last known place and zone stay in use, an amber line says so, and the lookup retries when the device is back online. First boot with no result shows the loading state, not a guess.
4. **Units:** temperature (°C or °F) and wind (km/h or mph), two separate rows. Each row has **Auto** as its first choice (the default): Auto follows the country of the location (Canada: °C, km/h, 12 h; US: °F, mph, 12 h), so units stay in step with Location. A grey line under the rows says what is in effect. Choosing a value by hand overrides Auto for that row only. These are the only place to change units; there is no shortcut on the weather page. The device asks Open-Meteo for the chosen unit. When the choice changes, cached numbers are converted on the spot (°C to °F is a simple formula) so the page updates at once, and the next fetch replaces them; if the cached data is too old it shows the loading state. The relevance rules (wind at 25 km/h and above, and so on) are stored in km/h, so the unit does not change when a block appears. Time format is not here: it sits with the timezone under Time & place.
5. **Home:** Columns (2 or 3), Layout (Detail or Simple, for 2 columns), Weather background, Auto bedside screen with its hours; defined in the Home page row of section 4 (mocked in the settings mockup, Home).
6. **Stocks:** technical choices only; the watchlist is edited on the Stocks page. Rows: Pre-market and after-hours (on/off switch) and Refresh (1, 5 or 15 minutes, default 1). There is no key or status row; Yahoo needs no key.
7. **Pages:** order and which widgets are shown. The weather layout is edited on the weather page itself (long press), not here.
8. **Assets:** a status view of what is on the SD card, not a picker (add-ons apply automatically). The overview is a short menu of asset types (Fonts, Themes, Weather icons, Pages), each with a one-line summary and a chevron; a problem shows in the summary in amber. Tapping a type opens its details: one row per item with its display name, version and size, and its state, "In use" or "Not used" with a plain reason (file missing, firmware too old, and so on), greyed. A Reload button sits at the top right of every Assets screen: it re-reads the card, validates and applies it without a reboot; while it reads, the button is dimmed and says "Reading", and a failed reload keeps the built-in content. Free space on the card is a quiet line on the overview. With no card it says "No SD card, using built-in content", and Reload tries again. A missing card puts a small coral dot on the gear in the top bar (see "SD card packs").
9. **About:** read-only facts about the unit, mocked in the settings mockup: web page address (`dashboard.local`), IP address, firmware version and SD card state with free space, then only the credits that are required: the Open-Meteo line (CC BY 4.0) that its terms require. No project licence, QR code or software licence list on the device; those live in the repository (`LICENSE`, and a `THIRD_PARTY_NOTICES` file shipped with each release). A stock provider gets a line only if its terms require one (to be confirmed). Nothing to edit; API keys are set on the web page or PC agent. Open: the vendor board support has no licence file, which must be settled before the repository is published.

There are no API keys in v1 (Open-Meteo and Yahoo need none). The weather location is on the device (Time & place, above). The stock watchlist is edited on the Stocks page itself and the web page or PC agent can edit the same list. The Stocks entry in Settings holds only the technical parts, refresh interval and extended hours on or off.

Stored on the device (NVS for small values, SD card for themes and layouts). Secrets (Wi-Fi password, API keys, pairing token) stay on the device and are never written into this repo.

## 7. Connections

- Device joins the existing Wi-Fi as a client. No hotspot.
- Web page served by the device over plain HTTP at a friendly name (for example `dashboard.local`), with no login in v1; it edits only the stock watchlist.
- PC agent talks to the device over Wi-Fi (WebSocket) and later also USB. One message format over both. Unpaired it sends telemetry only; pairing with a 6-digit code shown on the device gives it a token and access to every setting except secrets.
- First-time Wi-Fi setup: on-screen keyboard, or the PC agent over USB, or a `wifi.json` on the SD card.

## 8. Version 1 scope

In: Home, System, Stocks, Weather pages; swipe navigation; top bar; settings screen; web page for the stock watchlist; PC agent that sends system stats and can edit settings; state handling above; default theme and a dark theme.

Later: calendar/reminders, media control, Windows volume, OTA updates, custom widget slots, more themes.

### Later: pages built from catalog widgets

Not part of v1. The firmware has a fixed catalog of widget types and data providers (clock, weather blocks, system gauges, ticker, and so on). A layout file on the SD card could later define extra pages made only of catalog widgets, for example a second weather page with just the hours, placed on the same grid rules as the weather page.

Limits that stay in force:
- A pack can rearrange and restyle widgets that already exist. It cannot add a widget type, a data source (a new API or PC stat) or any behaviour; those need a firmware update. Code is never loaded from the SD card, and a manifest cannot name a URL.
- Scripting (an embedded interpreter so packs can carry logic) was considered and is not planned: it reopens the security question and fights the flat, predictable UI.
- The built-in firmware always has at least the four built-in pages, so removing a pack or the card never leaves the device without pages.

Flash will fill over time as widgets are added, because code has no SD-card overflow the way fonts and images do. Two things to settle once the real flash size is known from the first boot log: OTA updates need two app slots, which makes each slot smaller than the whole app area, and the vendor's 8 MB assets partition can be dropped from our own partition table to make room.

## 9. Open questions

1. Weather: Open-Meteo is the source (no key); keep the weather module provider-agnostic so another source (for example Taiwan CWA) can be added later.
2. Stocks are fetched by the device. The PC agent fetching and pushing is the fallback only if Yahoo turns out to block the device.
3. PC agent form: tray icon only, or a window with settings?
