# Version 2 guide

How version 2 of the screen is built. The approved look is the Graphite mockup. Mockups are kept outside this repository, on purpose; ask the owner for the current one. This file gives the rules and exact values behind it.

**Which document wins.** For anything you see or touch, this guide and the mockup win over the older mockups, which describe version 1. What the dashboard does and where its data comes from is in [design.md](design.md); tasks, networking and code layers are in [architecture.md](architecture.md). When a rule here turns out to be wrong, change this file in the same commit as the code.

Rules marked **(proposed)** were not in the approved mockup. They fill a gap, and the owner can still overrule them.

## 1. The ten rules

1. **Home is a glance, a page is the detail.** Do not copy a page's content onto Home.
2. **Blocks sit on one grid** and always fill it. A block with nothing to say leaves, and its neighbours take the room. No holes.
3. **A block that needs attention lights up and takes its whole row.** Only its neighbour gives way.
4. **Orange means a warning, red means failed.** Never use either as decoration. One exception: a nozzle or bed that heats is red, with an arrow up, and the icon of a hot one is red.
5. **Nine text styles, three icon sizes.** No others. Nothing under 20 px: if it does not fit, show less.
6. **Draw rich looks once, then update small areas.** No blur, no see-through layers, no full-screen animation.
7. **Only real data.** Check the C struct before drawing a value. A missing value is `--`, never 0.
8. **Never a blank screen.** Every block has its loading, old, missing and offline look.
9. **Only the large weather picture moves by itself.**
10. **Mockup first.** A new or changed screen is drawn and approved before it is built. Mockup files are never added to this repository.

## 2. Grid

The screen is 1280 x 452. All numbers are pixels.

| Thing | Value |
| --- | --- |
| Margin left, right and bottom | 16 |
| Margin top | 16 on Home, 60 on every other page (under the title bar), 16 on every page while the title bar is off |
| Gap between blocks | 14 |
| Gap between tiles (small blocks of one kind) | 10 (12 for the printer's filament units) |
| Corner radius | block 26, tile 22, control 16, list row 14 |
| Block padding | 16 to 18 top and bottom, 20 to 24 left and right |
| Block edge | 1 px line, lighter along the top |

Every column on a page starts at the same top edge and ends at the same bottom edge (436). The owner calls a page unbalanced when neighbours differ in **height**; different widths are fine.

**Title bar** (every page except Home): back arrow and page name at the left, clock at the right, both 24 px, in the 44 px above the blocks. A short note may sit in the centre ("11 in range", "Updated 35 min ago"). Home has no title bar: its own clock is the clock.

**Top bar off** (Settings, Pages, "Top bar"; on by default). The six other pages have no title bar: their blocks start at y 16 and are 44 px higher. Settings, "Edit stocks", "Add stock", the warnings, the setup and "Choose your printer" keep theirs.

- While a page has something the bar would show as a warning (old data, no Wi-Fi with old data, a printer warning or notice), the bar comes back on that page and the page takes its usual layout. So that it does not flip, a warning must last 5 seconds to bring it, and it stays 15 seconds after the warning is over. A page out of sight keeps the bar while the warning lasts and drops it with it.
- The layout never changes during a slide or while a finger is on the screen.
- Without the bar there is no back arrow. Swiping, the all-pages screen and the menu remain; a page that is out of the swipe order is left through the all-pages screen.
- The menu is pulled down from the top 80 px, as on Home.
- The sizes of both are in `ui/layout.h` (`layout_grid()`) and in a small table at the top of each page's file; when the bar shows is in `core/top_bar.c`.

**Touch.** Anything you can tap is at least 48 px high, with 52 px for buttons and switches, 62 px for Settings names and 66 px for keyboard keys. The whole block or row is the target, not the icon in it.

### Pages

| Page | Blocks (x, y, width, height) |
| --- | --- |
| Home | now 16,16,486,420; top row y 16 height 236; bottom row y 266 height 170; both rows x 516 to 1264 |
| Weather | now 16,60,300,376; chart 330,60,690,236; five day tiles y 310, 130 x 126; three instruments x 1034, 230 x 116 |
| Stocks | detail 16,60,762,270; five period tiles y 344 height 92; stock tiles x 792 to 1264, two columns (one column for three stocks or fewer) |
| Edit stocks, Add stock | the whole width from y 60. Edit: one column for four rows or fewer, "Add stock" counted, otherwise two |
| System | CPU, GPU, memory 319 x 376; disks 1014,60,250,240; network 1014,314,250,122. With no GPU the other two are 485 wide |
| Printer | picture 16,60,300,376; progress 330,60,690,223; filament 330,297,690,139; temperatures x 1034, 230 wide. Ready with two AMS or more: "Ready" 16,60,290,376 and the units from x 320 in two columns |
| Warning, Set up printer | warning 16,60,908,376 with its QR code 938,60,326,376; setup the other way round. The list of warnings is rows of 88, eight apart |
| AI usage | two halves at y 60, 617 x 376 (x 16 and 647); with one service one block over the whole width |
| Flights | radar 16,60,374,376; plane 404,60,860,150; list 404,224,860,212 with 48 px rows |
| Settings | names 16,60,300,376; controls 330,60,934,376 |
| Pull-down menu | 16,12,1248,292. Top row: the time (80 px, x 23, baseline 86), the sun at x 246, the brightness slider 721 wide from x 300, the percent, Settings |
| All pages | four tiles in a row, 301 wide at x 16, 332, 647, 963; rows from y 16, 14 apart, 203 high, or 170 with more than eight |

Home's top row without stocks is CPU and GPU at 367 wide each, or the days at 748. With nothing for the bottom row and nothing to move down to it, the top row is 420 high.

## 3. Colour

All colours live in one header, `ui/style.h` (section 8). A page never writes a colour number.

| Name | Value | Use |
| --- | --- | --- |
| Background | `#0B0C10` | behind the blocks |
| Text | `#FFFFFF` | values and names |
| Quiet text | `#A9AFC0` | labels, units, second lines. `#D5DBEA` on the weather blocks, `#D9D3E2` on lit blocks |
| Up | `#7BE8A8` | price up, good air |
| Down | `#FF9C8C` | price down |
| Warning | `#FFC56B` | needs a look: too hot, paused, low, old data |
| Failed | `#FF7A6B` | failed, emergency, Forget, Remove; also a nozzle or bed that heats, with an arrow up, and the icon of a hot one |
| Cooling | `#8FD0FF` | a nozzle or bed that cools, with an arrow down |
| Main button | `#4F8DFF` | the one main action, a switch that is on, the text cursor |

| Block | Top to bottom | Edge | Top edge |
| --- | --- | --- | --- |
| Normal | `#20222C` to `#14151B` | `#2A2D38` | `#454A59` |
| Lit, good news | `#3D3159` to `#1C1829` | `#6D5A9C` | `#A48FD8` |
| Lit, warning | `#4D2C1D` to `#22160F` | `#A05C38` | `#E08A58` |
| Lit, focus time is up | `#2F5FB0` to `#1B2F5A` | `#5F8FE0` | `#9CC2FF` |
| Weather: snow, cloud, fog | `#46587C` to `#1D2434` | `#6F86B4` at 40% | `#6F86B4` |
| Weather: rain, storm | `#2F5478` to `#17222F` | `#5A8AB8` at 40% | `#5A8AB8` |
| Weather: sun | `#2F74C4` to `#1A2F55` | `#7DB4F0` at 40% | `#7DB4F0` |
| Weather: night | `#37356B` to `#191930` | `#6A68AD` at 40% | `#6A68AD` |
| Weather: unknown | `#2C2F3B` to `#171920` | `#6B7288` at 40% | `#6B7288` |

| Topic | Chart or ring, left to right |
| --- | --- |
| CPU | `#7CF0D8` to `#6FA8FF` |
| GPU | `#6FA8FF` to `#9D9BFF` |
| Memory | `#9D9BFF` to `#7CF0D8` |
| Print | `#B48CFF` to `#F08FD0` |
| Focus | `#8FC4FF` to `#4F8DFF` |
| AI usage | `#8FC4FF` to `#B48CFF` |
| Temperature, top to bottom | `#FFE9B8` to `#6FA8FF` |
| Rain bar, top to bottom | `#5E9BE8` to `#2C4F8C` |
| Any of them in warning | `#FFC56B` to `#FF7A4D` |

Controls: button `#343847`, chosen list row `#30333F`, switch track off `#3A3E4D`, choice bar `#0E0F14` with `#3F4455` for the chosen part, bar track `#343746`, loading shape `#2B2E3A`, menu tile `#31343F` on a `#22252F` panel.

Colour is never the only sign: a price also has + or -, a warning also has words.

## 4. Text

One typeface, Archivo, as bitmap fonts made by `tools/gen_assets.py`. The letters are ASCII, the degree sign and the bullet (for hidden passwords).

| Size and weight | Characters | Letter spacing | Use | File |
| --- | --- | --- | --- | --- |
| 20 medium | all | 0 | labels, units, chart axes | 7 KB |
| 24 medium | all | 0 | normal text, list rows, buttons, title bar | 10 KB |
| 30 semibold | all | 0 | block titles, medium values, menu and keyboard | 15 KB |
| 44 semibold | all | -2 | large values: feels-like, time left, route | 34 KB |
| 56 semibold | all | -3 | printer temperatures, ring percent, short messages | 54 KB |
| 80 semibold | all | -4 | the main value or word of a block | 111 KB |
| 104 semibold | digits and `- . : % °` | -5 | the biggest number of a page | 28 KB |
| 172 semibold | digits and colon | -9 | Home clock | 62 KB |
| 320 semibold | digits and colon | -18 | bedside clock | 212 KB |

About 533 KB, measured with the project's own generator at 4 bits per pixel. Storing the 320 px digits at 2 bits should halve them; look at the result first.

The number of the printer's setup window is the 104 px font with a spacing of 5 (`STYLE_CODE`).

- **Values lead, labels are quiet.** One main value to a block.
- A percent sign beside an 80 or 104 px number is 30 px.
- Text that can be long is cut with an ellipsis. It never scrolls and never shrinks.
- Try every block with its longest word and widest number: `100%`, `-29°`, `712450`, "Freezing drizzle", "Wednesday 30 September".
- **Words are plain and short**, in sentence case: "Snow until 22:00", "Filament ran out, load a new spool". Say what happened, then what to do.

## 5. Pictures and charts

**Icons** are single-colour masks at 24, 36 and 72 px from `tools/gen_assets.py`. Version 2 adds screen off, pause and stop. Use an icon in place of a word only when nobody has to guess. A plane on the radar turns to its heading.

**Weather pictures** are drawn by code, never stored. The large one (Home and Weather) is `ui/weather_picture.h`: a drawing 112 px wide in a picture of 128, so that sunbeams and falling snow have room. The still ones (80 and 48 px on Home, 32 px on Weather) are `weather_draw_still()` in `core/weather/weather_draw.h`. The large picture needs the pixels behind it, so the page must keep them (section 6). It ends on the same edge for every kind of weather: right on Home, left on Weather. In the still ones every cloud has the same size, whatever falls from it, because they stand side by side.

**Charts answer a question.** Each has a plain sentence or a value with it, and labelled times when time matters.

- Line: 4 px with a wide faint line under it (13 px at 22%) and a fill that fades out downwards. This glow is drawn, not blurred.
- Ring: 15 px wide with round ends, on a faint full circle.
- Small instruments (wind dial, sun arc, mini radar) are preferred to a line of text.
- Tapping a tile switches the chart beside it: days on Weather, periods on Stocks. The chosen period stays when the stock changes.
- No map behind the radar.

## 6. What the board can draw

The graphics hardware copies **solid pictures**, turns them by quarter turns and fills **square, single-colour areas**. Everything else (round corners, gradients, see-through, other turning, text) is drawn by the processor. Figures are from the board at 60 Hz, RGB888, with the dashboard's own pages (version 0.1.0, sample data).

| What | Time |
| --- | --- |
| Turning a whole screen into the panel's buffer | about 21 ms |
| Drawing a whole page again, from the call to the picture on screen | 70 to 85 ms (drawing about 30, turning about 37, waiting for the panel about 12) |
| Turning a 36 px icon | about 1.4 ms: cheap |
| One step of a page slide | about 18 ms, 30 steps a second |
| The moving weather picture: composing and copying | 3 to 5% of the time (rain 30 times a second, snow and sun 20) |
| The once-a-second refresh of the charts, System and Home | up to about 80 ms |

**Do**

- Draw a page's blocks once into a still picture, then put text and charts on top. Redraw it only when the layout, the weather colour or a lit row changes.
- Update only what changed: compare first, then redraw that one label or chart.
- Compose anything that moves into one small solid picture, as the weather picture does.
- Mix dimmed colours beforehand. Old data at 50% is a darker colour, not a see-through layer.
- Dim with the backlight (`hal_backlight_t`). The simulator has none and draws a see-through layer.
- Slide finished pictures when changing page (`hal_slide_t`, `ui/slide.c`), when the menu opens or closes (`ui/menu.c`), and when the all-pages screen opens, closes or scrolls (`ui/all_pages_screen.c`).

**Do not**

- Blur, shadows, glass, or opacity on a block or a page.
- Turning or scaling pictures while running, beyond small icons.
- Animating a gradient, a full block or the whole screen.
- Allocating memory on every refresh.

**Memory.** One full-screen picture is 1.7 MB, too much for one for every page. The pages share three (`ui/block.c`, `core/page_pool.c`): the page on screen and the two beside it. A page keeps its list of blocks and draws its picture from that when it is about to be shown, which takes 14 to 55 ms on the board; a page on screen never loses its own. Where a tap or a slide can be foreseen, the picture is drawn just before (`block_page_ready()`). Parts on a page that holds no picture still mix with the right colours: they are drawn from the blocks. With everything opened about 11 MB of PSRAM stays free; decoding the print picture takes about 3 MB of it for a moment. Flash is 16 MB.

**How often things change**

| What | How often |
| --- | --- |
| Clock | once a minute |
| PC values and charts | once a second, on the visible page only |
| Weather, stocks, printer, flights | when the record's version changes |
| Large weather picture | 20 or 30 times a second, stopped while hidden or the screen is off |

## 7. Behaviour

### What Home shows

The left block is always there: clock, date, temperature, **feels-like (always)**, one line ("Snow until 22:00" while something falls, otherwise the condition) and the picture.

| Situation | Top row | Bottom row |
| --- | --- | --- |
| Normal | CPU, GPU, four stocks | print, AI usage, closest plane: the first two that have something |
| Focus timer runs, printing | same | print, focus |
| Focus timer runs, not printing | same | focus, then AI usage or the closest plane |
| PC off | next four days, four stocks | the same rules; one block alone takes the row |
| Nothing going on | next four days, wide | four stock tiles |
| PC too hot | lit row: temperature, CPU, GPU | unchanged; with nothing going on the stocks |
| Print nearly done | unchanged | lit row: time left |
| Print paused **(proposed)** | unchanged | lit row until it goes on |
| Print failed **(proposed)** | unchanged | lit row until tapped |
| Focus time is up | unchanged | lit row until tapped |
| No stocks, nothing going on **(proposed)** | CPU, GPU | next four days. With the PC off the days take the whole height |
| No graphics card **(proposed)** | CPU, memory | the same rules |

- A PC that is off is left out, never shown as offline. Its AI usage is not: the last numbers stay.
- The bottom row holds two blocks, in this order: print, running Focus timer, AI usage, closest plane. What does not fit is left out. An alert still takes the whole row.
- **AI usage** has a row for Claude and one for ChatGPT: name, when the limit resets, percent and a bar. Only a service with numbers has a row; with none, or with "AI usage" off in Settings, there is no block. A row shows the 5-hour limit, and the weekly one while that is at 80% or more and higher, with the weekday as its reset. From 80% the row is orange. After 15 minutes without new numbers the block is dimmed, without the orange clock. Beside a long name a 12-hour time does not fit with "Resets", so both rows then show the time alone. A tap opens the page. While a service has a problem or is down, an 8 px dot (orange or red) stands after its name; it moves nothing else.
- When two things want the bottom row, the order is: focus time is up, print failed, print paused, print nearly done **(proposed)**. Nearly done means five minutes or less **(proposed)**.
- **The heat warning does not flicker.** It comes on at the limit and goes off only when the PC is 3 degrees below it.
- **A failed print can be tapped away**, like "Time is up". It lights up again only when another print fails. A restart forgets this.
- **The orange clock beside the date** tells that something shown is old ("Updated 35 min ago") or that the Wi-Fi is lost ("No Wi-Fi, 35 min"). A lost connection is told after 5 seconds; what is shown is dimmed only when it is old by its own limit. The date is shortened until at least 24 px are free between the two.
- At the very first start, before any data came, the place of the closest plane is kept with grey shapes.
- With the 12-hour clock a small AM or PM stands at the right end of the date line, unless the orange clock is there **(proposed)**.
- This choice is logic, so it belongs in `core/home_rows.c` with tests, not in the page. How the lines read is in `core/home_text.c`.

### The Weather page **(proposed where the mockup shows nothing)**

- The sentence over the chart says "likely" from a 50% chance, for the first such stretch. From 20% it says "Rain possible", below that "No rain expected".
- When no hour reaches 20% there are no bars. Otherwise an hour under 5% has none.
- "Today" shows the next 24 hours. Its tile has the worst weather and the highest chance of the hours that are left; the percentage is left out under 20%.
- The page opens on today. A chosen day stays until another is tapped.
- The title bar shows the city in place of the page's name.
- Without any data: grey shapes, "No Wi-Fi" when there is none, and "No weather yet" after 20 seconds without an answer.
- **Refresh**, a 24 px reload icon in the top right corner of the current-weather block, white on the sky colour (see "The refresh icon"). It reads the weather and the air quality. It is there with data, old data too, and in no other state.
- With the 12-hour clock the sun block leaves out AM and PM; the words "Sunrise" and "Sunset" say it.
- Which hours belong to a day and every sentence are in `core/weather/weather_view.c`.

### The System page **(proposed where the mockup shows nothing)**

- A CPU or GPU over the heat limit: its block is lit as a warning, its chart takes the warning colours and it reads "Too hot, 92°". The limit and the 3 degrees of slack are those of Home; each of the two is judged by itself. The other blocks keep their places.
- Old data says its age in the title bar, in seconds, because after 15 seconds the PC counts as gone.
- At the start the page waits 15 seconds with grey shapes before it says that the PC is not connected.
- With no drive sent, the disks block stays and reads `--`.
- How the values read and which form the disks take is in `core/system/sysview.c`.

### The Stocks page **(proposed where the mockup shows nothing)**

- **Refresh**, a 24 px reload icon in the top right corner of the stock's block; the market word stands 38 px to its left (see "The refresh icon"). It reads every stock in the list and the shown stock's chart.
- The market word is "Open", "Pre-market", "After hours", "Overnight" or "Closed". On a day that ends early it is "Open, closes 13:00" while the market is open, and the chart of the day ends with that day's hours. Weekends, holidays and short days: `core/stocks/market_days.c` and [design.md](design.md), "Market hours".
- The tiles are today, 5 days, 3 months, 6 months and 52 weeks. The first and the last show a range, the others a change. Today opens first; a chosen period stays when the stock changes.
- A period's change runs from its first close to the live price, so the tile, the line and its colour always agree.
- A stock without past prices says so in the chart: "No past prices yet", or "No prices for today yet" on today.
- A symbol too long to stand beside the small day line loses the line, not letters.
- "Add stock" takes the next free place and is gone at eight. A stock just added becomes the chosen one.
- Hold a stock to open "Edit stocks". Every change is saved at once. A removed stock keeps its row, with Undo, until the screen is left; it also keeps its place, so "Add stock" needs a free row there. Adding a removed stock brings its row back.
- "Add stock" returns to the screen it was opened from. The back arrow first closes the keyboard, then the screen.
- Its messages are quiet, except a lost connection and a failed search, which take the warning colour.
- Without any data: grey shapes, "No Wi-Fi" when there is none, and "No prices yet" after 20 seconds without an answer.
- What a period shows, the reference close and the range positions are in `core/stocks/stock_view.c`; moving, removing and Undo in `core/stocks/stock_edit.c`.

### The Flights page **(proposed where the mockup shows nothing)**

- Until a plane is tapped, the page follows the closest one. A tapped plane stays chosen while it is in range. When it leaves, the closest stands in; when it is back within a minute it is the chosen one again, after that it is forgotten.
- A tap on the radar takes the closest plane within 30 px and scrolls the list to its row. Where planes lie on top of each other, each tap takes the next.
- A plane past the outer ring stands on the ring. One that sent no direction is a dot. One with an emergency code is in the warning colour, and its row and block say the code.
- The list has all planes in range, up to 24, closest first. Four rows show, the rest by scrolling. A plane on the ground is not shown.
- A missing speed reads `--`, and the lines for climbing and direction are left out. Without a route the big line is the callsign, without a callsign the registration, without both "No callsign".
- In metric units the speed column starts further left, because "1204 km/h" is wider than any speed in knots.
- Old data says its age in the title bar in seconds, because planes are old after 30 of them.
- Without any data: grey shapes, "No Wi-Fi" when there is none, a block that asks for the location when none is set, and "No planes yet" after 20 seconds without an answer.
- All of this is in `core/flights/flights_view.c`, except the drawing.

### The Printer page **(proposed where the mockup shows nothing)**

- The filament block shows the unit that feeds the printer, and the last one that did when nothing is fed. A tap on it steps through the other units; after 15 seconds it is back. A printer without spools has no filament block, and the progress takes its room.
- Ready with two AMS or more, the page shows them all, up to four AMS, four AMS HT (together in one tile) and the back spool.
- A spool at 10% or less is "low". An amount nobody measured reads `--`. Speed, nozzle size and fan are no longer on the page.
- With no chamber sensor the two other temperatures share the column.
- The nozzle and the bed say when they are on their way: red with an arrow up while heating, blue with an arrow down while cooling, white at the target (within 3°) and when cold. The icon has the same colour, but stays red at the target: a coloured icon is too hot to touch. One that is off cools until 50° (nozzle) or 35° (bed). The chamber has no target and stays white, and so does old data.
- Paused says why and what to do. Failed says the layer and the code.
- One warning shows its name in the title bar, several show how many. Notices alone are quiet, and their list is called "Notices". The whole width of the name is the target, and the menu can be pulled down over it.
- A warning that is over while its detail is open stays readable, with "no longer reported" after its code. The list drops it, and closes when it is empty.
- The setup window says why it closed: "Time is up", "Wrong number" (three times) or "It is closed", with "Start again". Leaving the page closes it. After a sign-in the page says "Looking for it" for up to ten seconds.
- A report older than 90 seconds is "Offline", dimmed, with "Last heard 2 h ago" in the title bar.
- Without any data: grey shapes, "No Wi-Fi" when there is none, and "Printer is offline" after 20 seconds without a report.
- The picture of the print is decoded once, when it arrives, and kept at 264 x 264.
- What is shown, the names of the steps and all wording are in `core/printer/printer_view.c`; what counts as a warning is in `core/printer/hms.c`.

### The refresh icon

Only Weather, Stocks and AI usage have one. System, Flights and Printer have none, on purpose.

- The touch area is 96 x 72 in the block's corner. Without Wi-Fi the icon is dim.
- A tap reads that page's data only. Until new data or a failure, at most 30 seconds, the icon is dim and takes no touch. No words.
- At most once in 10 seconds a page: a sooner tap, or one while the source is being left alone after failures, only dims the icon for a moment.
- The piece is `ui/reload_icon.*`; the limits are in `core/reload.c`.

### The AI usage page

- Each service has its 5-hour limit, large, and its weekly limit, both with a bar and the time it resets. A limit of 80% or more is orange.
- A limit whose reset time has passed reads `--` and "Has reset" until a new number comes.
- "At this rate the week is used up on Friday" appears only when the average use since the week began (seven days before its reset) would reach 100% before the reset, and only after one day of the week. The weekly bar is orange with it.
- Numbers older than 15 minutes stay, with "Updated 2h 45m ago" in the title bar.
- **Status dot** (14 px), 18 px after the service's name: green when the parts used work, orange when one does not (maintenance too), red for a major outage. No words: the colour is enough. No dot while the status is not known, the PC is gone, or nothing was heard for 20 minutes.
- **Refresh**, top right of each block: how old the numbers are ("just now", "3 min ago") and a 24 px reload icon; the touch area is 96 x 72 in the block's corner. While the PC reads, the words are "Updating" and the icon is dim and takes no touch, until newer numbers or the PC's answer, at most 30 seconds. With no PC the icon is dim. The word "Codex" is in the two labels ("Codex 5-hour limit", "Codex weekly limit").
- With no numbers at all: "No usage yet" and what is needed.
- The numbers come from the PC app ([protocol](../protocol/README.md), "AI usage"); they are not kept over a restart. The rules and the wording are in `core/system/usage.c`.

### The Settings page **(proposed where the mockup shows nothing)**

The categories are a list that scrolls, at the left; the rows of the chosen one are at the right. It opens on Wi-Fi. A change made elsewhere (the menu, the PC agent) shows on the open page.

- **A row is never removed without asking.** Forget a network, remove the PC and remove the printer turn their row into a question with Cancel and the answer in red.
- **Wi-Fi** scans when its category is opened. A tap joins a saved or open network and asks for the password of another, or of a saved one that was refused. The typed password stays on the screen while the network answers, so a wrong one can be corrected; it is wiped when the screen closes and never logged. The keys do nothing while joining.
- **Pages:** first "Top bar", "Name and time above each page" (section 2). Then "Swipe left and right", "A page that is off still opens with a swipe up", and the pages: the arrows move a page, the switch takes it out of the swipe order; both act at once. Home is not in the list. A page that is off keeps its tile on the all-pages screen and opens from its block on Home; it cannot be swiped, so the back arrow or the all-pages screen leads away.
- **Units** say what Auto means now. A distance keeps its step when the flight units change. The heat limit reads in the temperature unit; the stored step is the same.
- **The two times** of the night and the bedside clock are saved as they turn; the title bar says how long they are, also across midnight. The same time twice is "Never off" or "Never on", as the clock does it. Minutes step by five; other minutes set from outside stay until the minute drum is turned.
- **Set time** changes nothing before "Set". A day past the end of a month becomes its last.
- **About** shows `--` where nothing knows the value. "SD card" has the card's size and free space, or "None".
- **Developer**, the last category, is the saved log ([architecture.md](architecture.md), section 2.7): "Save log", "Size limit" (1, 5, 20 or 100 MB), "Keep everything", "Detailed log" and "Saved", the size and the number of days with a red "Delete"; "Nothing yet" and no button while there is nothing.
  - "Keep everything" dims the size limit, which then takes no touch, and says "Old logs are not deleted".
  - "Delete" asks in the same row for five seconds, "Keep" or "Delete all?", then goes back by itself. The log goes on in a new file.
  - Without a card "Save log" is off with "No memory card", every control is dimmed and "Saved" shows `--`. The settings themselves stay. A card put in is found at the next restart.
  - A full or failing card is said under "Save log": "The card is full", "The card cannot be written".
- The pairing code is good for two minutes and three tries. Its window closes with the screen.
- The keyboard has small and capital letters and two pages of signs, which together hold every printable ASCII character. A city name starts each word with a capital.

### All pages

A tile for every page, so that no page is more than two touches away.

- A swipe up that starts in the bottom 40 px opens it, on Home and on every page, also over a list. It does not open over Settings, a sub-page such as "Add stock", the menu or a cover. A swipe that starts higher stays with what is under the finger, and a sideways one still changes page.
- The tiles hold an icon of 72 px and the name (30 px), no values: Home, every page in the order of Settings, Pages, also those switched off there, and Settings last. A change there shows at once. The tile of the page one came from is lighter (`#30333F`, edge `#4D5264`).
- Up to eight tiles fill the screen. With more they are lower, so the next row shows at the bottom edge, and the grid scrolls.
- A tap opens the page and the screen slides away; Settings takes the screen at once. A swipe down while the grid is at its top closes it and returns to where one was. It also closes when the menu, Settings, the bedside clock or "Screen off" takes over.
- It slides up like the menu (0.24 s) and down again (0.18 s).
- An amber dot (14 px, 22 px from the right and 20 from the top of the tile) says that a page needs a look. Only two pages have one: Printer while a print is paused or has failed (not one that was tapped away on Home, and not from a printer that is offline), and AI usage while a shown limit is at 80% or more (not one that has reset, and not the estimate) or a service shown there has a problem or is down (the same staleness as its dot; the title bar does not come back for it). The other pages have none, because their data is not fetched while they are not shown.
- Which tiles, where they lie and the two dots are in `core/all_pages.c`.

### Moving around **(proposed where the mockup shows no gesture)**

- Tap a block on Home to open its page. The back arrow returns to Home; without the top bar, the all-pages screen does.
- Swipe left and right to change page, as today. Pages has their order.
- Swipe up from the bottom edge for all pages (above).
- Swipe down from the top for the menu: the time, brightness, Settings, Focus, Screen off, Bedside. While Wi-Fi is lost the Settings button has the amber dot; Settings opens at Wi-Fi. It closes on a tap beside it, a swipe up, or after 8 seconds without a touch. It slides in from the top over the darkened page (0.24 s) and out again (0.18 s); on the board that is one finished picture moving, not a drawing for every step. Settings, Screen off and Bedside take the screen at once.
- A tap on a lit "Time is up" or "Print failed" only sends it away. A tap on the running Focus timer opens the menu, where its buttons are.
- After sunset every page is about 20% dimmer.
- The bedside clock comes during its hours after one minute without a touch, but not over Settings, an edit screen or a Focus timer. "Bedside" in the menu (moon, "Touch to wake") shows it at once, at any time of day, also with the automatic one off or the time unknown; it then stays until a touch. A touch goes back to Home. How it combines with sleep and the night hours is in [design.md](design.md), section 6.
- Nothing else returns or closes by itself.

### States

| State | Look |
| --- | --- |
| First start, nothing saved | grey shapes in the final layout, no words, no numbers. The clock and the names already known still show |
| Old data | content dimmed to half, with an orange clock icon and the age ("Updated 35 min ago"). The clock stays bright |
| One value missing | `--` for that value, or its line left out |
| No source | one full-width block: an 80 px sentence, a 24 px line saying what to do, and a button if there is an action |
| Nothing to show | say it plainly: "No planes nearby" |
| After sunset | the same screen, about 20% dimmer |
| Bedside hours | clock and date only, warm brown on black |

Data is old after 30 minutes for weather, 20 minutes for stocks, 90 seconds for the printer and 30 seconds for planes. These limits already live next to each record in `core/`.

## 8. Code

[architecture.md](architecture.md) sets the layers and the C23 style. The UI adds:

- **Shared parts before pages.** A part used twice is a file of its own.

  | File | Holds |
  | --- | --- |
  | `ui/style.h` | every colour, font and icon size of this guide |
  | `ui/layout.h` | the grid numbers of section 2, with and without the title bar |
  | `ui/block.*` | blocks and tiles, lit and normal, drawn into the still picture; `block_create()` is one that draws itself, for the menu |
  | `ui/chart.*`, `ui/ring.*` | line charts and rings |
  | `ui/controls.*` | button, switch, choice bar, slider, settings row |
  | `ui/state_view.*` | loading shapes, old-data note, full-width message |
  | `ui/weather_picture.*` | the moving weather picture, the still ones, and which block a weather lies on |
  | `ui/weather_page.c` | Weather: its left block, the day tiles, touches. The chart is in `ui/weather_chart.c`, the three instruments in `ui/weather_side.c` |
  | `ui/stocks_page.c` | Stocks: which of its screens shows, the period tiles, touches. The big block is in `ui/stocks_detail.c`, the stock tiles in `ui/stocks_list.c`, "Edit stocks" in `ui/stock_edit_screen.c`, "Add stock" in `ui/stock_add_screen.c`; they share `ui/stocks_blocks.h` |
  | `ui/flights_page.c` | Flights: the chosen plane's block, the states, touches. The radar is in `ui/flights_radar.c`, the list in `ui/flights_list.c`; they share `ui/flights_blocks.h` |
  | `ui/printer_page.c` | Printer: which of its screens shows, the states, touches. The picture and progress are in `ui/printer_picture.c` and `ui/printer_print.c`, the spools in `ui/printer_filament.c`, `ui/printer_temperatures.c`, the warnings in `ui/printer_warnings.c`, the setup in `ui/printer_setup_screen.c`, which Settings opens too; they share `ui/printer_blocks.*` |
  | `ui/usage_page.c` | AI usage: the two services, or one over the whole width, and the message without numbers |
  | `ui/settings_page.c` | Settings: the names, the pane, the smaller screen that has the page, the one timer. The categories are in `ui/settings_panes.c` (Display to Flights, and Developer), `ui/settings_pages.c` (Pages, About), `ui/settings_wifi.c`, `ui/settings_pc.c` and `ui/settings_printer.c`; the screens in `ui/settings_city_screen.c`, `ui/settings_wifi_screen.c`, `ui/settings_range_screen.c` and `ui/settings_time_screen.c`; they share `ui/settings_blocks.h` |
  | `ui/drum.*`, `ui/text_field.*`, `ui/code_steps.*` | numbers to turn; a field to type in; the numbered steps and the large code |
  | `ui/stock_line.*` | the small day line and the colour of a change, for Home and Stocks |
  | `ui/keyboard.*` | the keyboard. Which key types what is in `core/keys.c`; with `.symbols` it has capital letters only, for stock symbols |
  | `ui/all_pages_screen.*` | the all-pages screen: its tiles, the swipe up, sliding and scrolling. The rules are in `core/all_pages.c` |
  | `ui/reload_icon.*` | the refresh icon of Weather, Stocks and AI usage |
  | `ui/title_bar.*`, `ui/menu.*`, `ui/cover.*` | the title bar; the pull-down menu; the black screen and the bedside clock. `ui/shell.c` decides when each is there |
  | `ui/home_page.c` | Home: its left block, where the rows go, touches. Its blocks are in `ui/home_pc.c`, `ui/home_lists.c`, `ui/home_activity.c` and `ui/home_usage.c` |

- **A page only places parts and fills them.** Aim for 500 lines or fewer. No colour numbers, font names or grid numbers in a page.
- **Decisions live in `core/`** (what to show, which warning wins, how a number reads) with a test. `ui/` has no rules about data.
- **The UI never waits.** Only the `ui` task touches LVGL. It reads the store and draws.
- **Names say the job**, one name for file, functions, macros and test, with no project prefix.
- **Nothing outside this repository** is mentioned in it: no machine paths, no secrets.

## 9. Settings keys

The PC agent reads and writes settings by name, so a changed key also means `protocol/README.md` and the agent. A saved file that still has a key that no longer exists must load without trouble (`core/tests/test_settings.c` checks it).

## 10. Not drawn yet

These have no mockup yet. Draw and approve each before its page is built, so that no feature is lost by accident.

- Home: a failed or paused print; a print with no plane; stocks switched off or an empty list; no graphics card; AM and PM. All are built from the same parts and wait for approval

**Version 1 choices the new design leaves out:** Home's two and three column choices, the Simple layout, the weather background switch, the Weather page's block editor, the System page's views and slots, and the radar map. Their settings are gone.

## 11. Build order

1. **Foundation:** fonts and icons, `style.h`, `layout.h`, blocks, chart, ring, controls, and one simulator screen that shows every part.
2. **Data:** the new records and settings, with tests.
3. **Home, title bar, pull-down menu and bedside clock** (built).
4. **Weather**, **Stocks**, **System**, **Flights** and **Printer** (built).
5. **Settings**, keyboard and the smaller screens (built).
6. **Clean up:** the old theme, glyphs, images and settings deleted; design.md rewritten (done).

## 12. Done means

- [ ] It matches the mockup side by side at 1280 x 452, and reads well at real size.
- [ ] Every state in section 7 was seen in the simulator, using its presets.
- [ ] The longest text and the widest numbers fit.
- [ ] Only the fonts, icons, colours and grid of this guide are used.
- [ ] Only changed areas redraw; nothing moves while its page is hidden.
- [ ] New logic is in `core/` with a test. All tests pass, and so does `--swipe-test`.
- [ ] This guide, the mockup and the code still say the same thing.
- [ ] The commit says what was not tested on the real board.

## 13. Open questions

1. **Accented letters.** Names like "Montréal" need them. Adding European letters costs about 85 KB for sizes 20, 24 and 30.
2. **Print names in other scripts** (for example Chinese) show boxes, because the fonts are Latin only.
