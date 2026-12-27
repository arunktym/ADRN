# ADRN by Pentapod

Free and open-source firmware from [Pentapod](https://pentapod.io) for the LilyGO T5 E-Paper S3 Pro: an e-book reader, MeshCore mesh
messenger, notes pad and file server on a 4.7" e-paper panel.

## Features

- **Reader**: EPUB and TXT books from the memory card, serif text, page turns by
  tap or button, remembers the position in every book, select several
  books to delete them.
- **Mesh**: MeshCore companion over the SX1262 radio (915 MHz presets for
  Australia), channels, direct contacts, floods and adverts.
- **Notes**: on-screen keyboard with word suggestions, notes saved as text files.
- **Files**: browse the whole card, open, rename, move, delete, create folders,
  unmount, format.
- **Display**: show pictures (JPEG, PNG, BMP) full screen.
- **Dashboard**: clock, battery, weather and status at a glance, with a
  low-power timer mode that wakes, redraws and sleeps.
- **Network**: Wi-Fi networks, a setup hotspot, Bluetooth keyboard pairing.
- **Share**: time-limited download links for files on the card.
- **Web UI**: file manager, text drop, screen capture, logs and
  settings in the browser, protected by digest authentication.
- **Settings**: backlight, idle switch-off, time zone, date and time, landscape
  or portrait, battery and sleep (idle deep sleep, wake on touch), settings
  backup and restore to the card, firmware update check.
- **Quick panel**: swipe down from the top for Wi-Fi, web, hotspot, screen
  clean, fast or quality refresh, light, rotation and sleep.

## Keys

| Key | Short press | Long press |
|---|---|---|
| BOOT | home (closes any popup or keyboard) | hold 2.5 s: deep sleep, BOOT or touch wakes |
| Side key (S3, on the IO expander) | back | hold 2.5 s: clean the screen |
| PWR | wired to the charger's QON pin, not to the CPU: starts the board after "Power off" | hold about 8 s: hardware reset of the battery path |
| RST | reset | |

"Power off" in Settings > Battery and sleep switches the battery path off
(charger ship mode). It only works on battery; on USB power the board stays on.

## Hardware

| Part | Chip | Bus |
|---|---|---|
| MCU | ESP32-S3R8, 16 MB flash, 8 MB PSRAM | |
| Display | ED047TC1 4.7" 960x540, 16 grey levels, TPS65185 power | parallel (epdiy v7) |
| Touch | GT911, 2 points | I2C 0x5D |
| LoRa | SX1262 | SPI |
| GPS | MIA-M10Q or L76K | UART 43/44 |
| Charger | BQ25896 | I2C 0x6B |
| Fuel gauge | BQ27220 | I2C 0x55 |
| RTC | PCF8563 | I2C 0x51 |
| IO expander | PCA9535 | I2C 0x20 |
| Storage | microSD | SPI |
| Frontlight | PT4103 boost, PWM on GPIO 11 | |

Pin map: `src/common/board_pins.h`.

## Build

PlatformIO, Arduino core 2.0.17 (espressif32 6.13.0).

```
cp secrets.ini.example secrets.ini   # optional Wi-Fi defaults, never committed
pio run -e adrn -t upload            # ADRN firmware
pio run -e probe -t upload           # hardware self-test
pio device monitor
```

The version in `VERSION` and the build date are stamped into the firmware
image by `tools/patch_desc.py`; the device shows them on the boot screen and
in Settings.

## First start

1. Insert a FAT32 card. Books go in `/books`, notes in `/notes`, pictures in
   `/pictures`; the Files app creates them on demand.
2. The first boot asks for a four-corner touch calibration.
3. Open Network, join a Wi-Fi network (or use the hotspot and the setup page).
4. The web UI address and its password are printed on the serial log at
   `[web] started` and shown in Network. User name `adrn`.

## Web API

All endpoints need digest authentication unless the page is a share link.

| Endpoint | Purpose |
|---|---|
| `/` | web UI |
| `/api/status`, `/api/log`, `/api/accesslog` | device state and logs |
| `/api/list`, `/api/upload`, `/api/download`, `/api/delete`, `/api/mkdir` | files |
| `/api/text` | drop text onto the device |
| `/api/screen.png` | screen capture |
| `/api/mesh`, `/api/mesh/send` | mesh messages |
| `/api/share`, `/api/shares`, `/api/unshare`, `/s/<token>` | share links |
| `/api/settings` | export or import all settings |
| `/api/ota` | upload a firmware image |
| `/api/password` | change the web password |

The web UI is plain HTTP on the local network. Use it on networks you trust,
or reach the device through a VPN; the ESP32 cannot serve a browser-trusted
TLS certificate without a domain.

## Serial commands

Type a letter on the serial monitor at 115200 baud (full list in the developer guide).

| Command | Action |
|---|---|
| `S` | dump the framebuffer (used by the screenshot tool) |
| `W` | start the web service |
| `N` | turn Wi-Fi auto-connect on |
| `Q` | open or close the quick panel |
| `L` | toggle landscape and restart |
| `Z` | print the time zone and local time |
| `A` | flood a mesh advert |
| `P` | send a hello on the public channel |
| `M <hex>` | inject a mesh packet |
| `T x y`, `D x y`, `U x y` | inject a tap, press or release |
| `R` | restart |

## Releases and updates

`tools/release.sh` builds the firmware and writes `releases/<version>/` with:

- `adrn-<version>.bin`: the application image, for the web UI's firmware
  upload and for the on-device update check;
- `adrn-<version>-full.bin`: bootloader, partition table and application
  merged, for a fresh chip at offset 0;
- `release.json`: version, file name, SHA-256, signature and notes.

Put `release.json` and the application image side by side on any HTTPS
host, enter the address of `release.json` under Settings, then "Check for
firmware update" downloads the image, verifies the SHA-256 and the
signature, and installs it. Plain http addresses are refused.

Images are signed with Ed25519. `tools/sign.py keygen` creates
`signing_key.pem` (git-ignored; keep it private and keep a copy) and writes
its public half to `src/adrn/update_key.h`, which is compiled into the
firmware. `tools/release.sh` signs the image when the key is present. A
device accepts only updates signed with the key its firmware was built
with; the web UI's firmware upload and esptool are not restricted.

To flash a blank board:

```
esptool.py --chip esp32s3 write_flash 0x0 releases/<version>/adrn-<version>-full.bin
```

## Documentation

- [User guide](docs/user-guide.md): every screen, key and setting
- [Web UI and HTTP API](docs/web-api.md)
- [Mesh](docs/mesh.md): how the MeshCore companion works
- [Architecture](docs/architecture.md): how the code is put together
- [Developer guide](docs/developer-guide.md): toolchain, conventions, serial test hooks, releases
- [Troubleshooting](docs/troubleshooting.md)

## Layout

- `src/common/` board definitions shared by all environments
- `src/probe/`  hardware self-test, prints a report on serial and on the panel
- `src/adrn/`   the firmware: `hal/` drivers, `ui/` shell and widgets, `apps/`,
  `net/` Wi-Fi and web, `mesh/` MeshCore, `reader/` book parsing
- `lib/`        vendored libraries (epdiy, LVGL, RadioLib, SensorLib, XPowersLib, BQ27220, TinyGPSPlus, JPEGDEC)
- `boards/`     PlatformIO board definition
- `tools/`      build helpers and the release script

## Licence

ADRN is free and open source, released by Pentapod (pentapod.io) under the
MIT licence: see [LICENSE](LICENSE). The libraries in `lib/` keep their own
licences, which are in their folders; epdiy is LGPL-3.0, TinyGPSPlus is
LGPL-2.1, JPEGDEC is Apache-2.0, and LVGL, RadioLib, SensorLib and XPowersLib
are MIT.
