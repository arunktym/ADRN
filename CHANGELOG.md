# Changes

## Unreleased

Keys
- The touch home key under the screen works: it returns to the launcher from anywhere.
- BOOT opens a power menu (Sleep, Power off, Lock screen, Restart); holding it still sleeps at once.
- The side key opens Mesh. It no longer turns reader pages or goes back.
- A touch never wakes the board; the "Wake on touch" setting is gone. BOOT wakes from sleep, PWR starts after
  Power off.

Speed
- Scrolling a long page (Settings, lists) no longer flashes the whole screen for every frame: scroll frames use
  the quick waveform (about 125 ms instead of 345 ms each) and one clean refresh follows when the list stops.

New
- Optional four-digit screen PIN (first item in Settings), asked for at every start and wake, with a growing wait after five
  wrong tries. A paired Bluetooth keyboard cannot type into a page behind the PIN pad.
- A picture stored as `/pictures/sleep.jpg` is shown while the board sleeps.

## 1.0.1

Power and sleep
- Sleep no longer wakes again at once: it waits for BOOT to be released and for the touch line to settle.
- "Wake on touch" is honoured by every way of going to sleep.
- Sleep and power off draw a plain page first, so the panel does not keep a page that looks live.
- Power off on USB power sleeps with touch wake disabled instead of refusing.
- The frontlight pin is held off during sleep; the memory card is unmounted before sleep.
- On battery the board warns below 3.45 V and powers off below 3.30 V.

Hardware
- LoRa and GPS run only while switched on (Network page; Mesh settings). GPS starts off.
- GPS start-up no longer costs about 10 s at every start; the GPS receive buffer size now takes effect.
- The touch controller start-up is retried.
- A side key press during a screen refresh is no longer lost, and a failed bus read no longer looks like a press.
- The side key turns the page while reading.
- Implausible battery gauge samples are ignored.
- LoRa: the reference oscillator is powered at the 2.4 V the board needs (was the library default of 1.6 V),
  boosted receive gain is on, and the transmit-done interrupt is no longer taken for a received packet.
- A radio self-test over serial (`LT`), and signal strength and frequency error logged for every packet.
- The radio has its own task on the second processor core: packets are read the moment they arrive, even during
  a screen refresh, and sending (listen-before-talk, then transmit) no longer freezes the screen and touch.

Speed
- Small screen updates (a pressed button, a typed letter, the status bar) use the fast waveform: about 60 to
  100 ms instead of about 300 ms.
- The panel's power supply stays up for about a second after an update, so the next update starts at once.
- Reader page turns use the fast waveform by default.
- Logging no longer stalls the device when USB is connected and nothing reads the port.
- Bluetooth keyboard reconnects run on the second processor core.
- The log names anything that holds the main loop for more than 150 ms.

Branding and licence
- ADRN is published by Pentapod (pentapod.io) as free and open-source software under the MIT licence. The
  name appears on the start-up and sleep pages, in Settings, in the web pages and in the documentation.

Removed
- The website and host monitor (app, background checks, web page section and `/api/monitor`).

Security
- POST requests sent by a browser on behalf of another website are refused.
- File names are cleaned on upload and encoded in pages; shared HTML and SVG files are served as plain text.
- The web password is no longer written to the log.
- Settings restore accepts only the keys a backup contains.
- Firmware updates require https, a SHA-256 checksum and an Ed25519 signature.
- The drop box is limited to 100 MB per file when no size cap is set.
- Bounds checks in the EPUB archive reader; one-byte over-read fixed in mesh acknowledgements.
- Release images leave out the serial test hooks.

Radio and mesh (review round)
- The radio holds the shared SPI bus for each whole operation: memory card transfers slipping in between radio
  commands made transmissions fail at random with "invalid command".
- Listening before sending no longer aborts a packet that is being received; it waits for it instead.
- A radio that does not answer no longer shuts down the bus the memory card is on.
- Delivery receipts are kept on the card; an open chat redraws when a message or receipt arrives; a resent message
  is shown once; a late receipt for the first attempt still counts.
- Contacts are saved even on a busy mesh and before sleep; a full contact table drops the node not heard for
  longest; changing the preset takes its path hash size at once; a send that could not be queued is not shown as sent.
- Scan for nodes sends one flood advert (the zero-hop copy before it stopped repeaters passing the flood on).
- Long channel histories open at the newest message (the newest 50 are shown).

Mesh presets
- The preset table matches the Australian MeshCore presets: Wide is SF11 (was SF10), Narrow uses coding rate 8,
  and Mid (915.075 MHz, 125 kHz, SF9: Greater Sydney and most of NSW) is the default. Devices on an older
  default move to Mid once.
- The preset can be changed in Mesh > Settings as well as Network > LoRa; the Sydney and Victoria presets are
  named after where they are used.
- The radio counts preambles, decoded headers, header errors and bad checksums; the self-test prints them.
- A packet whose preamble has just started holds off a send; a failed transmission is tried once more.
- A failed switch back to receive is retried instead of leaving the radio deaf.

Reader, notes and pictures (review round)
- Crashes fixed: leaving a book by BOOT, the side key or the search prompt left dangling page widgets and timers;
  renaming a note with the keyboard up freed the keyboard twice; first start crashed if the calibration page was
  left untouched for 30 s.
- A note is saved when the editor is left by a key, a prompt or sleep; saving goes through a temporary file and
  reports a full card; files that are not plain text or are over 64 KB are not opened for editing.
- Swiping turns the page (it never did); hold-to-delete no longer acts on the item that slides under the finger.
- "Back" in a text prompt no longer erases the field being edited (ID card, update address).
- Page indexes are kept per font and line spacing, checked when loaded, and not saved after a read error.
- A book conversion cut short by a full card is not cached as the book; archives cannot unpack without limit;
  saved web pages with scripts no longer lose the rest of the chapter.
- Progressive JPEGs fill the screen; a crafted picture can no longer overflow the resize buffer.
- BOOT and the side key close a full-screen card, sign or picture.

Buttons, clock and screen (review round)
- A key press counts as activity (no idle sleep or light-off while turning pages or typing on a keyboard).
- Button timing no longer misreads a fresh press as a long press; a long press released while the device was
  busy is still delivered; contact bounce on BOOT no longer drops a click.
- "Clean the screen" acts at once; progress messages ("Downloading...", "Formatting...") are actually drawn.
- The clock set from GPS is no longer off by the time-zone offset.
- The low-power dashboard checks the battery on every wake.

Web and tools (review round)
- Uploads honour the network-scope setting (firmware upload included); a failed or oversized file in a
  multi-file upload is reported; uploads to the hidden top level are refused.
- "TLS not verified" checks work; checks do not report every service down when Wi-Fi is down.
- An update is refused when the downloaded image is not newer than the installed firmware.
- release.sh refuses to write an unsigned release when the firmware requires signatures, verifies against the key
  the devices hold, always stamps the current version, and writes valid JSON.

Fixes
- The update check resolves the image name in release.json relative to its address.
- A web upload no longer crashes the device when memory for its buffer cannot be had.
- Missing memory and size checks added in the picture viewer and the web screenshot.
- Removed the unused keyboard source, 16 functions nothing called, and other dead code; the project's own
  sources now build without compiler warnings.
