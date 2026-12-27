# Developer guide

ADRN is maintained by Pentapod (pentapod.io) and released under the MIT licence.
The maker's name shown on the device comes from `src/adrn/brand.h`; the web
pages in `src/adrn/net/WebService.cpp` carry it as text.

## Toolchain

- PlatformIO with `espressif32@6.13.0` (Arduino core 2.0.17, ESP-IDF 4.4).
- The board definition is in `boards/`; the partition table is the Arduino
  `default_16MB.csv` (two OTA slots).
- Vendored libraries are under `lib/` and are built from source: epdiy v7,
  LVGL 8, RadioLib, SensorLib, XPowersLib, BQ27220, TinyGPSPlus, JPEGDEC,
  a small Ed25519/X25519 implementation, and NimBLE from the registry.

```
cp secrets.ini.example secrets.ini     # optional Wi-Fi defaults for your own builds
pio run -e adrn -t upload              # build and flash
pio device monitor                     # 115200 baud, exception decoder on
pio run -e probe -t upload             # hardware self-test instead of ADRN
```

`secrets.ini` is git-ignored and `tools/release.sh` moves it aside while
building, so published images never contain personal defaults.

## Project layout

See [architecture.md](architecture.md) for the module map and the display,
persistence, network, mesh and power designs.

## Conventions

- One app per file in `src/adrn/apps/`, registered in `registerBuiltinApps`.
  An app is a build function that fills `shell.content()`; navigation inside
  an app rebuilds the content with a page variable.
- UI helpers in `Apps.h`: `uiColumn`, `uiButton`, `uiToggle`, `uiText`,
  `promptText` (text entry with the keyboard), `Shell::popup`.
- Settings go through `Preferences` (NVS). Add new keys to the backup lists
  in `WebService.cpp` (`BACKUP_STR`, `BACKUP_U16`, `BACKUP_BOOL`) so they are
  exported and restored.
- Long card operations call `delay(1)` every few tens of kilobytes; the IDLE
  task must run or the task watchdog resets the board.
- Pressed-state styling is avoided on buttons: every state change is a panel
  refresh.
- Nothing refreshes the panel while a card write is in progress
  (`display.hold`).

## Serial commands

Type a letter on the monitor. They exist for scripted testing. Release
images (`tools/release.sh`, built with `ADRN_RELEASE`) keep only `S`, `W`,
`Z` and `R`.

| Command | Action |
|---|---|
| `S` | dump the framebuffer as hex between `FBDUMP w h rot` and `FBEND` |
| `T x y`, `D x y`, `U x y` | tap, press, release at screen coordinates |
| `B`, `H`, `K` | side key click, BOOT click, home key |
| `PIN`, `LK` | open the screen PIN settings; lock the screen now |
| `MC` | delete all stored mesh messages |
| `Q` | open or close the quick panel |
| `W` | start the web server |
| `N` | Wi-Fi auto-connect on |
| `L` | toggle landscape and restart |
| `Z` | print the time zone and local time |
| `A`, `P`, `M <hex>` | mesh: flood advert, hello on Public, inject a packet |
| `O` | show the sleep page (or the sleep picture) without sleeping (for a screenshot; `R` restarts) |
| `C` | memory card write and read check |
| `G1`, `G0`, `GR` | GPS on, off, two seconds of raw module output |
| `X1`, `X0` | LoRa radio (mesh) on, off |
| `LT`, `LT <volts>` | radio self-test: chip errors, noise floor, receive counters; with a value, restart the radio at that TCXO voltage first |
| `R` | restart |

A screenshot tool only needs to send `S`, parse the hex rows (4 bits per
pixel, two pixels per byte) and write a PNG; `rot` says whether the dump is
landscape. A tap script sends `T x y` lines. The log prints `[ui] refresh`
for every panel update with its size and duration, which is how UI tests
confirm that a page was drawn.

## Logging

`Log` writes to USB serial and keeps a ring buffer that the web UI shows at
Logs. Prefixes: `[ui]`, `[epd]`, `[touch]`, `[wifi]`, `[web]`, `[mc]` mesh,
`[book]`, `[reader]`, `[btn]`, `[light]`, `[rtc]`,
`[power]`, `[board]`.

## Firmware image

`tools/patch_desc.py` runs after the link and writes the project name and
the version from `VERSION` plus the build date into the ESP application
descriptor, then fixes the image checksum and SHA-256. The device shows the
result on the boot screen and in Settings, and the update check compares it
with `release.json`.

## Making a release

```
echo 1.1.0 > VERSION
tools/release.sh "What changed"
```

The script writes `releases/<version>/` with the application image, a merged
full-flash image, `SHA256SUMS` and `release.json`. Publish the folder on any
HTTPS host (a GitHub release works) and point the device's update URL at
`release.json`. The `file` field may be a bare file name next to the manifest
or a full URL.

## Flashing a blank board

```
esptool.py --chip esp32s3 write_flash 0x0 adrn-<version>-full.bin
```

If the board does not enter download mode by itself: hold BOOT, tap RST,
release BOOT, then run esptool.
