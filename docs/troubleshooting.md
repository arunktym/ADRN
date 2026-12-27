# Troubleshooting

**The board does not answer on serial and will not flash.** Press RST. If
esptool still cannot connect, hold BOOT, tap RST, release BOOT and flash
again. The USB port staying visible on the computer does not mean the CPU
is running; the USB controller enumerates in hardware.

**Touches land in the wrong place.** Settings > Calibrate screen edges.
Landscape and portrait share one calibration.

**The screen shows ghosts of the previous page.** Quick panel > Clean, or
switch Fast mode off. ADRN does a full clean automatically every 40 partial
updates.

**Uploads fail with "could not write to the memory card".** The card is
slow or faulty. ADRN already retries each block once; try another card, or
format this one from Settings > Memory card. Upload one file at a time.

**A big EPUB takes long to open.** The first opening converts the book to
text in `/adrn/cache`. Later openings are instant. The cache is removed when
the book is deleted.

**The clock is wrong.** Check the time zone under Settings. With Wi-Fi the
time comes from the internet and is written to the real-time clock; without
Wi-Fi set it by hand under Date and time. A GPS fix also sets it.

**LoRa shows "off", or the mesh page says the radio is powered down.** From
1.0.1 the radio runs only while it is switched on: Network > LoRa, or Mesh >
Settings > Mesh enabled.

**No GPS position.** From 1.0.1 the GPS is off until switched on under
Network. After switching on, a first fix outdoors takes a minute or more.

**Transmissions fail with "invalid command" (code -706 or -707).** Fixed in
1.0.1: memory card transfers could slip in between radio commands. The radio
now holds the shared bus for each whole operation.

**Is the radio working at all?** Over serial, `LT` prints the radio chip's
error register, the noise floor (about -105 to -110 dBm at 250 kHz is
normal) and counters of what has been heard since start: preambles,
decoded headers, header errors, bad checksums and good packets. All zero
means no LoRa signal on this preset reached the radio. Every received packet is logged as `[radio]
packet` with its signal strength and frequency error. Proving reception
needs a second node in range.

**Nothing is heard on the mesh.** Indoors in a city, a 915 MHz companion
often hears nothing. Try Scan for nodes near a window or outdoors, confirm
the preset matches the local MeshCore community, and check Network > LoRa
shows the radio as found.

**The board feels slow while plugged into a computer.** Before 1.0.1 every
log line waited up to 100 ms when USB was connected and no program was
reading the serial port, and the site checks and Bluetooth keyboard
reconnects ran on the same processor core as the screen. Update. If it is
still slow, the log (web page > Logs) names the culprit in `[slow]` lines.

**A web request answers "request from another site refused".** Since 1.0.1 a
POST that a browser sends on behalf of another website is refused. Open the
device's own page and use that.

**Firmware update is refused.** Since 1.0.1 the update URL and the firmware
address must be https, and release.json must carry the SHA-256 checksum.

**The web page does not load.** Confirm the web server is on (quick panel),
the address shown under Network > Web server, and that your computer is on
the same network. Some computers route the home subnet through a VPN; bind
curl or the browser to the local interface in that case.

**The board switched itself off.** Sleep when idle is set under Battery and
sleep; press BOOT. A touch does not wake it. After Power off, hold the PWR
key for a second.

**The PIN is forgotten.** Erase the flash over USB (`esptool.py erase_flash`)
and install the firmware again. Settings are lost; the memory card is not
touched.

**The board wakes again right after going to sleep.** Firmware before 1.0.1
went to sleep while BOOT was still held, or while the touch line was still
active, and either one woke it at once. Update.

**The screen still shows a page after sleep or power off.** E-paper keeps
its last image without power. From 1.0.1 the board draws a "Sleeping",
"Switched off" or "Powered off" page first. The reader's "Sleep now" and
Hang keep their page on purpose.

**The board switched off showing "Battery empty".** On battery, from 1.0.1,
the board warns below 3.45 V and powers off after three readings below
3.30 V, before a brown-out can damage the card. Connect USB power.

**Power off on USB.** USB keeps the board powered, so the battery path
cannot switch it off. It sleeps instead, with touch wake disabled; press BOOT.

**Side key does nothing.** Firmware before 1.0.0 configured its expander
pin as an output. Update.

**Books cannot be deleted.** Use Select in the library, mark the books and
tap Delete. Holding a book was never a reliable gesture and was removed.
