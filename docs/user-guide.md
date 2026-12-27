# ADRN user guide

ADRN is free and open-source firmware by Pentapod (pentapod.io). It runs on the LilyGO T5 E-Paper S3 Pro. Everything is driven by the touch
screen; the two keys are shortcuts. This guide walks through each screen.

## First start

1. Insert a microSD card formatted as FAT32. ADRN creates `/books`, `/notes`,
   `/pictures` and `/adrn` on demand (Settings > Memory card > Recreate
   standard folders does it explicitly).
2. On the very first boot the screen asks you to tap four corners. This
   measures where the touch glass sits over the panel; redo it any time from
   Settings > Calibrate screen edges.
3. Open Network > Wi-Fi, scan and join a network. The clock sets itself from
   the internet; pick your zone under Settings > Time zone.
4. Turn on the web server (Network > Web server, or the quick panel). Its
   address and password are shown on that page. User name: `adrn`.

## The launcher and the status bar

The launcher shows ten tiles. The bar above it shows the current app, the
clock, the link state and the battery. Use Back or the BOOT key to leave an
app.

## Quick panel

Swipe down from the top of the screen. The panel offers:

| Tile | What it does |
|---|---|
| Wi-Fi | turns automatic connection on or off |
| Web | starts or stops the web server |
| Hotspot | opens a setup access point with its own password |
| Clean | redraws the whole screen to remove ghosting |
| Quality / Fast mode | refresh waveform: Quality is cleaner, Fast is quicker |
| Light | frontlight on or off, the slider below sets the level |
| Landscape / Portrait | rotates the screen; the board restarts |
| Sleep | deep sleep now |

The frontlight level and the orientation are remembered across restarts.
Swipe up, tap the X or tap outside the panel to close it.

## Keys

| Key | Short press | Long press (2.5 s) |
|---|---|---|
| Home (touch key under the screen) | home: back to the launcher, closing any popup or keyboard | |
| BOOT | power menu: Sleep, Power off, Lock screen (when a PIN is set), Restart; a second press closes it | deep sleep at once |
| Side key | opens Mesh | clean the screen |
| PWR | starts the board after Power off | hardware reset of the battery path after about 8 s |
| RST | reset | |

Only BOOT wakes the board from sleep; a touch never does. The PWR key is
wired to the charger, not to the processor, so the firmware cannot see it
being pressed: it can start the board after Power off, and nothing else.
While a full-screen picture, card or sign is showing, the first key press
closes it.

## Reader

Books live in `/books`. EPUB, TXT, Markdown, FB2 and HTML are supported.
Copy files to the card or upload them from the web UI.

- The library lists every book with its size and how far you have read.
- Tap a book to open it. The first opening of a large EPUB converts it to
  text in `/adrn/cache`; a 7 MB book takes about ten seconds, later openings
  are instant.
- Select marks several books; Delete removes them with their cache and
  reading positions. All marks everything, Cancel leaves select mode.

While reading:

- Tap the right half of the page for the next page, the left half for the
  previous page.
- Menu opens chapters, bookmarks (add, jump, hold to remove), search with
  next match, font and spacing choices, "Sleep now" which keeps the page on
  the screen and reopens the book when you wake the board, and Delete.
- The position is saved on every page turn.

## Mesh

ADRN is a MeshCore companion node on the SX1262 radio. See
[mesh.md](mesh.md) for the protocol notes. In the app:

- **Messages** lists channels (the Public channel is built in) and direct
  threads. Tap a thread to read, "Write a message" to send. Add a channel with
  its name and base64 key.
- **Scan for nodes** announces this node and lists every node heard while the
  page is open, with signal and hop count. Tap a node to message it.
- **Contacts** shows all nodes ever heard, newest first, with position when
  they share it.
- **Settings**: node name, mesh on or off, GPS position in adverts, automatic
  adverts every N hours, zero-hop or flood adverts now, channel removal,
  delete all messages. The radio preset is chosen under Network > LoRa.

Messages that arrive while you are elsewhere show as a toast.

## Dashboard

Clock, battery, weather for a location you set (latitude, longitude) and
counters for books, notes and mesh packets. "Start low-power dashboard" sleeps between redraws, waking
every N minutes to refresh the clock and weather over Wi-Fi; that gives days
of battery. BOOT returns to normal use.

## Notes

New note opens the keyboard. The keyboard suggests words as you type, learns
the words you use, offers accented and symbol alternatives on a long press
and has a number row. Notes are saved as text in `/notes`; tap the title to
rename, Delete removes the file. A Bluetooth keyboard paired under Network >
Bluetooth types into any text field.

## Network

- **Wi-Fi**: current connection, scan and join, known networks, automatic
  connection on or off, a hotspot for setup.
- **Bluetooth**: pair or forget a Bluetooth keyboard.
- **LoRa**: the radio switch and the radio preset. The radio is off until
  it is switched on here or with "Mesh enabled" in the Mesh settings (the
  same switch); off, the radio chip is in its sleep mode. The presets are
  MeshCore regional settings for Australia, New Zealand and the USA; this
  board is the 915 MHz variant, so only 915 MHz presets are offered.
- **GPS**: on or off, off until switched on. Off, nothing reads the module
  and no position is shown or sent. The module shares its supply with the
  radio and has no sleep command, so it only stops drawing power when the
  board sleeps or is powered off.
- **Web server**: on or off, device name (also reachable as `name.local`),
  port, read-only mode, upload size cap, idle switch-off, drop box folder,
  which interface to serve on, the access log and the password.

## Share

Make a link to a file or folder that works without a password for 1 hour, 1
day or 1 week. Text written here, or in the browser's Text share section, is
available on both sides. Links can be shown as a QR code and revoked.

## Display

- **Show a picture**: JPEG files from `/pictures`, dithered to 16 greys.
- **ID card**: name, title, organisation, phone, email and a note, with a QR
  code that holds them as a contact. Edit the fields on the device.
- **Sign**: two lines of large text, for a door or a desk.
- **Hang**: draws the picture, card or sign and switches the board off. The
  e-paper keeps the image without power; press BOOT to wake.

## Files

A browser for the whole card. Folders first, tap a folder to enter, Up goes
back, + Folder makes one. Tap a file to open it in the matching app, or hold
it for Open, Rename, Move to Books, Notes or Pictures, and Delete (asks
twice). The card button mounts, unmounts, shows free space and can format
the card.

## Settings

- **Backlight**: level and automatic switch-off when idle.
- **Display**: Quality or Fast refresh, clean the screen now, landscape.
- **Storage**: card information, unmount, mount, recreate standard folders,
  format.
- **Device**: time zone, date and time, sync time from the internet, system
  information, battery and sleep, back up or restore all settings to the
  card, firmware update check and the update URL, calibrate screen edges,
  restart.

**Battery and sleep** shows charge, voltage, current, temperature and an
estimate of the remaining time. Sleep when idle sends the board to deep sleep
after a chosen number of minutes of no touch. Only BOOT wakes it. Going to
sleep replaces the page with a plain "Sleeping" page, so the panel never
keeps a page that looks live. Power off cuts the battery path entirely; the
PWR key starts the board again. On USB power the board cannot lose power, so
Power off shows "Switched off" and sleeps; BOOT starts it.

**Sleep picture.** A JPEG stored on the card as `/pictures/sleep.jpg` is
shown while the board sleeps, in place of the "Sleeping" page. 540 x 960
pixels fills the screen in portrait; save it as a baseline (not progressive)
JPEG. Remove the file to get the plain page back.

**Screen PIN** sets a four-digit PIN that is asked for at every start and
every wake from sleep, and from "Lock screen" in the power menu. Until it is
entered, nothing behind the PIN pad can be used and the Home and side keys
do nothing. Five wrong tries are free; after that each further wrong try
doubles a wait, from 30 seconds up to 15 minutes, and a restart does not
reset the count. Changing or removing the PIN needs the current one. The PIN
keeps a finder out of the screens; it does not encrypt anything: the memory
card can still be read in another device. A forgotten PIN is cleared by
erasing the flash over USB (`esptool.py erase_flash`) and installing the
firmware again, which also clears the settings.

**Firmware update** reads a `release.json` from the update URL, compares the
version with the running one and offers to download and install the new
image after checking its SHA-256. The same images can be uploaded by hand in
the web UI's Settings section.
