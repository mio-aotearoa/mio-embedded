#!/usr/bin/env bash
# Build SLOOP, the groovebox firmware for the M-VAVE FM-1 (JieLi AC79).
#
# SLOOP is the upstream project isod89/sloop-fm1, pinned as the `sloop-fm1`
# flake input and materialized at `third_party/sloop-fm1`. This wrapper does the
# two things upstream expects outside its tree, then runs its build:
#
#   * the JieLi Linux toolchain (clang 4.0.1 for pi32v2), Linux x86-64 only;
#   * three JieLi AC79 SDK files (Apache-2.0). Only these three are used, so the
#     wrapper downloads just them instead of the 538 MB SDK checkout.
#
# Both are cached in .toolchains/fm1/ (git-ignored), like the ESP-IDF checkout
# for the E1002. Their file hashes are pinned here; a mismatch stops the build.
#
# Usage: firmware/sloop-fm1/build.sh [--release X.Y] [--from <third_party dir>]
#                                     [-h|--help]
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
DEPS="$ROOT/.toolchains/fm1"
SDK_TAG="AC79NN_SDK_V1.2.1_2023-12-13"
SDK_RAW="https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/raw/$SDK_TAG/cpu/wl82/tools"
SRC="${SLOOP_SRC:-$ROOT/third_party/sloop-fm1}"

# The three SDK files SLOOP uses, with the hashes tools/build.py expects.
SDK_FILES=(
    "uboot.boot 4e3b4c220dc96641cb5a723f41e68ce41d5261ae9434bb33fbd7f2c59976ded4"
    "cfg_tool.bin 276579954f076886a6a7694f65dc71c034a63a2c204b76749065c0ac7b010d1b"
    "cfg/eq_cfg_hw.bin 41167491bffed4651750719c973d2758adeb9021a5670d02d6a53c85ed80ea7d"
)

die() { echo "error: $*" >&2; exit 1; }

FROM=""
ARGS=()
while [ "$#" -gt 0 ]; do
    case "$1" in
        --from) [ "$#" -ge 2 ] || die "--from needs a directory"; FROM="$2"; shift 2 ;;
        -h | --help)
            sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *) ARGS+=("$1"); shift ;;
    esac
done

cd "$ROOT"

if [ -n "$FROM" ]; then
    ./scripts/sync-third-party.sh --from "$FROM"
elif [ "${SLOOP_SKIP_SYNC:-0}" != 1 ]; then
    ./scripts/sync-third-party.sh
fi
[ -f "$SRC/build.sh" ] || die "third_party/sloop-fm1 is missing; run: ./scripts/patches.sh sync"

# ---- toolchain (default: .toolchains/fm1/jieli/toolchain, else ~/.jieli/toolchain)
if [ -z "${JIELI_TOOLCHAIN:-}" ]; then
    JIELI_TOOLCHAIN="$DEPS/jieli/toolchain"
    if [ ! -x "$JIELI_TOOLCHAIN/pi32v2/bin/clang" ]; then
        echo "==> fetching the JieLi toolchain into $DEPS/jieli (25 MB)"
        sh "$SRC/tools/get_toolchain.sh" "$DEPS/jieli"
    fi
elif [ ! -x "$JIELI_TOOLCHAIN/pi32v2/bin/clang" ]; then
    die "JIELI_TOOLCHAIN=$JIELI_TOOLCHAIN has no pi32v2/bin/clang"
fi
export JIELI_TOOLCHAIN

# ---- AC79 SDK files (default: .toolchains/fm1/ac79, else $AC79_SDK)
if [ -z "${AC79_SDK:-}" ]; then
    AC79_SDK="$DEPS/ac79"
    for entry in "${SDK_FILES[@]}"; do
        rel="${entry%% *}"
        sha="${entry##* }"
        dest="$AC79_SDK/cpu/wl82/tools/$rel"
        if [ -f "$dest" ] && [ "$(sha256sum "$dest" | cut -d' ' -f1)" = "$sha" ]; then
            continue
        fi
        echo "==> fetching AC79 SDK file $rel"
        mkdir -p "$(dirname "$dest")"
        curl -fsSL --retry 3 -o "$dest" "$SDK_RAW/$rel" || die "cannot download $rel"
        got="$(sha256sum "$dest" | cut -d' ' -f1)"
        [ "$got" = "$sha" ] || die "$rel: sha256 $got, expected $sha"
    done
elif [ ! -f "$AC79_SDK/cpu/wl82/tools/uboot.boot" ]; then
    die "AC79_SDK=$AC79_SDK has no cpu/wl82/tools/uboot.boot"
fi
export AC79_SDK

echo "==> sloop-fm1 rev: $(python3 -c 'import json; print(json.load(open("flake.lock"))["nodes"]["sloop-fm1"]["locked"]["rev"])')"
echo "==> JieLi toolchain: $JIELI_TOOLCHAIN"
echo "==> AC79 SDK files: $AC79_SDK"

# ---- AMB-1 as the second instrument (flake inputs fm1-amb + fm1-base)
# SLOOP keeps every function: build.py compiles it with -Oz (13 KB less flash), links amb.o, and app.ld
# puts AMB-1's 262 KB of working memory on .pool's address (one instrument plays at a time).
AMB_SRC="$ROOT/third_party/fm1-amb"
BASE_SRC="$ROOT/third_party/fm1-base"
[ -f "$AMB_SRC/app/dsp/amb.c" ] || die "third_party/fm1-amb is missing; run: ./scripts/sync-third-party.sh"
[ -f "$BASE_SRC/include/fastmath.h" ] || die "third_party/fm1-base is missing; run: ./scripts/sync-third-party.sh"
if [ "${SLOOP_SKIP_PATCHES:-0}" != 1 ]; then
    ./scripts/patches.sh apply fm1-amb sloop-fm1-amb >/dev/null
fi
# build.py compiles build/amb/amb.c and links amb.o: stage the pinned sources there (build/ is scratch)
mkdir -p "$SRC/build/amb"
cp "$AMB_SRC/app/dsp/amb.c" "$AMB_SRC/app/dsp/amb.h" "$BASE_SRC/include/fastmath.h" "$SRC/build/amb/"
echo "==> AMB-1: third_party/fm1-amb (MPL-2.0), staged in build/amb"

echo "==> building in $SRC"

# Upstream's scripts carry no exec bit in git (mode 100644), so run them with sh.
cd "$SRC"
exec sh ./build.sh "${ARGS[@]}"
