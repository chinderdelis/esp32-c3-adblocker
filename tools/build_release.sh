#!/usr/bin/env bash
# Builds the single flashable image (offset 0x0) and the web flasher folder.
set -euo pipefail
cd "$(dirname "$0")/.."

# Credentials in secrets.h would end up inside the published binary.
cmp -s src/secrets.h src/secrets.example.h || {
  echo "src/secrets.h differs from the example: refusing to build a public binary" >&2; exit 1; }

PIO=$(command -v pio || echo "$HOME/.local/bin/pio")
CORE=${PLATFORMIO_CORE_DIR:-$HOME/.platformio}
# Keep the builder's home directory out of the published binary (__FILE__ paths).
export PLATFORMIO_BUILD_FLAGS="-ffile-prefix-map=$CORE=pio -ffile-prefix-map=$PWD=."
"$PIO" run -e c3-single
B=.pio/build/c3-single
VERSION=$(sed -n 's/.*FIRMWARE_VERSION = "\([^"]*\)".*/\1/p' src/main.cpp)
NAME=c3-adblocker-$VERSION.bin

rm -rf release web-flasher/dist
mkdir -p release web-flasher/dist
python3 "$CORE/packages/tool-esptoolpy/esptool.py" --chip esp32c3 merge_bin \
  --flash_mode dio --flash_freq 80m --flash_size 4MB -o "release/$NAME" \
  0x0 "$B/bootloader.bin" 0x8000 "$B/partitions.bin" 0x10000 "$B/firmware.bin"

cp web-flasher/index.html "release/$NAME" web-flasher/dist/
cat > web-flasher/dist/manifest.json <<JSON
{
  "name": "ESP32-C3 AdBlocker",
  "version": "$VERSION",
  "new_install_prompt_erase": true,
  "new_install_improv_wait_time": 0,
  "builds": [
    { "chipFamily": "ESP32-C3", "parts": [ { "path": "$NAME", "offset": 0 } ] }
  ]
}
JSON
(cd release && sha256sum "$NAME" > SHA256SUMS)
echo "release/$NAME and web-flasher/dist/ ready"
