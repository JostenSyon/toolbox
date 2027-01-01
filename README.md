<p align="center"><img src="docs/img/icon.png" width="128" alt="Toolbox icon"></p>

# Toolbox

[Italiano](README.it.md)

Quick hardware tests, and a way to change the board or the screen of your console **without taking the SD card to a computer**. For the R36S running [ZyperOS](https://zyperos.com) or dArkOS / dArkOSen.

The window looks like the rest of ZyperOS: it follows your accent, light/dark theme, background tone and corner style.

<p align="center">
  <img src="docs/img/shelf-dark.png" width="48%" alt="Toolbox on the Ports shelf (dark)">
  <img src="docs/img/shelf-light.png" width="48%" alt="Toolbox on the Ports shelf (light)">
</p>

## What it does

| | |
|---|---|
| **LED** | Finds the light and tests red, blue or both. Control goes back to the system when you leave. The colour of your light (green or blue) is saved, so *LED Lights > Color* in ZyperOS shows it right. |
| **Audio test** | Soft beeps on the left, the right, both speakers, and a sweep. Low volume, easy on small speakers. |
| **Screen test** | Solid colours, gradient, colour bars, grid and a 1-pixel checkerboard. They can change by themselves, in order or at random (X), every 0.5, 1, 2, 5, 15 or 30 seconds (Up/Down). |
| **Buttons test** | D-pad, A/B/X/Y, shoulders, FN, Select/Start and both sticks with their values. Hold B to leave. |
| **Benchmark** | Quick, standard and extended tests of CPU, memory and graphics, a Game test, temperature graphs and a history of past results. |
| **Sensors** | Temperatures and speeds live, with a log you can leave running. |
| **Wi-Fi** | Chip, driver and network, network scan, roaming to the stronger known network and a watchdog that reconnects. |
| **Frequencies** | Current CPU, GPU and RAM speed (A explains each one) and the Turbo boost service. |
| **Overclock** | Higher speeds than stock, applied only with **Apply** after a warning. For consoles with an added heatsink only. What is available depends on the system and the console. |
| **Change panel / board** | Lists the screens and boards your boot settings can use (R36S V21 and V30/V22, R36XX, motor, RGB20S, R46H and the clones). Choices that do not match your console are greyed out. |
| **Bluetooth** | Installs a Bluetooth driver for the USB chip (Realtek RTL8723BU), connects a headset and sets its sound quality (SBC, AAC, LDAC when the headset supports it). Volume keys control the headset, also inside ports. |
| **Battery** | Charge, status, voltage, current and power, a voltage or charge graph (1 hour, 12 hours, 24 hours or since the last full charge; gaps where the console was off are dashed), and a switch that records the battery every minute even when the Toolbox is closed (the same log as Pulso 36; the CSV is never deleted). |
| **Autostart** | What starts with the console: the boot scripts, the Bluetooth start, `launch.sh`. It can repair them, and put back the last copy that worked (always with a safety copy first). |
| **Services** | What is running now, with a green or red dot: Bluetooth audio, Battery log, and the native ZyperOS services (Wi-Fi, watchdog, headphone switch, compressed memory). Hold A to restart ours. |
| **About** | Author, version, and the shelf icon style (cardboard, grey or accent). Hold X for a **Device report**: a text file in `toolbox/report/` with the model, kernel, screen, Wi-Fi and Bluetooth chip and more, with no passwords, Wi-Fi names, MAC/IP addresses or serial numbers, to send to whoever helps you with a console they do not know. Nothing is sent by itself. |

<p align="center">
  <img src="docs/img/battery.png" width="48%" alt="Battery">
  <img src="docs/img/battery-graph.png" width="48%" alt="Battery graph">
  <img src="docs/img/services.png" width="48%" alt="Services">
  <img src="docs/img/autostart.png" width="48%" alt="Autostart">
  <img src="docs/img/bluetooth.png" width="48%" alt="Bluetooth">
  <img src="docs/img/battery-log.png" width="48%" alt="Turning the battery log on">
</p>

<p align="center">
  <img src="docs/img/menu.png" width="48%" alt="Menu">
  <img src="docs/img/led.png" width="48%" alt="LED">
  <img src="docs/img/buttons.png" width="48%" alt="Buttons test (taken on the console)">
  <img src="docs/img/board.png" width="48%" alt="Change board">
</p>

More: [Test menu](docs/img/menu-test.png), [Hardware menu](docs/img/menu-hardware.png), [dark menu](docs/img/menu-dark.png), [screen test](docs/img/screen.png), [audio test](docs/img/audio.png), [about](docs/img/about.png).

## Changing the board or the screen

Toolbox edits only the `zy_*` lines of `r36s-boot.txt` on the boot partition.

- It asks for a simple confirmation for the choices that match your console.
- A greyed choice can stop the console from starting. To confirm it you must hold A for 3 seconds. Do it only if you are changing a part, or moving the card to another device.
- A copy of the original file is kept next to it: `r36s-boot.txt.toolbox-orig` (the first time) and `r36s-boot.txt.toolbox-prev` (before each change). To undo, put one of them back as `r36s-boot.txt`.
- The boot partition is opened for writing only for the change, checked afterwards, and put back to read-only.
- Restart the console to apply the change.

## Install

**From the R36S Store** (recommended): open the store on the console and install *Toolbox*.

**By hand:** download `toolbox-1.5.0.zip` from the [release](https://github.com/JostenSyon/toolbox/releases/tag/v1.5.0). On ZyperOS unzip it into `Roms/Ports` on the SD card (you get `Toolbox.sh` and a `toolbox` folder) and refresh the games list.

On dArkOS / dArkOSen unzip it into `/roms/tools` and open it from **Options > Tools**.

Made and tested on one R36S, with ZyperOS and dArkOSen; other devices and systems have not been tried.

### On dArkOS / dArkOSen

*Change panel*, *Change board* and *Autostart* are not available. Turbo boost, Wi-Fi roam and watch, the sensor and battery logs run as systemd services. Overclock can add the 928 MHz RAM step: it writes the board file on the boot partition and keeps a copy (*Restore original*).

## Overclock: read this first

Higher speeds need better cooling than the stock console has, and not every chip reaches them: the console can freeze or stop starting. You use it at your own risk. On ZyperOS the boot file copy is `r36s-boot.txt.pre-oc`; on dArkOS it is the `.dtb.bak` next to the board file, and `TOOLBOX-RESTORE.txt` on the boot partition says how to put it back.

Your choices (LED colours, icon style) are in `toolbox/toolbox.cfg`.

## Build

```bash
./build.sh
```

It builds the program inside Docker for the console (aarch64) and writes `dist/toolbox-<version>.zip`. Needs Docker and python3. The zip is always the same for the same sources.

To try the window on a computer (needs SDL2 and SDL2_ttf):

```bash
cc -O2 $(sdl2-config --cflags) -Isrc src/toolbox_ui.c -o /tmp/toolbox $(sdl2-config --libs) -lSDL2_ttf -lm
TOOLBOX_FONTS=$HOME/fonts TOOLBOX_PAGE=menu TOOLBOX_SHOT=/tmp/menu.bmp /tmp/toolbox
```

The fonts are the ones of ZyperOS, which are not in this repository: put `title.ttf` and `menu.ttf` (Lexend SemiBold and Regular) in the folder given by `TOOLBOX_FONTS`.

`TOOLBOX_PAGE` can be `menu`, `buttons`, `screen`, `ledcolor`, `board`, `dtb`, `audio` or `about`; `TOOLBOX_BOOT=<folder with r36s-boot.txt and overlays/>` and `TOOLBOX_SYSROOT=<fake /sys>` let you try the changes on copies. Use a copy of `r36s-boot.txt`, never the real card.

## Layout

- `src/` the program (SDL2, C): `toolbox_ui.c`, the embedded icons, `pad.h` (reads the buttons without PortMaster)
- `package/` what goes on the console: the launcher and its helpers (`zy_look.py` reads the ZyperOS theme)
- `docker/`, `compat/`, `build.sh`, `tools/make_zip.py` the build
- `docs/img/` screenshots

## Third-party code

The Bluetooth driver carries BlueZ, bluealsa (built with fdk-aac and LDAC) and a modified `portkeys` from [ZyperOS](https://github.com/tarikbc/ZyperOS) (GPL-3.0). The change to `portkeys` is `package/toolbox/bt/portkeys-zyperos-1.1.2.patch`, applied on ZyperOS 1.1.2; the other programs are the upstream projects, built for aarch64.

## Links

- Release: <https://github.com/JostenSyon/toolbox/releases/tag/v1.5.0>
- R36S Store: <https://github.com/JostenSyon/r36s-store>

## License

MIT, see [LICENSE](LICENSE).
