# Smart dashboard

A standalone touch display for the desk, on an ESP32-P4 board with a wide 6.2" screen. It shows the time, weather, stocks, the planes overhead and a 3D printer. With a small program on your PC it also shows the PC's load and your Claude and ChatGPT limits.

![Home: the clock and weather, PC load, stocks, a running print and AI limits](docs/images/home.png)

The pictures here come from the PC simulator, with made-up data.

## Hardware

| | |
| --- | --- |
| Board | ESP32-P4 AIBox ("Esp32p4-Aibox" V1.0) |
| Processor | ESP32-P4 rev v3.2, two cores at 400 MHz, 32 MB PSRAM, 16 MB flash |
| Wi-Fi | ESP32-C5 on the same board |
| Screen | HL062CTIPS-M, 6.2" IPS touch screen, 1280 x 452 (about 15 x 5 cm), 60 Hz, 16.7 million colours |
| Storage | microSD card, optional, for a saved log |
| Power and flashing | USB-C |

Chips, pins and the screen's data: [docs/hardware.md](docs/hardware.md).

## Pages

| | |
| --- | --- |
| **System**<br>CPU, graphics card, memory, disks and network of your PC<br>![System page](docs/images/system.png) | **Weather**<br>Now, the next 24 hours and five days, air quality and UV<br>![Weather page](docs/images/weather.png) |
| **Stocks**<br>Your US and Toronto stocks, with extended hours<br>![Stocks page](docs/images/stocks.png) | **Flights**<br>The planes around you, with route, airline and type<br>![Flights page](docs/images/flights.png) |
| **Printer**<br>A Bambu Lab printer over Bambu Cloud, read only<br>![Printer page](docs/images/printer.png) | **AI usage**<br>Claude and ChatGPT limits, and whether they work<br>![AI usage page](docs/images/usage.png) |
| **Menu**<br>Brightness, a Focus timer, Screen off, Bedside<br>![Pull-down menu](docs/images/menu.png) | **Bedside clock**<br>At night, or whenever you want it<br>![Bedside clock](docs/images/bedside.png) |

Swipe left and right to change page, up from the bottom edge for [all pages](docs/images/all-pages.png), and down from the top for the menu. System and AI usage need the [PC agent](pc-agent/README.md); everything else works with the PC off.

## Get started

### Try it on a PC first

The simulator runs the same screens in a window, with live or made-up data. See [simulator/README.md](simulator/README.md).

### Install a ready-built version

Take the files from the [releases](https://github.com/maichongju/desk-monitor/releases) and follow [docs/building.md](docs/building.md#install-a-ready-built-version). No ESP-IDF needed.

### Build and flash the board

With [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) 6.1 and the board's "Serial" USB-C port connected:

```sh
cd firmware
idf.py build
idf.py -p <port> flash monitor
```

**The Wi-Fi chip needs its own firmware once**, and a new board may come without it. That, and help when something does not work, is in [docs/building.md](docs/building.md).

### First start

1. Drag down from the top, tap the gear and choose your network under **Wi-Fi**.
2. The place is found from your network address. To choose it yourself, use **Time and place**.
3. Hold a stock on the Stocks page to edit the list, or open `http://dashboard.local` on a computer in the same network.
4. For the System and AI usage pages, get the PC agent from the [releases](https://github.com/maichongju/desk-monitor/releases), or build it, and [pair it](pc-agent/README.md).
5. For a Bambu Lab printer, use **Printer**, Set up printer. It asks for an access token; the [simulator's README](simulator/README.md#a-real-printer) says where to find it.

## Privacy and security

- Made for one owner on a home network. **Do not open the device to the internet.**
- The web page has no login. Anyone on your network can change the stock list with it, and nothing else.
- The PC agent needs a code from the device's screen before it can change settings. It can never read the Wi-Fi password or the printer token.
- The web page, the printer setup and the PC link use plain HTTP and WebSocket, so someone listening on your network can read them, the pairing token and a printer token you paste included.
- The Wi-Fi password, the printer token and a hash of the pairing token are stored on the board without encryption.
- The device sends its rough position to the weather and flight services, and your network address reveals it to the location lookup (ipwho.is).

Never commit Wi-Fi passwords, tokens or keys. Files named `*.local.*` and `*.ini` are ignored by git.

## Data sources

| Data | Source | Terms |
| --- | --- | --- |
| Weather, air quality, city search | [Open-Meteo](https://open-meteo.com) | CC BY 4.0; the free service is for non-commercial use |
| Planes | [adsb.fi](https://adsb.fi) open data | personal, non-commercial use, with credit |
| Routes and airlines | [adsbdb](https://www.adsbdb.com) | free, no key |
| Stocks | Yahoo Finance's chart service | unofficial; it can change or stop without notice |
| Place | [ipwho.is](https://ipwho.is) | free, no key |
| Printer | Bambu Cloud, with your own account | unofficial; it can change without notice |

This project is not affiliated with any of them.

## Documentation

| Document | About |
| --- | --- |
| [docs/building.md](docs/building.md) | Building, flashing, the measuring build and the version number |
| [docs/hardware.md](docs/hardware.md) | The board and the screen |
| [simulator/README.md](simulator/README.md) | The PC simulator, its options, and the unit tests |
| [pc-agent/README.md](pc-agent/README.md) | The PC program: install, pair, start at login |
| [protocol/README.md](protocol/README.md) | What the PC program and the device say to each other |
| [docs/design.md](docs/design.md) | What the dashboard does, its data and its settings |
| [docs/v2-guide.md](docs/v2-guide.md) | How the screens look and behave. Read it before changing one |
| [docs/architecture.md](docs/architecture.md) | How the software is built, and what is in each folder |
| [docs/printer-design.md](docs/printer-design.md) | The printer link |
| [docs/versions.md](docs/versions.md) | Exact versions used |
| [docs/pc-screen-plan.md](docs/pc-screen-plan.md), [docs/finnhub-notes.md](docs/finnhub-notes.md) | An idea that is not built, and a stock source that is not used |

## License

[MIT](LICENSE). It covers this project's own code, not the parts below, which keep their own licenses, nor the data services above, which have their own terms.

### Third-party parts

| Part | License |
| --- | --- |
| [LVGL](https://lvgl.io) (downloaded by the build) | MIT |
| ESP-IDF and Espressif's components (downloaded by the build) | mostly Apache-2.0; see each component |
| Panel driver in `platform/esp/axs15260/`, unchanged from the board maker | Apache-2.0, [text](platform/esp/axs15260/LICENSE) |
| Archivo font | SIL Open Font License 1.1, [text](tools/fonts/OFL-Archivo.txt) |
| Moon icon, from [Lucide](https://lucide.dev) | ISC, notice in `tools/gen_assets.py` |
| Printer messages in `core/printer/hms_table.c` | texts by Bambu Lab, from its public list of codes; not covered by the MIT license |
