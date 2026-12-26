#!/bin/sh
# Build ADRN and write releases/<version>/ with the application image, a merged
# full-flash image, their SHA-256 sums and a release.json for the update check.
set -e
cd "$(dirname "$0")/.."
VER=$(tr -d ' \n' < VERSION)
OUT=releases/$VER
PIO=${PIO:-$HOME/.local/bin/pio}
# never compile personal Wi-Fi defaults into a published image
if [ -f secrets.ini ]; then mv secrets.ini secrets.ini.release-bak; trap 'mv secrets.ini.release-bak secrets.ini' EXIT; fi
$PIO run -e adrn
mkdir -p "$OUT"
B=.pio/build/adrn
cp "$B/firmware.bin" "$OUT/adrn-$VER.bin"
$PIO pkg exec -p tool-esptoolpy -- esptool.py --chip esp32s3 merge_bin -o "$OUT/adrn-$VER-full.bin" \
    --flash_mode dio --flash_size 16MB \
    0x0 "$B/bootloader.bin" 0x8000 "$B/partitions.bin" 0xe000 "$HOME/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin" 0x10000 "$B/firmware.bin"
(cd "$OUT" && shasum -a 256 adrn-$VER.bin adrn-$VER-full.bin > SHA256SUMS)
SHA=$(shasum -a 256 "$OUT/adrn-$VER.bin" | cut -d' ' -f1)
NOTES=${1:-"ADRN $VER"}
printf '{"version":"%s","file":"adrn-%s.bin","sha256":"%s","notes":"%s"}\n' "$VER" "$VER" "$SHA" "$NOTES" > "$OUT/release.json"
echo "wrote $OUT"; ls -la "$OUT"
