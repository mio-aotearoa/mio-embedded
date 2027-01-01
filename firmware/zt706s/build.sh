#!/usr/bin/env bash
# Build the ZT706S firmware from OpenOSC (pinned in flake.lock).
#
# OpenOSC is the upstream firmware for the ZT703S / ZT706S scopemeters. This
# wrapper syncs third_party/OpenOSC from flake.lock, applies patches/OpenOSC
# when a series exists, then runs PlatformIO for the ZT706S environments.
#
# Usage: firmware/zt706s/build.sh [all|recovery|firmware] [extra pio args]
#   all       both zt706s_recovery (ZTK) and zt706s_firmware (OSC)  [default]
#   recovery  factory/recovery image: OpenOSC-Recovery-ZT706S.ZTK
#   firmware  application image:      OpenOSC-Firmware-ZT706S.OSC
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TARGET="${1:-all}"
if [ "$#" -gt 0 ]; then shift; fi

die() {
    echo "error: $*" >&2
    if [ "${GITHUB_ACTIONS:-}" = "true" ]; then echo "::error::zt706s build: $*"; fi
    exit 1
}

case "$TARGET" in
    all)      ENVS=(zt706s_recovery zt706s_firmware) ;;
    recovery) ENVS=(zt706s_recovery) ;;
    firmware|app) ENVS=(zt706s_firmware) ;;
    *) die "usage: firmware/zt706s/build.sh [all|recovery|firmware] [extra pio args]" ;;
esac

cd "$ROOT"

echo "==> step: sync third_party from flake.lock"
./scripts/sync-third-party.sh
[ -f third_party/OpenOSC/platformio.ini ] || die "third_party/OpenOSC is missing; run: ./scripts/patches.sh sync"

rev="$(python3 -c 'import json; print(json.load(open("flake.lock"))["nodes"]["openosc"]["locked"]["rev"])')"
echo "==> OpenOSC rev: $rev (flake.lock)"

if [ -f patches/OpenOSC/series ]; then
    echo "==> step: apply the OpenOSC series"
    # sloop-fm1's subset patch: the generator source builds the pure-DSP engines only
    ./scripts/patches.sh apply OpenOSC sloop-fm1
fi

# One core dir for every PlatformIO build in this repo.
case "${PLATFORMIO_CORE_DIR:-}" in
  ""|'$PWD/.platformio'|'$PWD/'*) export PLATFORMIO_CORE_DIR="$ROOT/.platformio" ;;
  /*) ;;
  *) export PLATFORMIO_CORE_DIR="$ROOT/.platformio" ;;
esac
mkdir -p "$PLATFORMIO_CORE_DIR"

env_args=()
for env in "${ENVS[@]}"; do
    env_args+=(-e "$env")
done

# SLOOP's fixed-point tables for the generator source (firmware/zt706s/sloop_source.c).
echo "==> SLOOP tables: build/zt706s/sloop/felucca_tables.h"
mkdir -p "$ROOT/build/zt706s/sloop"
python3 third_party/sloop-fm1/tools/gen_tables.py build/zt706s/sloop/felucca_tables.h

# CHOPPAH's entry in the generator source (firmware/zt706s/drum_source.c): one
# royalty-free Amen break from the pinned fm1-break-choppah input, sliced with
# its own tools/prep_breaks.py into the CHB1 bank header the firmware reads.
echo "==> CHOPPAH break bank: build/zt706s/drum/drum_bank.h"
mkdir -p "$ROOT/build/zt706s/drum"
python3 third_party/fm1-break-choppah/tools/prep_breaks.py \
    third_party/fm1-break-choppah/breaks/cw/cw_amen10_135.wav:135:1:AMEN \
    --break-slices 16 --rate 11025 --transients \
    --header build/zt706s/drum/drum_bank.h \
    -o build/zt706s/drum/drum_bank.bin

echo "==> PlatformIO core dir: $PLATFORMIO_CORE_DIR"
echo "==> building ${ENVS[*]} in third_party/OpenOSC"

cd "$ROOT/third_party/OpenOSC"
exec pio run "${env_args[@]}" "$@"
