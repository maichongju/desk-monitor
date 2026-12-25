# Build and flash the board

## Install a ready-built version

Only for the board and screen of [hardware.md](hardware.md). You need Python, and the files of a [release](https://github.com/maichongju/desk-monitor/releases). Connect the board's "Serial" USB-C port, then:

```sh
pip install "esptool>=5.3"
```

| | Command |
| --- | --- |
| A new board. **Erases saved settings**, Wi-Fi and pairing included | `python -m esptool --chip esp32p4 -p <port> write-flash 0x0 smart-dashboard-<version>-full.bin` |
| A board that already runs it. Keeps the settings | `python -m esptool --chip esp32p4 -p <port> write-flash 0x10000 smart-dashboard-<version>-update.bin` |

`<port>` is the serial port, such as `COM5` on Windows. A new board may also need ESP-Hosted on its Wi-Fi chip, see below.

## To build it you need

- The board and screen of [hardware.md](hardware.md).
- [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) 6.1. Exact versions of everything: [versions.md](versions.md).
- **ESP-Hosted 2.12.9 on the ESP32-C5**, the board's Wi-Fi chip. This project does not install it, and a board may arrive with an empty C5. Without it everything runs except the Wi-Fi. The board maker's [firmware](https://gitee.com/Ergou-/esp32-p4xc5-aibox) carries the matching files and writes them to the C5.
- Optional: a FAT32 microSD card, for the saved log. The device never formats it.

## Build and flash

In a terminal with the ESP-IDF environment, with the board's "Serial" USB-C port connected:

```sh
cd firmware
idf.py build
idf.py -p <port> flash monitor
```

`<port>` is the serial port, such as `COM5` on Windows. The first build downloads LVGL and the Wi-Fi components into `firmware/managed_components/`; `firmware/dependencies.lock` pins them. Flashing again keeps the saved settings.

## If something is wrong

| What you see | Try |
| --- | --- |
| No serial port | Use the USB-C port marked "Serial", not "USB" |
| No Wi-Fi networks in Settings | The C5 has no ESP-Hosted, or another version than 2.12.9. The log says "the radio did not start" |
| `dashboard.local` does not open | Use the address shown in Settings, Wi-Fi |
| The clock reads `--:--` | It waits for the network's time and the place. Check the Wi-Fi, or set the time by hand in Settings, Time and place |

## Measuring build

Made-up touches, timings and pictures of the screen over the serial port. The commands are listed at the top of `firmware/main/bench.c`. In `firmware/`, with a build folder of its own:

```sh
idf.py -B build/bench -D SDKCONFIG=build/bench/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.bench" build
idf.py -B build/bench -p <port> flash
```

It shows made-up data over a made-up radio. For a measuring build on the real network add `;sdkconfig.live` to `SDKCONFIG_DEFAULTS` (in another build folder); the commands that write test data into the saved settings are then left out.

## Version

The version is one line, `MAJOR.MINOR.PATCH`, in the `VERSION` file. The simulator and the firmware both take it from there: change it and rebuild. The PC agent has the same number, as `version` in `pc-agent/main.go`; its tests fail when the two differ. It shows on Settings, About, in the log at start and in the PC link. A test build can add text with `-DDASH_VERSION_SUFFIX=-dev` at configure time, which gives `0.2.1-dev`.

The PC agent has a version of its own, in `pc-agent/main.go`. The name the device gives to web services (`SmartDashboard/0.1`) does not follow the version.
