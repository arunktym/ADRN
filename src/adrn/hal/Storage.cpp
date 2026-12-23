#include "Storage.h"
#include <sd_diskio.h>
#include <ff.h>
#include "Log.h"
#include <SPI.h>
#include "board_pins.h"

namespace adrn {
Storage storage;
bool Storage::begin() {
    // 20 MHz gave sporadic bad status tokens (0x33) on writes; the vendor examples use 4-10 MHz
    ok_ = SD.begin(PIN_SD_CS, SPI, 10000000, "/sd") && SD.cardType() != CARD_NONE;
    if (ok_) ensureLayout();
    return ok_;
}
void Storage::ensureLayout() {
    const char *dirs[] = { "/books", "/notes", "/pictures", "/adrn", "/adrn/fonts", "/adrn/log" };
    for (auto d : dirs) if (!SD.exists(d)) SD.mkdir(d);
}
}

namespace adrn {
void Storage::end() { if (ok_) { SD.end(); ok_ = false; } }
const char *Storage::cardTypeName() const {
    if (!ok_) return "none";
    switch (SD.cardType()) { case CARD_MMC: return "MMC"; case CARD_SD: return "SDSC"; case CARD_SDHC: return "SDHC/SDXC"; default: return "unknown"; }
}
uint32_t Storage::countFiles(const char *dir, uint64_t *bytes) const {
    if (!ok_) return 0; uint32_t n = 0; File d = SD.open(dir); if (!d) return 0;
    for (File f = d.openNextFile(); f; f = d.openNextFile()) { if (!f.isDirectory()) { n++; if (bytes) *bytes += f.size(); } f.close(); }
    d.close(); return n;
}
bool Storage::format() {
    if (!ok_) return false;
    Log.println("[sd] formatting card");
    sdcard_unmount(0);                                   // the card is FatFS drive 0 (only volume registered)
    void *work = malloc(FF_MAX_SS); if (!work) return false;
    FRESULT r = f_mkfs("0:", FM_ANY, 0, work, FF_MAX_SS);
    free(work);
    SD.end(); ok_ = false;
    Log.printf("[sd] f_mkfs result %d\n", (int)r);
    delay(200);
    bool ok = begin();
    return r == FR_OK && ok;
}
}
