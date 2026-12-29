#!/bin/bash
# Build the firmware files to attach to a GitHub release, into release/.
# Builds a temporary copy with an empty UserConfig.h, so your own settings are not
# published and your working files are not touched. Usage: ./make_release.sh
set -euo pipefail
ROOT=$(cd "$(dirname "$0")" && pwd)
OUT="$ROOT/release"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

grep -q '^#define INITIALIZE_NVRAM 0' "$ROOT/bat/include/Configuration.h" ||
    { echo "INITIALIZE_NVRAM must be 0 in a release"; exit 1; }
BAT=$(sed -n 's/^#define FUELGAUGEBAT_VERSION *\([0-9]*\).*/\1/p' "$ROOT/bat/include/Configuration.h")
MON=$(sed -n 's/^#define FUELGAUGEMON_VERSION *"\([^"]*\)".*/\1/p' "$ROOT/mon/include/Configuration.h")

for p in bat mon; do
    mkdir "$TMP/$p"
    cp -R "$ROOT/$p/src" "$ROOT/$p/include" "$ROOT/$p/platformio.ini" "$TMP/$p/"
    printf '#ifndef USER_CONFIG_H\n#define USER_CONFIG_H\n#endif\n' > "$TMP/$p/include/UserConfig.h"
done
cp -R "$ROOT/shared" "$TMP/"

UF2CONV=$(find ~/.platformio/packages -path '*tools/uf2conv/uf2conv.py' | head -1)
[ -n "$UF2CONV" ] || { echo "uf2conv.py not found: build bat once with PlatformIO first"; exit 1; }

# project, PlatformIO environment, name of the release file
build() {
    if ! (cd "$TMP/$1" && pio run -e "$2") > "$TMP/$3.log" 2>&1; then
        tail -30 "$TMP/$3.log"; echo "FAILED: $3"; return 1
    fi
    python3 "$UF2CONV" "$TMP/$1/.pio/build/$2/firmware.hex" -c -f 0xADA52840 -o "$TMP/$3.uf2" > /dev/null
}
pids=()
build bat adafruit_itsybitsy_nrf52840    "gauge-itsybitsy-v$BAT" & pids+=($!)
build bat seeed_xiao_nrf52840_sense      "gauge-xiao-v$BAT"      & pids+=($!)
build mon adafruit_feather_nrf52840      "display-feather-v$MON" & pids+=($!)
build mon seeed_xiao_nrf52840            "display-xiao-v$MON"    & pids+=($!)
for p in "${pids[@]}"; do wait "$p"; done

mkdir -p "$OUT"
rm -f "$OUT"/gauge-*.uf2 "$OUT"/display-*.uf2
cp "$TMP"/*.uf2 "$OUT/"
(cd "$OUT" && shasum -a 256 *.uf2 > SHA256SUMS.txt && cat SHA256SUMS.txt)
