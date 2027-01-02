#!/usr/bin/env bash
# Build SLOOP, the groovebox firmware for the M-VAVE FM-1 (JieLi AC79).
#
# SLOOP is the upstream project isod89/sloop-fm1, pinned as the `sloop-fm1`
# flake input and materialized at `third_party/sloop-fm1`. This wrapper does the
# two things upstream expects outside its tree, then runs its build:
#
#   * the pi32v2 toolchain: `nix run .#sloop-fm1` sets JIELI_TOOLCHAIN to the
#     Nix-built pi32v2-llvm (firmware/sloop-fm1/pi32v2-toolchain.nix). Without
#     it, standalone Linux x86-64 downloads JieLi's clang 4.0.1 toolchain and
#     macOS downloads the native pi32v2-llvm release;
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
SDK_REV="ffbb2a8d925682ba6880d643a83a63ee0691ec09"
SDK_GITHUB="https://raw.githubusercontent.com/amitv87/fw-AC79_AIoT_SDK/$SDK_REV/cpu/wl82/tools"
SDK_GITEE="https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK/raw/$SDK_TAG/cpu/wl82/tools"
SRC="${SLOOP_SRC:-$ROOT/third_party/sloop-fm1}"

# The three SDK files SLOOP uses, with the hashes tools/build.py expects.
SDK_FILES=(
    "uboot.boot 4e3b4c220dc96641cb5a723f41e68ce41d5261ae9434bb33fbd7f2c59976ded4"
    "cfg_tool.bin 276579954f076886a6a7694f65dc71c034a63a2c204b76749065c0ac7b010d1b"
    "cfg/eq_cfg_hw.bin 41167491bffed4651750719c973d2758adeb9021a5670d02d6a53c85ed80ea7d"
)

# Native macOS toolchain (pi32v2-llvm, Apple silicon and Intel builds).
NATIVE_VER="23.1.8-6"
NATIVE_URL="https://github.com/tidelands/pi32v2-llvm/releases/download/pi32v2-$NATIVE_VER"

die() { echo "error: $*" >&2; exit 1; }

FROM=""
ARGS=()
while [ "$#" -gt 0 ]; do
    case "$1" in
        --from) [ "$#" -ge 2 ] || die "--from needs a directory"; FROM="$2"; shift 2 ;;
        -h | --help)
            sed -n '2,19p' "$0" | sed 's/^# \{0,1\}//'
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

HOST_OS="$(uname -s)"
HOST_ARCH="$(uname -m)"

if [ "$HOST_OS" = Darwin ]; then
    if [ -z "${JIELI_TOOLCHAIN:-}" ]; then
        case "$HOST_ARCH" in
            arm64 | aarch64) NATIVE_ASSET="macos-arm64"; NATIVE_SHA="98327d3dccc3ea12021ed2473a91f70b46c75734f3c1b91ce51356a7e9565f22" ;;
            x86_64) NATIVE_ASSET="macos-x64"; NATIVE_SHA="340e62d3dd65dec2a47900ed3795f2536bcfddc0a7657b134ceb0195ac6f8c57" ;;
            *) die "no native macOS toolchain for $HOST_ARCH" ;;
        esac
        LLVM_DIR="$DEPS/pi32v2-llvm"
        if [ ! -x "$LLVM_DIR/bin/clang" ] || ! grep -q "$NATIVE_VER" "$LLVM_DIR/VERSION" 2>/dev/null; then
            echo "==> fetching the native pi32v2-llvm $NATIVE_VER toolchain into $LLVM_DIR"
            mkdir -p "$DEPS"
            tarball="$DEPS/pi32v2-llvm-$NATIVE_VER-$NATIVE_ASSET.tar.xz"
            curl -fL --retry 3 -o "$tarball" "$NATIVE_URL/pi32v2-llvm-$NATIVE_VER-$NATIVE_ASSET.tar.xz" || die "cannot download the native toolchain"
            got="$(sha256sum "$tarball" | cut -d' ' -f1)"
            [ "$got" = "$NATIVE_SHA" ] || die "native toolchain: sha256 $got, expected $NATIVE_SHA"
            rm -rf "$LLVM_DIR"
            mkdir -p "$LLVM_DIR"
            tar -xJf "$tarball" -C "$LLVM_DIR" --strip-components=1
            rm -f "$tarball"
        fi
        # JieLi-layout drop-in: build.py calls pi32v2/bin/clang, pi32v2/bin/ld, common/bin/{objcopy,objdump}.
        # -mfprev1 (clang 4 FPU flag) maps to -target-feature +fprev1; ld.lld needs the runtime builtins
        # and --no-check-sections (SLOOP overlays .ambpool on .pool by design, one instrument at a time).
        DROPIN="$DEPS/pi32v2-dropin"
        rm -rf "$DROPIN"
        mkdir -p "$DROPIN/pi32v2/bin" "$DROPIN/common/bin"
        cat > "$DROPIN/pi32v2/bin/clang" <<'EOF'
#!/usr/bin/env bash
args=()
for a in "$@"; do
    if [ "$a" = "-mfprev1" ]; then args+=(-Xclang -target-feature -Xclang +fprev1); else args+=("$a"); fi
done
d="$(cd "$(dirname "$0")/../.." && pwd)"
exec "$d/../pi32v2-llvm/bin/clang" "${args[@]}"
EOF
        cat > "$DROPIN/pi32v2/bin/ld" <<'EOF'
#!/usr/bin/env bash
d="$(cd "$(dirname "$0")/../.." && pwd)"
rt="$(ls "$d"/../pi32v2-llvm/lib/clang/*/lib/pi32v2/libclang_rt.builtins.a 2>/dev/null | head -1)"
exec "$d/../pi32v2-llvm/bin/ld.lld" --no-check-sections "$@" "$rt"
EOF
        chmod +x "$DROPIN/pi32v2/bin/clang" "$DROPIN/pi32v2/bin/ld"
        ln -s ../../../pi32v2-llvm/bin/pi32v2-objcopy "$DROPIN/common/bin/objcopy"
        ln -s ../../../pi32v2-llvm/bin/pi32v2-objdump "$DROPIN/common/bin/objdump"
        JIELI_TOOLCHAIN="$DROPIN"
        export JIELI_DOCKER=0
    fi
    echo "==> native macOS toolchain: $JIELI_TOOLCHAIN"
elif [ -z "${JIELI_TOOLCHAIN:-}" ]; then
    # ---- toolchain (default: .toolchains/fm1/jieli/toolchain, else ~/.jieli/toolchain)
    JIELI_TOOLCHAIN="$DEPS/jieli/toolchain"
    if [ ! -x "$JIELI_TOOLCHAIN/pi32v2/bin/clang" ]; then
        echo "==> fetching the JieLi toolchain into $DEPS/jieli (25 MB)"
        sh "$SRC/tools/get_toolchain.sh" "$DEPS/jieli"
    fi
fi
[ -x "$JIELI_TOOLCHAIN/pi32v2/bin/clang" ] || die "JIELI_TOOLCHAIN=$JIELI_TOOLCHAIN has no pi32v2/bin/clang"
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
        curl -fsSL --retry 3 -o "$dest" "$SDK_GITHUB/$rel" \
            || curl -fsSL --retry 3 -o "$dest" "$SDK_GITEE/$rel" \
            || die "cannot download $rel"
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
# build.py compiles build/amb/amb.c and amb_app.c, linking amb.o/amb_app.o: stage the pinned sources
# there (build/ is scratch)
mkdir -p "$SRC/build/amb"
cp "$AMB_SRC/app/dsp/amb.c" "$AMB_SRC/app/dsp/amb.h" "$BASE_SRC/include/fastmath.h" "$SRC/build/amb/"
cp "$BASE_SRC/device/boot_upkr.h" "$BASE_SRC/tools/boot_pack.py" "$SRC/build/amb/"
# the upstream AMB-1 app, project and UI, plus SLOOP's thin platform shim
cp "$AMB_SRC/app/app.c" "$AMB_SRC/app/app.h" "$AMB_SRC/app/project.c" "$AMB_SRC/app/ui.c" "$SRC/build/amb/"
cp "$ROOT/firmware/sloop-fm1/amb_plat.h" "$SRC/build/amb/plat.h"
cp "$ROOT/firmware/sloop-fm1/amb_app.c" "$SRC/build/amb/amb_app.c"
export SLOOP_EXTRA_FONTS="$BASE_SRC/assets/fonts"
if [ -z "${UPKR:-}" ] && command -v upkr >/dev/null 2>&1; then
    export UPKR="$(command -v upkr)"
fi
echo "==> AMB-1: third_party/fm1-amb (MPL-2.0), staged in build/amb"

echo "==> building in $SRC"

cd "$SRC"
# Run build.py directly: upstream build.sh asks for Docker when the host is not
# Linux x86-64, even when JIELI_TOOLCHAIN is a native toolchain.
exec python3 tools/build.py "${ARGS[@]}"
