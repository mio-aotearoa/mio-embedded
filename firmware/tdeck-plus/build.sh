#!/usr/bin/env bash
# Build the T-Deck Plus firmware: wadamesh + this repository's Kiwix app.
#
# The base is jade-on-mesh/wadamesh-tak, pinned in flake.lock. The Kiwix reader
# is new code in this repository, compiled into wadamesh's own T-Deck PlatformIO
# environment through patches/wadamesh/. Nothing is copied into the source.
#
# Usage: firmware/tdeck-plus/build.sh [extra pio args, e.g. -t upload]
# Nix:   nix run .#firmware        (same build, with PlatformIO from the store)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
ENV_NAME="${PIOENV:-LilyGo_TDeck_companion_radio_touch}"

die() {
    echo "error: $*" >&2
    # Surface it as an annotation when run from GitHub Actions.
    if [ "${GITHUB_ACTIONS:-}" = "true" ]; then echo "::error::tdeck build: $*"; fi
    exit 1
}

cd "$ROOT"

echo "==> step: sync third_party from flake.lock"
./scripts/sync-third-party.sh
[ -f third_party/wadamesh/platformio.ini ] || die "third_party/wadamesh is missing; run: ./scripts/patches.sh sync"

rev="$(python3 -c 'import json; print(json.load(open("flake.lock"))["nodes"]["wadamesh"]["locked"]["rev"])')"
echo "==> wadamesh rev: $rev (flake.lock)"

echo "==> step: apply the app series"
# wadamesh carries the app hooks; TactileBrowser makes Lexbor's encoding
# tables const so the browser's HTML/CSS engine fits in flash, not DRAM;
# esp32-ai adds the LLM_DEQ_ROW hook the ESP-AI app's SD-backed weights need;
# sloop-fm1 builds the pure-DSP engines alone (analog, digital FM, phase
# distortion, lofi, formant voice, trio, noise) on one track, without the sample
# engines, the shared-arena engines, the drums or the sample ROM.
./scripts/patches.sh apply wadamesh TactileBrowser TactileBrowserCore \
  esp32-ai esp32s3-arcade-3d voxel-flight RuView sloop-fm1

# Duktape ships raw sources only: build its amalgamation (build/duktape/).
echo "==> step: duktape amalgamation"
./scripts/duktape.sh

# The SLOOP app compiles the FM-1's DSP from third_party/sloop-fm1, whose sine,
# envelope and SVF tables are generated headers (SLOOP's own tools/gen_tables.py).
echo "==> step: SLOOP tables"
mkdir -p build/sloop
if [ ! -f build/sloop/felucca_tables.h ] ||
   [ build/sloop/felucca_tables.h -ot third_party/sloop-fm1/tools/gen_tables.py ]; then
    python3 third_party/sloop-fm1/tools/gen_tables.py build/sloop/felucca_tables.h
fi

# One core dir for both build paths (script and `nix run .#firmware`), so the
# espressif32 platform and lib_deps are downloaded only once. Force an absolute
# path: a broken nix mkShell once exported the literal string '$PWD/.platformio'.
case "${PLATFORMIO_CORE_DIR:-}" in
  ""|'$PWD/.platformio'|'$PWD/'*) export PLATFORMIO_CORE_DIR="$ROOT/.platformio" ;;
  /*) ;;
  *) export PLATFORMIO_CORE_DIR="$ROOT/.platformio" ;;
esac
mkdir -p "$PLATFORMIO_CORE_DIR"

echo "==> wadamesh base: ${rev:0:12}"
echo "==> PlatformIO core dir: $PLATFORMIO_CORE_DIR"
echo "==> building $ENV_NAME in third_party/wadamesh"

cd "$ROOT/third_party/wadamesh"
exec pio run -e "$ENV_NAME" "$@"
