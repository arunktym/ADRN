# ADRN architecture

ADRN is a single Arduino (ESP-IDF 4.4) application for the ESP32-S3. One
FreeRTOS loop task runs the user interface; the touch controller, the LoRa
radio, the network monitor and the serial log each have their own task or
interrupt path and hand results to the loop through queues.

## Source tree

| Path | Contents |
|---|---|
| `src/common/board_pins.h` | every GPIO, I2C address and IO-expander bit of the board |
| `src/probe/` | hardware self-test firmware, independent of ADRN |
| `src/adrn/main.cpp` | boot sequence, main loop, serial commands, physical keys |
| `src/adrn/hal/` | drivers: `Display` (epdiy), `Touch` (GT911), `Power` (BQ25896 charger, BQ27220 gauge), `Rtc` (PCF8563 + time zone), `Radio` (SX1262 presets), `Gps`, `Frontlight`, `Buttons`, `Storage` (SD), `Sleep`, `Log` |
| `src/adrn/ui/` | `LvglPort` (LVGL to e-paper bridge, refresh policy), `Shell` (status bar, launcher, popups, toasts, the ADRN mark), `QuickPanel` (swipe-down sheet), `AdrnKeyboard` (keyboard with word suggestions), `Calibrate` (touch edge calibration), fonts |
| `src/adrn/apps/` | one file per launcher tile: Reader, Mesh, Monitor, Dashboard, Notes, Network, Share, Display, Files, Settings (`Apps.cpp`) |
| `src/adrn/net/` | `WifiManager` (networks, hotspot, NTP), `WebService` (HTTP file manager and API), `Https` (TLS client with a bundled root store), `Monitor` (ping and HTTP checks), `BleKeyboard` (Bluetooth keyboard host) |
| `src/adrn/mesh/` | `MeshCore` (companion node: identity, adverts, encrypted messages, routing), `MeshFacade` (what the app and web see) |
| `src/adrn/reader/` | `Zip` (EPUB container), `Book` (EPUB, TXT, MD, FB2, HTML to plain text in `/adrn/cache`), `Paginator` |
| `lib/` | vendored libraries with their own licences |
| `tools/` | `patch_desc.py` (stamps version and date into the image), `release.sh` |

## Display pipeline

LVGL renders into a 1 bit-per-pixel buffer in PSRAM. `LvglPort::flush` copies
changed pixels into epdiy's 4-bit framebuffer and tracks the bounding box of
the change. At the end of a frame the box is pushed to the panel with one of
three waveforms: fast (typing, menus), normal (most pages) or clean (full
GC16, used when a page changes or every 40 partial updates to remove
ghosting). While a card write is in progress the push is deferred
(`Display::hold`), because a panel refresh during an SD write corrupted blocks.

Portrait and landscape are the same code: the frame is the panel minus the
calibrated glass insets, rotated when landscape is set, and touch points are
remapped in the touch task.

## Persistence

Settings live in NVS namespace `adrn` (plus `books` for reading positions and
`meshcore` for the node identity). "Back up settings" writes them as a text
file to `/adrn/settings-backup.txt`; the same format is served by
`/api/settings`. Books, notes and pictures are plain files on the card.

## Networking

The web service is a single-client `WebServer` with digest authentication.
Uploads are staged in a 32 KB PSRAM buffer and written per block with one
retry. Share links are unauthenticated and expire. Outbound HTTPS (weather,
monitor checks, firmware update) goes through `Https`, which carries its own
root bundle and verifies the chain itself because the IDF 4.4 bundle check
rejects some modern cross-signed chains.

## Mesh

`MeshCore` implements the MeshCore companion protocol: an Ed25519 identity,
signed adverts, X25519 shared secrets per contact, AES-128 with HMAC for
direct messages, shared-key channels, flood and direct routing with path
returns and acknowledgements. The node never repeats other nodes' packets.
Presets in `Radio.h` cover the 915 MHz band used in Australia.

## Power

Idle deep sleep is optional (Settings, Battery and sleep). Wake sources are
BOOT, touch when enabled, and the RTC for the dashboard's timer mode. "Power
off" puts the charger in ship mode; the PWR key on the charger's QON pin
starts the board again. The frontlight level is kept across sleep.

## Serial test hooks

The serial commands listed in the README exist so the firmware can be driven
from a script: inject taps, dump the framebuffer as a PNG, open the quick
panel, simulate the keys. All testing of the user interface in this project
was done that way.
