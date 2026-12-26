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

**Nothing is heard on the mesh.** Indoors in a city, a 915 MHz companion
often hears nothing. Try Scan for nodes near a window or outdoors, confirm
the preset matches the local MeshCore community, and check Network > LoRa
shows the radio as found.

**The web page does not load.** Confirm the web server is on (quick panel),
the address shown under Network > Web server, and that your computer is on
the same network. Some computers route the home subnet through a VPN; bind
curl or the browser to the local interface in that case.

**The board switched itself off.** Sleep when idle is set under Battery and
sleep; press BOOT, or touch the screen when Wake on touch is on. After Power
off, hold the PWR key.

**Power off does nothing.** It is refused while USB is connected; unplug
first.

**Side key does nothing.** Firmware before 1.0.0 configured its expander
pin as an output. Update.

**Books cannot be deleted.** Use Select in the library, mark the books and
tap Delete. Holding a book was never a reliable gesture and was removed.
