#!/bin/sh
# Build ADRN and write releases/<version>/ with the application image, a merged
# full-flash image, their SHA-256 sums and a release.json for the update check.
set -e
cd "$(dirname "$0")/.."
VER=$(tr -d ' \n' < VERSION)
OUT=releases/$VER
PIO=${PIO:-$HOME/.local/bin/pio}
# Checked before anything is built or written: firmware built from a tree whose update_key.h holds a key refuses
# unsigned updates, so a release without the signing key would be rejected by every device.
KEYFILE=${ADRN_SIGNING_KEY:-signing_key.pem}
if [ ! -f "$KEYFILE" ] && python3 tools/sign.py keyset; then
    echo "error: src/adrn/update_key.h holds a signing key but $KEYFILE was not found; nothing written" >&2
    exit 1
fi
# never compile personal Wi-Fi defaults into a published image
if [ -f secrets.ini ]; then mv secrets.ini secrets.ini.release-bak; trap 'mv secrets.ini.release-bak secrets.ini' EXIT; fi
# release images leave out the serial test hooks (injected touches, injected and test mesh packets)
# the version stamp is written into the image only when it is linked: force that, or a VERSION bump without a
# source change would ship the old stamp under the new name
rm -f .pio/build/adrn/firmware.bin .pio/build/adrn/firmware.elf
PLATFORMIO_BUILD_FLAGS="-DADRN_RELEASE" $PIO run -e adrn
mkdir -p "$OUT"
B=.pio/build/adrn
cp "$B/firmware.bin" "$OUT/adrn-$VER.bin"
$PIO pkg exec -p tool-esptoolpy -- esptool.py --chip esp32s3 merge_bin -o "$OUT/adrn-$VER-full.bin" \
    --flash_mode dio --flash_size 16MB \
    0x0 "$B/bootloader.bin" 0x8000 "$B/partitions.bin" 0xe000 "$HOME/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin" 0x10000 "$B/firmware.bin"
(cd "$OUT" && shasum -a 256 adrn-$VER.bin adrn-$VER-full.bin > SHA256SUMS)
SHA=$(shasum -a 256 "$OUT/adrn-$VER.bin" | cut -d' ' -f1)
NOTES=${1:-"ADRN $VER"}
# sign the image when a signing key exists (tools/sign.py keygen); devices built with its public half require it
SIG=""
if [ -f "$KEYFILE" ]; then
    SIG=$(python3 tools/sign.py sign "$OUT/adrn-$VER.bin")
    python3 tools/sign.py verify "$OUT/adrn-$VER.bin" "$SIG"
else
    echo "no signing key: release.json is unsigned"
fi
# written by a JSON encoder: quotes or line breaks in the notes must not break the file
python3 - "$VER" "$SHA" "$SIG" "$NOTES" > "$OUT/release.json" <<'PYEOF'
import json, sys
ver, sha, sig, notes = sys.argv[1:5]
d = {"version": ver, "file": "adrn-%s.bin" % ver, "sha256": sha}
if sig: d["sig"] = sig
d["notes"] = notes
print(json.dumps(d, separators=(",", ":")))
PYEOF
echo "wrote $OUT"; ls -la "$OUT"
